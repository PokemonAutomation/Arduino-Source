/*  Pokemon Home Box Navigator
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <array>
#include <optional>
#include <sstream>
#include <utility>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/Tools/DebugDumper.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "Tests/ImageUnitTest.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_BoxSpacesReader.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_BoxViewDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_PageViewDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_SelectionArrowDetector.h"
#include "PokemonHome_BoxNavigation.h"
#include "PokemonHome_BoxNavigator.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{
namespace{

using Pokemon::BoxCursor;
using Pokemon::BOX_COLS;
using Pokemon::BOX_ROWS;

constexpr size_t BOX_SPACES_COLUMNS = 4;
constexpr size_t MAX_NAVIGATION_ATTEMPTS = 10;

enum class Input{
    Left, Right, Up, Down, L, R, A,
};

constexpr std::array INPUTS = {Input::Left, Input::Right, Input::Up, Input::Down, Input::L, Input::R, Input::A};
constexpr std::array INPUT_NAMES = {"Left", "Right", "Up", "Down", "L", "R", "A"};

bool page_title_is_clear(BoxSelectionLocation location, size_t row){
    //  The popup for a top-row box can overlap the page title.
    return location == BoxSelectionLocation::Grid && row != 0;
}

//  Rows BOX_ROWS and BOX_ROWS + 1 represent the footer and header. Keep the
//  column used to enter these controls, since the arrow cannot show that column.
struct Position{
    bool page_view;
    size_t index; //  Box index in Box View, page index in Box Spaces.
    size_t row;
    size_t column;
    bool page_number_verified = true;

    bool operator==(const Position&) const = default;

    BoxSelectionLocation location() const{
        if (row < BOX_ROWS){
            return BoxSelectionLocation::Grid;
        }
        if (row == BOX_ROWS + 1){
            return BoxSelectionLocation::BoxName;
        }
        if (page_view){
            return BoxSelectionLocation::Back;
        }
        return column < BOX_SPACES_COLUMNS ? BoxSelectionLocation::BoxSpaces : BoxSelectionLocation::Newest30;
    }

    size_t id(size_t capacity) const{
        const size_t slot = ((index + (page_view ? capacity : 0)) * (BOX_ROWS + 2) + row) * BOX_COLS + column;
        return slot * 2 + page_number_verified;
    }
};

size_t boxes_per_page(){
    return BOX_ROWS * BOX_COLS;
}
size_t page_count(size_t capacity){
    return (capacity + boxes_per_page() - 1) / boxes_per_page();
}

std::optional<Position> move(Position position, Input input, size_t capacity){
    //  On entering Box Spaces at the top row, clear the title and verify the
    //  page before the route can use a bumper or select a box.
    if (!position.page_number_verified && input != Input::Down){
        return std::nullopt;
    }
    switch (input){
    case Input::Left:
    case Input::Right:{
        const bool right = input == Input::Right;
        const auto location = position.location();
        if (location == BoxSelectionLocation::BoxSpaces){
            position.column = right ? BOX_SPACES_COLUMNS : BOX_COLS - 1;
        }else if (location == BoxSelectionLocation::Newest30){
            position.column = right ? 0 : BOX_SPACES_COLUMNS - 1;
        }else if (location == BoxSelectionLocation::Grid){
            if (position.page_view && (right ? position.column + 1 == BOX_COLS : position.column == 0)){
                return std::nullopt;
            }
            position.column = (position.column + (right ? 1 : BOX_COLS - 1)) % BOX_COLS;
        }
        break;
    }
    case Input::Up:
    case Input::Down:{
        //  HOME's Box View cycles through the grid, the footer, and the header.
        //  Use the grid directly to reach another slot in Box Spaces.
        const bool down = input == Input::Down;
        if (position.page_view && position.location() == BoxSelectionLocation::Grid
            && (down ? position.row + 1 == BOX_ROWS : position.row == 0)){
            return std::nullopt;
        }
        const size_t rows = BOX_ROWS + 2;
        position.row = (position.row + (down ? 1 : rows - 1)) % rows;
        position.page_number_verified = true;
        break;
    }
    case Input::L:
    case Input::R:{
        if (position.page_view && !page_title_is_clear(position.location(), position.row)){
            return std::nullopt;
        }
        const size_t count = position.page_view ? page_count(capacity) : capacity;
        position.index = (position.index + (input == Input::R ? 1 : count - 1)) % count;
        break;
    }
    case Input::A:
        if (position.page_view && position.location() == BoxSelectionLocation::Grid){
            const size_t box = position.index * boxes_per_page() + position.row * BOX_COLS + position.column;
            return Position{false, box, 0, 0};
        }
        if (!position.page_view && position.location() == BoxSelectionLocation::BoxSpaces){
            const size_t offset = position.index % boxes_per_page();
            const size_t row = offset / BOX_COLS;
            return Position{true, position.index / boxes_per_page(), row, offset % BOX_COLS, row != 0};
        }
        return std::nullopt;
    }
    if (position.page_view && position.row < BOX_ROWS
        && position.index * boxes_per_page() + position.row * BOX_COLS + position.column >= capacity){
        return std::nullopt;
    }
    return position;
}

struct Step{
    Input input;
    Position destination;
};

enum class RouteInputs{
    All,
    BoxView,
    Dpad,
};

bool allows_input(RouteInputs inputs, Input input){
    switch (input){
    case Input::Left:
    case Input::Right:
    case Input::Up:
    case Input::Down:
        return true;
    case Input::L:
    case Input::R:
        return inputs != RouteInputs::Dpad;
    case Input::A:
        return inputs == RouteInputs::All;
    }
    return false;
}

template <typename Goal>
std::vector<Step> plan_route(Position from, size_t capacity, Goal goal, RouteInputs inputs = RouteInputs::All){
    struct Node{
        Position position;
        size_t previous;
        Input input;
    };
    if (from.index >= (from.page_view ? page_count(capacity) : capacity)
        || (from.page_view && from.location() == BoxSelectionLocation::Grid
            && from.index * boxes_per_page() + from.row * BOX_COLS + from.column >= capacity)){
        return {};
    }
    std::vector<Node> nodes{{from, 0, Input::A}};
    std::vector<bool> visited((capacity + page_count(capacity)) * (BOX_ROWS + 2) * BOX_COLS * 2);
    visited[from.id(capacity)] = true;

    //  Breadth-first search counts every press equally. D-pad and bumpers
    //  precede A so equal-length routes prefer delaying a view change.
    for (size_t index = 0; index < nodes.size(); index++){
        const Position position = nodes[index].position;
        if (goal(position)){
            std::vector<Step> route;
            while (index != 0){
                const Node& node = nodes[index];
                route.push_back({node.input, node.position});
                index = node.previous;
            }
            std::reverse(route.begin(), route.end());
            return route;
        }
        for (Input input : INPUTS){
            if (!allows_input(inputs, input)){
                continue;
            }
            const auto next = move(position, input, capacity);
            if (next && !visited[next->id(capacity)]){
                visited[next->id(capacity)] = true;
                nodes.push_back({*next, index, input});
            }
        }
    }
    return {};
}

//  Each checkpoint is the number of route inputs to send before reading the screen.
std::vector<size_t> route_checkpoints(const Position& start, const std::vector<Step>& route, bool verify_each_bumper){
    std::vector<size_t> checkpoints;
    bool unread_page_turn = false;
    for (size_t index = 0; index < route.size(); index++){
        const Step& step = route[index];
        const Position& previous = index == 0 ? start : route[index - 1].destination;
        const Position& next = step.destination;
        const bool switches_view = previous.page_view != next.page_view;
        const bool hides_page_title = next.page_view && !page_title_is_clear(next.location(), next.row);
        //  Read a changed page while the title is still visible. The last few
        //  D-pad presses may bring the cursor onto a cell that hides it.
        if (index != 0 && (switches_view || (unread_page_turn && hides_page_title))
            && (checkpoints.empty() || checkpoints.back() != index)){
            checkpoints.push_back(index);
            unread_page_turn = false;
        }
        const bool bumper = step.input == Input::L || step.input == Input::R;
        if (next.page_view && bumper){
            unread_page_turn = true;
        }
        //  After a mismatch, confirm each box or page change before sending more inputs.
        const bool reveals_page_title = !previous.page_number_verified && next.page_number_verified;
        if (switches_view || reveals_page_title || (verify_each_bumper && bumper) || index + 1 == route.size()){
            checkpoints.push_back(index + 1);
            unread_page_turn = false;
        }
    }
    return checkpoints;
}

enum class HandState{
    Empty,
    Holding,
};

struct Observation{
    bool page_view;
    BoxSelectionLocation location;
    size_t row;
    size_t column;
    std::optional<size_t> index;
    size_t capacity = 0;
    HandState hand = HandState::Empty;

    bool operator==(const Observation&) const = default;

    bool matches(const Position& position, bool check_number) const{
        return page_view == position.page_view && location == position.location()
            && (location != BoxSelectionLocation::Grid || (row == position.row && column == position.column))
            && (!check_number || index == position.index);
    }

    Position position(size_t known_index, size_t previous_column) const{
        switch (location){
        case BoxSelectionLocation::Grid:
            return {page_view, known_index, row, column};
        case BoxSelectionLocation::BoxName:
            return {page_view, known_index, BOX_ROWS + 1, previous_column};
        case BoxSelectionLocation::BoxSpaces:
            return {page_view, known_index, BOX_ROWS, std::min(previous_column, BOX_SPACES_COLUMNS - 1)};
        case BoxSelectionLocation::Newest30:
            return {page_view, known_index, BOX_ROWS, std::max(previous_column, BOX_SPACES_COLUMNS)};
        case BoxSelectionLocation::Back:
            return {page_view, known_index, BOX_ROWS, previous_column};
        }
        return {page_view, known_index, row, column};
    }
};

enum class RecoveryAction{
    RetryInput,
    ReadPageNumber,
    RecheckBoxNumber,
    UseObservation,
    Fail,
};

RecoveryAction choose_recovery(
    const Position& current, const Position& expected, const Observation& observed, bool read_number
){
    const bool switched_view = current.page_view != expected.page_view;
    if (switched_view && observed.matches(current, observed.index.has_value())){
        //  A can leave us on a top-row page cell whose number is hidden.
        return RecoveryAction::RetryInput;
    }
    if (observed.page_view != expected.page_view){
        return RecoveryAction::Fail;
    }
    if (observed.page_view && !observed.index && (switched_view || read_number)){
        //  The box index from before a view change cannot identify a page.
        return observed.location == BoxSelectionLocation::Grid
            ? RecoveryAction::ReadPageNumber : RecoveryAction::Fail;
    }
    if (!expected.page_view && read_number
        && (!observed.index || (!switched_view && observed.index != expected.index))){
        return RecoveryAction::RecheckBoxNumber;
    }
    return RecoveryAction::UseObservation;
}

std::string describe(const Position& position){
    std::ostringstream out;
    out << (position.page_view ? "page " : "box ") << position.index + 1;
    switch (position.location()){
    case BoxSelectionLocation::Grid:
        out << ", row " << position.row + 1 << ", column " << position.column + 1;
        break;
    case BoxSelectionLocation::BoxName: 
        out << ", Box Name"; 
        break;
    case BoxSelectionLocation::BoxSpaces: 
        out << ", Box Spaces"; 
        break;
    case BoxSelectionLocation::Newest30: 
        out << ", Newest 30"; 
        break;
    case BoxSelectionLocation::Back: 
        out << ", Back"; 
        break;
    }
    return out.str();
}

class PositionWatcher : public VisualInferenceCallback{
public:
    PositionWatcher(
        WallClock after, const std::optional<Position>& expected, bool read_number, bool require_page_view,
        std::optional<HandState> expected_hand = std::nullopt
    )
        : VisualInferenceCallback("PokemonHome::PositionWatcher")
        , m_after(after)
        , m_expected(expected)
        , m_read_number(read_number)
        , m_require_page_view(require_page_view)
        , m_expected_hand(expected_hand)
    {}

    virtual void make_overlays(VideoOverlaySet& items) const override{
        m_selection.make_overlays(items);
    }

    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override{
        if (timestamp <= m_after){
            return false;
        }
        m_after = timestamp;
        const auto observation = read(frame);
        if (observation != m_candidate){
            m_candidate = observation;
            m_candidate_since = timestamp;
            m_stable.reset();
            return false;
        }
        if (!observation || timestamp - m_candidate_since < 80ms){
            return false;
        }
        m_stable = observation;
        if (m_expected_hand && observation->hand != *m_expected_hand){
            return false;
        }
        if (m_expected){
            return observation->matches(*m_expected, m_read_number);
        }
        return (!m_require_page_view || observation->page_view)
            && (!m_read_number || observation->index.has_value());
    }

    const std::optional<Observation>& stable() const{ return m_stable; }

    std::optional<Observation> read(const ImageViewRGB32& frame){
        bool box_view = m_box_view.detect(frame);
        bool holding_pokemon = false;
        if (!box_view && !m_page_view.detect(frame)){
            holding_pokemon = true;
            box_view = m_box_view.detect(frame, holding_pokemon);
            if (!box_view && !m_page_view.detect(frame, holding_pokemon)){
                return std::nullopt;
            }
        }
        const auto selection = m_selection.detect(frame);
        if (!selection){
            return std::nullopt;
        }
        //  Outside the Box View grid, HOME can show an arrow while holding a Pokemon.
        if (m_expected_hand && box_view && selection->location == BoxSelectionLocation::Grid
            && selection->is_hand != holding_pokemon){
            return std::nullopt;
        }
        Observation result{
            !box_view, selection->location, selection->row, selection->column, std::nullopt, 0,
            holding_pokemon ? HandState::Holding : HandState::Empty
        };
        if (m_read_number){
            if (box_view){
                if (const auto box = m_box_number.read_box_position(frame)){
                    result.index = box->number - 1;
                    result.capacity = box->capacity;
                }
            }else if (page_title_is_clear(selection->location, selection->row)){
                if (const auto page = m_box_spaces.read_page_number(frame, holding_pokemon)){
                    result.index = *page - 1;
                }
            }
        }
        return result;
    }

private:
    WallClock m_after;
    const std::optional<Position> m_expected;
    const bool m_read_number;
    const bool m_require_page_view;
    const std::optional<HandState> m_expected_hand;
    BoxViewDetector m_box_view;
    PageViewDetector m_page_view;
    SelectionArrowDetector m_selection;
    BoxNumberReader m_box_number;
    BoxSpacesReader m_box_spaces;
    std::optional<Observation> m_candidate;
    std::optional<Observation> m_stable;
    WallClock m_candidate_since = WallClock::min();
};

class Navigator{
public:
    Navigator(SingleSwitchProgramEnvironment& env, ProControllerContext& context)
        : m_env(env), m_context(context)
    {}

    BoxNumber read_current_box();
    void navigate(const BoxCursor& destination);
    void move_pokemon(const BoxCursor& source, const BoxCursor& destination);

private:
    std::optional<Observation> observe(
        const std::optional<Position>& expected, bool read_number, bool require_page_view = false,
        std::optional<HandState> expected_hand = std::nullopt
    ){
        m_context.wait_for_all_requests();
        PositionWatcher watcher(current_time(), expected, read_number, require_page_view, expected_hand);
        wait_until(m_env.console, m_context, 3s, {watcher});
        return watcher.stable();
    }
    Observation read_box_view(std::optional<HandState> expected_hand = std::nullopt);
    void navigate_from(Position current, const Position& target, size_t capacity, std::optional<HandState> expected_hand);
    void press_y_and_verify(const Position& slot, HandState expected_hand);
    void press(Input input, bool page_view);
    Position read_page_position(Observation observed, size_t capacity);
    Position verify_in_box_spaces(Position current, size_t capacity);
    [[noreturn]] void fail(const std::string& message){
        const VideoSnapshot screen = m_env.console.video().snapshot();
        if (screen){
            dump_debug_image(m_env.console, "PokemonHome", "BoxNavigation", screen);
        }
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::NO_ERROR_REPORT, "HOME navigation: " + message, m_env.console, screen.frame
        );
    }

    SingleSwitchProgramEnvironment& m_env;
    ProControllerContext& m_context;
    size_t m_presses = 0;
};

void Navigator::press(Input input, bool page_view){
    //  Blind inputs need a release interval between presses, especially when
    //  bumpers animate a box or page change. A is followed by a screen check.
    switch (input){
    case Input::Left:  
        pbf_press_dpad(m_context, DPAD_LEFT, 80ms, 80ms); 
        break;
    case Input::Right: 
        pbf_press_dpad(m_context, DPAD_RIGHT, 80ms, 80ms); 
        break;
    case Input::Up:    
        pbf_press_dpad(m_context, DPAD_UP, 80ms, 80ms); 
        break;
    case Input::Down:  
        pbf_press_dpad(m_context, DPAD_DOWN, 80ms, 80ms); 
        break;
    case Input::L:
    case Input::R:
        pbf_press_button(m_context, input == Input::L ? BUTTON_L : BUTTON_R, 80ms, page_view ? 480ms : 300ms);
        break;
    case Input::A:     
        pbf_press_button(m_context, BUTTON_A, 80ms, 0ms); 
        break;
    }
    m_presses++;
}

Position Navigator::read_page_position(Observation observed, size_t capacity){
    if (!observed.index){
        size_t row = observed.row;
        if (!page_title_is_clear(observed.location, row)){
            //  Moving down clears the title without turning the page.
            press(Input::Down, observed.page_view);
            row++;
        }
        const auto numbered = observe(std::nullopt, true, true);
        if (!numbered || !numbered->matches({true, 0, row, observed.column}, false)){
            fail("Could not confirm a clear Box Spaces title and its page number.");
        }
        observed = *numbered;
    }
    if (!observed.index
        || *observed.index * boxes_per_page() + observed.row * BOX_COLS + observed.column >= capacity){
        fail("Could not identify the current page and highlight in Box Spaces.");
    }
    return observed.position(*observed.index, observed.column);
}

Position Navigator::verify_in_box_spaces(Position current, size_t capacity){
    constexpr auto on_box_spaces = [](const Position& position){
        return position.location() == BoxSelectionLocation::BoxSpaces;
    };
    for (size_t attempt = 0; attempt < MAX_NAVIGATION_ATTEMPTS && !on_box_spaces(current); attempt++){
        const auto route = plan_route(current, capacity, on_box_spaces, RouteInputs::Dpad);
        if (route.empty()){
            fail("Could not find a route to the Box Spaces control.");
        }
        for (const Step& step : route){
            press(step.input, current.page_view);
        }
        const Position& footer = route.back().destination;
        const auto observed = observe(footer, false);
        if (!observed || observed->page_view){
            fail("Could not read the cursor while moving to Box Spaces for a second box reading.");
        }
        current = observed->position(current.index, footer.column);
    }
    if (!on_box_spaces(current)){
        fail("Could not reach Box Spaces for a second box reading.");
    }

    //  Opening Box Spaces highlights the box that was showing. Keep that cell
    //  with the page reading even if we have to move the highlight to see the title.
    press(Input::A, current.page_view);
    const auto observed = observe(std::nullopt, false, true);
    if (!observed || !observed->page_view || observed->location != BoxSelectionLocation::Grid){
        fail("Could not identify the highlighted box when opening Box Spaces.");
    }
    const Position page = read_page_position(*observed, capacity);
    const size_t checked_box = page.index * boxes_per_page() + observed->row * BOX_COLS + observed->column;
    m_env.log_debug("HOME navigation rechecked the previously open box in Box Spaces as box "
        + std::to_string(checked_box + 1) + ".");
    return page;
}

Observation Navigator::read_box_view(std::optional<HandState> expected_hand){
    const auto start = observe(std::nullopt, true, false, expected_hand);
    if (start && !start->page_view && expected_hand && start->hand != *expected_hand){
        fail(*expected_hand == HandState::Holding
            ? "Expected to be holding a Pokemon after pickup."
            : "Expected an empty hand before pickup.");
    }
    if (!start || start->page_view || !start->index){
        fail("Expected HOME Box View with the box number and cursor visible.");
    }
    return *start;
}

BoxNumber Navigator::read_current_box(){
    const Observation box = read_box_view();
    return {*box.index + 1, box.capacity};
}

void Navigator::navigate(const BoxCursor& destination){
    const Observation start = read_box_view();
    const Position target{false, destination.box, destination.row, destination.column};
    navigate_from(start.position(*start.index, 0), target, start.capacity, std::nullopt);
}

void Navigator::navigate_from(Position current, const Position& target, size_t capacity, std::optional<HandState> expected_hand){
    m_presses = 0;
    if (target.index >= capacity || target.row >= BOX_ROWS || target.column >= BOX_COLS){
        throw UserSetupError(m_env.logger(), "The HOME navigation destination is outside the available boxes or slots.");
    }

    const auto goal = [&](const Position& position){ return position == target; };
    size_t planned_presses = 0;
    std::optional<size_t> presses_at_mismatch;
    bool recovering_box_number = false;
    bool box_verified_in_page_view = false;
    for (size_t attempt = 0; attempt < MAX_NAVIGATION_ATTEMPTS; attempt++){
        m_context.throw_if_cancelled();
        auto route = plan_route(current, capacity, goal);
        if (!current.page_view && std::any_of(route.begin(), route.end(), [](const Step& step){ return step.input == Input::A; })){
            auto direct = plan_route(current, capacity, goal, RouteInputs::BoxView);
            if (!direct.empty() && direct.size() == route.size()){
                route = std::move(direct);
            }
        }
        if (route.empty() && !goal(current)){
            fail("Could not plan a route from " + describe(current) + " to " + describe(target) + ".");
        }

        const auto checkpoints = route_checkpoints(current, route, presses_at_mismatch.has_value());
        std::ostringstream log;
        log << "HOME navigation from " << describe(current) << " to " << describe(target)
            << " (" << route.size() << " presses, " << checkpoints.size() << " checkpoints)";
        for (const Step& step : route){
            log << ' ' << INPUT_NAMES[(size_t)step.input];
        }
        m_env.log_debug(log.str());
        if (attempt == 0){
            planned_presses = route.size();
        }

        bool verified_route = true;
        size_t next_input = 0;
        for (size_t checkpoint : checkpoints){
            const Position& expected = route[checkpoint - 1].destination;
            const bool switched_view = current.page_view != expected.page_view;
            if (switched_view || current.index != expected.index){
                box_verified_in_page_view = recovering_box_number && current.page_view && !expected.page_view;
            }
            const bool read_number = expected.page_view
                ? page_title_is_clear(expected.location(), expected.row) : !box_verified_in_page_view;

            while (next_input < checkpoint){
                press(route[next_input].input, current.page_view);
                next_input++;
            }
            const auto observed = observe(expected, read_number, false, expected_hand);
            if (observed && expected_hand && observed->hand != *expected_hand){
                fail("The hand state changed while navigating to " + describe(target) + ".");
            }
            if (observed && observed->matches(expected, read_number)){
                current = expected;
                continue;
            }

            verified_route = false;
            if (!presses_at_mismatch){
                presses_at_mismatch = m_presses;
            }
            if (!observed){
                fail("Expected " + describe(expected) + " but could not read a stable cursor.");
            }
            m_env.log_warning("HOME navigation did not verify checkpoint " + describe(expected) + ".");
            switch (choose_recovery(current, expected, *observed, read_number)){
            case RecoveryAction::RetryInput:
                break;
            case RecoveryAction::ReadPageNumber:
                current = read_page_position(*observed, capacity);
                break;
            case RecoveryAction::RecheckBoxNumber:
                current = verify_in_box_spaces(observed->position(expected.index, expected.column), capacity);
                recovering_box_number = true;
                box_verified_in_page_view = false;
                break;
            case RecoveryAction::UseObservation:{
                //  Across views, the only unnumbered arrival we can trust is
                //  the box selected on a verified page during OCR recovery.
                const size_t fallback_index = switched_view ? expected.index : current.index;
                const size_t index = observed->index.value_or(fallback_index);
                if (index >= (observed->page_view ? page_count(capacity) : capacity)){
                    fail("Observed a box or page outside the available storage.");
                }
                current = observed->position(index, expected.column);
                m_env.log_info("HOME navigation replanning from " + describe(current) + ".");
                break;
            }
            case RecoveryAction::Fail:
                fail("Could not establish the cursor position after moving to " + describe(expected) + ".");
            }
            break;
        }
        if (verified_route){
            m_env.log_debug("Verified " + describe(target) + ". Controller presses planned: " + std::to_string(planned_presses)
                + ", sent: " + std::to_string(m_presses)
                + ", after mismatch: " + std::to_string(m_presses - presses_at_mismatch.value_or(m_presses)) + ".");
            return;
        }
    }
    fail("Could not reach " + describe(target) + ". Last observed " + describe(current) + ".");
}

void Navigator::press_y_and_verify(const Position& slot, HandState expected_hand){
    pbf_press_button(m_context, BUTTON_Y, 80ms, 0ms);
    const auto observed = observe(slot, false, false, expected_hand);
    if (!observed || !observed->matches(slot, false) || observed->hand != expected_hand){
        const std::string message = expected_hand == HandState::Holding
            ? "Could not verify the hand after pickup at " : "Could not verify the arrow after placement at ";
        fail(message + describe(slot) + ".");
    }
}

void Navigator::move_pokemon(const BoxCursor& source, const BoxCursor& destination){
    const Observation start = read_box_view(HandState::Empty);
    const Position pickup{false, source.box, source.row, source.column};
    const Position placement{false, destination.box, destination.row, destination.column};

    navigate_from(start.position(*start.index, 0), pickup, start.capacity, HandState::Empty);
    press_y_and_verify(pickup, HandState::Holding);
    navigate_from(pickup, placement, start.capacity, HandState::Holding);
    press_y_and_verify(placement, HandState::Empty);
}

class Test_BoxNavigator : public UnitTest{
public:
    Test_BoxNavigator(
        const std::string& name, Position start, Position destination,
        std::vector<Input> inputs, std::vector<size_t> checkpoints
    )
        : UnitTest("PokemonHome::BoxNavigator - " + name)
        , m_start(start)
        , m_destination(destination)
        , m_inputs(std::move(inputs))
        , m_checkpoints(std::move(checkpoints))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        const auto route = plan_route(m_start, MAX_HOME_BOXES, [&](const Position& position){
            return position == m_destination;
        });
        std::vector<Input> inputs;
        for (const Step& step : route){
            inputs.push_back(step.input);
        }
        if (inputs != m_inputs){
            std::ostringstream message;
            message << "Expected";
            for (Input input : m_inputs){
                message << ' ' << INPUT_NAMES[(size_t)input];
            }
            message << ", planned";
            for (Input input : inputs){
                message << ' ' << INPUT_NAMES[(size_t)input];
            }
            return message.str();
        }
        if (route_checkpoints(m_start, route, false) != m_checkpoints){
            return "The route verified at unexpected input boundaries.";
        }
        return true;
    }

private:
    Position m_start;
    Position m_destination;
    std::vector<Input> m_inputs;
    std::vector<size_t> m_checkpoints;
};

//  The box spaces and newest 30 buttons are mapped to the first four columns and last two columns.
class Test_BoxNavigationFooter : public UnitTest{
public:
    Test_BoxNavigationFooter() : UnitTest("PokemonHome::BoxNavigator - Remember the column at the Box View footer") {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        constexpr std::array footer_locations{
            BoxSelectionLocation::BoxSpaces, BoxSelectionLocation::BoxSpaces,
            BoxSelectionLocation::BoxSpaces, BoxSelectionLocation::BoxSpaces,
            BoxSelectionLocation::Newest30, BoxSelectionLocation::Newest30,
        };
        constexpr std::array<size_t, 6> left_columns{5, 5, 5, 5, 3, 3};
        constexpr std::array<size_t, 6> right_columns{4, 4, 4, 4, 0, 0};
        for (size_t column = 0; column < footer_locations.size(); column++){
            const Position bottom{false, 10, BOX_ROWS - 1, column};
            const Position top{false, 10, 0, column};
            const Position footer{false, 10, BOX_ROWS, column};
            const Position title{false, 10, BOX_ROWS + 1, column};
            const auto location = footer_locations[column];
            const Observation observed{false, location, 0, 0, bottom.index};
            if (footer.location() != location || observed.position(bottom.index, column) != footer){
                return "Incorrect footer button or remembered column for column " + std::to_string(column + 1) + ".";
            }
            if (move(bottom, Input::Down, MAX_HOME_BOXES) != footer
                || move(footer, Input::Down, MAX_HOME_BOXES) != title
                || move(title, Input::Down, MAX_HOME_BOXES) != top
                || move(top, Input::Up, MAX_HOME_BOXES) != title
                || move(title, Input::Up, MAX_HOME_BOXES) != footer
                || move(footer, Input::Up, MAX_HOME_BOXES) != bottom){
                return "Vertical movement through the footer and title should preserve the column.";
            }
            if (move(title, Input::Left, MAX_HOME_BOXES) != title || move(title, Input::Right, MAX_HOME_BOXES) != title){
                return "Horizontal movement at the title should preserve the column.";
            }
            for (Input direction : {Input::Left, Input::Right}){
                const size_t reset_column = direction == Input::Left ? left_columns[column] : right_columns[column];
                const Position other_footer{false, 10, BOX_ROWS, reset_column};
                const Position new_title{false, 10, BOX_ROWS + 1, reset_column};
                if (move(footer, direction, MAX_HOME_BOXES) != other_footer
                    || move(other_footer, Input::Up, MAX_HOME_BOXES) != Position{false, 10, BOX_ROWS - 1, reset_column}
                    || move(other_footer, Input::Down, MAX_HOME_BOXES) != new_title
                    || move(new_title, Input::Down, MAX_HOME_BOXES) != Position{false, 10, 0, reset_column}){
                    return std::string(INPUT_NAMES[static_cast<size_t>(direction)])
                        + " at the footer used the wrong return column from column " + std::to_string(column + 1) + ".";
                }
            }
        }
        return true;
    }
};

class Test_BoxNavigationRecovery : public UnitTest{
public:
    Test_BoxNavigationRecovery() : UnitTest("PokemonHome::BoxNavigator - Recover from unexpected observations") {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        const Position source_box{false, 120, BOX_ROWS, 0};
        const Position top_row_page{true, 4, 0, 0, false};
        const Position destination_box{false, 120, 0, 0};

        const Observation unreadable_page_header{true, BoxSelectionLocation::BoxName, 0, 0, std::nullopt};
        if (choose_recovery(source_box, top_row_page, unreadable_page_header, false) != RecoveryAction::Fail){
            return "An unnumbered page header cannot reuse the box index from before opening Box Spaces.";
        }

        const Observation unexpected_page_cell{true, BoxSelectionLocation::Grid, 1, 0, std::nullopt};
        if (choose_recovery(source_box, top_row_page, unexpected_page_cell, false) != RecoveryAction::ReadPageNumber){
            return "An unexpected page cell after opening Box Spaces needs a page reading.";
        }

        const Observation still_on_top_row{true, BoxSelectionLocation::Grid, 0, 0, std::nullopt};
        if (choose_recovery(top_row_page, destination_box, still_on_top_row, true) != RecoveryAction::RetryInput){
            return "A missed A press should be retried when the top-row cursor stayed in place.";
        }

        const Observation wrong_page{true, BoxSelectionLocation::Grid, 1, 0, 3};
        const Position numbered_page{true, 4, 1, 0};
        if (choose_recovery(numbered_page, destination_box, wrong_page, true) != RecoveryAction::Fail){
            return "The same cell on a different page does not confirm the source position.";
        }

        const Observation unnumbered_box{false, BoxSelectionLocation::Grid, 0, 0, std::nullopt};
        if (choose_recovery(top_row_page, destination_box, unnumbered_box, true) != RecoveryAction::RecheckBoxNumber){
            return "An unreadable box number after leaving Box Spaces should trigger an independent box reading.";
        }

        //  Box 184 to box 42 uses two R presses in Box View and five L presses in Box Spaces.
        const Position start{false, 183, 1, 1};
        const auto route = plan_route(start, MAX_HOME_BOXES, [](const Position& position){
            return position == Position{false, 41, 4, 0};
        });
        if (route_checkpoints(start, route, false) != std::vector<size_t>{5, 6, 7, 12, 13, 16}){
            return "The first attempt should batch consecutive box and page changes.";
        }
        if (route_checkpoints(start, route, true) != std::vector<size_t>{4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 16}){
            return "Recovery should check each L and R press while still batching D-pad movement.";
        }
        return true;
    }
};

class Test_BoxNavigationObservation : public ImageUnitTest{
public:
    Test_BoxNavigationObservation(
        const std::string& image, Position expected, bool expect_number = true,
        std::optional<HandState> expected_hand = std::nullopt
    )
        : ImageUnitTest("PokemonHome::BoxNavigator - " + image, {image})
        , m_expected(expected)
        , m_expect_number(expect_number)
        , m_expected_hand(expected_hand)
    {
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

    virtual UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        PositionWatcher watcher(WallClock::min(), std::nullopt, true, false);
        const auto observation = watcher.read(images[0]);
        if (!observation || !observation->matches(m_expected, m_expect_number)){
            return "Expected to locate " + describe(m_expected) + ".";
        }
        if (!m_expect_number && observation->index){
            return "The navigator must skip page OCR while the top row is highlighted.";
        }
        if (m_expected_hand && observation->hand != *m_expected_hand){
            return "Unexpected hand state.";
        }
        return true;
    }

private:
    Position m_expected;
    bool m_expect_number;
    std::optional<HandState> m_expected_hand;
};

}

BoxNumber read_current_box(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    return Navigator(env, context).read_current_box();
}

void navigate_to_box_slot(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, const BoxCursor& destination
){
    Navigator(env, context).navigate(destination);
}

void move_box_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const BoxCursor& source, const BoxCursor& destination
){
    Navigator(env, context).move_pokemon(source, destination);
}

void add_tests_BoxNavigator(UnitTestDatabase& database){
    database.add<Test_BoxNavigationFooter>();
    database.add<Test_BoxNavigationRecovery>();
    database.add<Test_BoxNavigationObservation>("PokemonHome/PageView/Page05_Box122_Normal_Grid_R0C1_Frame01.png", Position{true, 4, 0, 1}, false);
    database.add<Test_BoxNavigationObservation>("PokemonHome/PageView/Page06_Box151_Normal_Grid_R0C0_Frame01.png", Position{true, 5, 0, 0}, false);
    database.add<Test_BoxNavigationObservation>("PokemonHome/PageView/Page10_Box273_Normal_Grid_R0C2_Frame01.png", Position{true, 9, 0, 2}, false);
    database.add<Test_BoxNavigationObservation>("PokemonHome/BoxView/SelectionHand_Normal_Grid_Row0_Column4_02.png", Position{false, 0, 0, 4}, true, HandState::Holding);
    database.add<Test_BoxNavigationObservation>("PokemonHome/BoxView/SelectionArrow_Normal_BoxSpaces_01.png", Position{false, 7, BOX_ROWS, 0}, true, HandState::Holding);
    database.add<Test_BoxNavigationObservation>("PokemonHome/BoxView/BoxView-1.png", Position{false, 20, 0, 3}, true, HandState::Empty);
    database.add<Test_BoxNavigationObservation>("PokemonHome/PageView/Page01_Box022_Relocate_Grid_R3C3_Frame01.png", Position{true, 0, 3, 3});
    database.add<Test_BoxNavigationObservation>("PokemonHome/PageView/Page10_Box293_Normal_Grid_R3C4_Frame01.png", Position{true, 9, 3, 4});
    database.add<Test_BoxNavigationObservation>("PokemonHome/PageView/Page05_Box126_Relocate_Grid_R0C5_Frame01.png", Position{true, 4, 0, 5}, false);
    database.add<Test_BoxNavigator>("Already at destination", Position{false, 4, 2, 0}, Position{false, 4, 2, 0}, std::vector<Input>{}, std::vector<size_t>{});
    database.add<Test_BoxNavigator>("Batch movement within Box View", Position{false, 4, 2, 1}, Position{false, 6, 3, 3}, std::vector<Input>{Input::Right, Input::Right, Input::Down, Input::R, Input::R}, std::vector<size_t>{5});
    database.add<Test_BoxNavigator>("Wrap from box 300", Position{false, 299, 2, 0}, Position{false, 0, 2, 0}, std::vector<Input>{Input::R}, std::vector<size_t>{1});
    database.add<Test_BoxNavigator>("Wrap from box 1", Position{false, 0, 2, 0}, Position{false, 299, 2, 0}, std::vector<Input>{Input::L}, std::vector<size_t>{1});
    database.add<Test_BoxNavigator>("Wrap to page 10", Position{false, 10, 4, 0}, Position{false, 280, 0, 0}, std::vector<Input>{Input::Down, Input::A, Input::L, Input::A}, std::vector<size_t>{1, 2, 3, 4});
    database.add<Test_BoxNavigator>("Open Box Spaces from the fourth column", Position{false, 10, 4, 3}, Position{false, 280, 0, 0}, std::vector<Input>{Input::Down, Input::A, Input::L, Input::A}, std::vector<size_t>{1, 2, 3, 4});
    database.add<Test_BoxNavigator>("Wrap to page 1", Position{false, 280, 4, 0}, Position{false, 10, 0, 0}, std::vector<Input>{Input::Down, Input::A, Input::R, Input::A}, std::vector<size_t>{1, 2, 3, 4});
    database.add<Test_BoxNavigator>("Clear the title after opening Box Spaces on the top row", Position{true, 0, 0, 0, false}, Position{false, 270, 0, 0}, std::vector<Input>{Input::Down, Input::L, Input::Up, Input::A}, std::vector<size_t>{1, 2, 3, 4});
    database.add<Test_BoxNavigator>("Turn pages before returning to an obscured top-row cell", Position{true, 1, 1, 0}, Position{false, 0, 0, 0}, std::vector<Input>{Input::L, Input::Up, Input::A}, std::vector<size_t>{1, 2, 3});
    database.add<Test_BoxNavigator>("Combine page and box movement", Position{false, 5, 4, 0}, Position{false, 66, 0, 0}, std::vector<Input>{Input::Down, Input::R, Input::A, Input::R, Input::R, Input::A}, std::vector<size_t>{2, 3, 5, 6});
}

}
}
}
