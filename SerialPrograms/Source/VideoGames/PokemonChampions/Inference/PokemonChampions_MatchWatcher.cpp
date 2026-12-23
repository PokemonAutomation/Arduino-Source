/*  Match Watcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <format>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_MatchWatcher.h"
#include "PokemonChampions_TeamPreviewReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

using namespace std::chrono_literals;

namespace{

//  Looking at the HP bars is fast. Reading a whole plate isn't, so only do it when the bar stops moving.
constexpr std::chrono::milliseconds PLATE_PERIOD = 200ms;
constexpr std::chrono::milliseconds PLATE_STABLE_TIME = 400ms;
constexpr double MIN_HP_CHANGE = 0.003;

//  The plate of a Pokemon can still be on the screen when the message about the next one shows up.
constexpr std::chrono::milliseconds SWITCH_TIME = 1000ms;

constexpr std::chrono::milliseconds MENU_STABLE_TIME = 250ms;
//  Start the turn anyway if the plates are still hidden after this.
constexpr std::chrono::milliseconds MAX_PLATES_DELAY = 3000ms;

//  Give the game some time to say who won after the last Pokemon fainted, or after a forfeit.
constexpr std::chrono::seconds RESULT_DELAY = 15s;

//  The battle is over if there is nothing from it on the screen for this long. It takes longer before
//  the battle, because of the team preview.
constexpr std::chrono::minutes MAX_TIME_BEFORE_BATTLE = 5min;
constexpr std::chrono::minutes MAX_TIME_WITHOUT_BATTLE = 2min;

//  Look for the team preview of the next battle.
constexpr std::chrono::seconds PREVIEW_PERIOD = 2s;
constexpr std::chrono::seconds MIN_TIME_BEFORE_PREVIEW = 5s;


//  Does this only happen while the turn plays out? There are also messages while you choose a move.
bool is_turn_event(BattleEventType type){
    switch (type){
    case BattleEventType::MOVE_USED:
    case BattleEventType::FAINTED:
    case BattleEventType::SENT_OUT:
    case BattleEventType::WITHDREW:
    case BattleEventType::DRAGGED_OUT:
    case BattleEventType::MEGA_EVOLVED:
    case BattleEventType::FLINCHED:
    case BattleEventType::CANT_MOVE:
        return true;
    default:
        return false;
    }
}

}


MatchWatcher::MatchWatcher(
    Logger& logger, Language language,
    BattleFormat format, const std::vector<std::string>& opponent_team,
    LogCallback on_log
)
    : VisualInferenceCallback("MatchWatcher")
    , m_logger(logger)
    , m_language(language)
    , m_format(format)
    , m_on_log(std::move(on_log))
    , m_tracker(format, opponent_team)
    , m_text_watcher(
        logger, language, format,
        [this](const BattleEvent& event, WallClock timestamp){ on_event(event, timestamp); }
    )
    , m_popup_watcher(
        logger, language,
        [this](const BattleEvent& event, WallClock timestamp){ on_event(event, timestamp); }
    )
{}

void MatchWatcher::make_overlays(VideoOverlaySet& items) const{
    m_text_watcher.make_overlays(items);
    m_popup_watcher.make_overlays(items);
    m_turn_detector.make_overlays(items);
    make_battle_hud_overlays(items, m_format);
}

std::string MatchWatcher::result() const{
    return m_tracker.result().empty() ? m_tracker.result_from_faints() : m_tracker.result();
}

bool MatchWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    if (!frame){
        return false;
    }
    if (!m_last_seen){
        m_last_seen = timestamp;
    }
    m_text_watcher.process_frame(frame, timestamp);
    m_popup_watcher.process_frame(frame, timestamp);
    watch_plates(frame, timestamp);
    watch_turn(frame, timestamp);
    return is_over(frame, timestamp);
}


void MatchWatcher::on_event(const BattleEvent& event, WallClock timestamp){
    m_last_seen = timestamp;
    m_in_battle = true;
    m_turn_over |= is_turn_event(event.type);
    m_tracker.apply(event);
    m_on_log(event.text + "  [" + event.to_str() + "]");

    switch (event.type){
    case BattleEventType::SENT_OUT:
    case BattleEventType::DRAGGED_OUT:
    case BattleEventType::WITHDREW:
    case BattleEventType::POSITIONS_SWAPPED:
        //  The next Pokemon can have the same HP.
        for (Plate& plate : m_plates){
            plate.read = false;
        }
        m_plates_ready = timestamp + SWITCH_TIME;
        break;
    default:
        break;
    }
}


void MatchWatcher::watch_plates(const ImageViewRGB32& frame, WallClock timestamp){
    if (timestamp - m_last_plate_check < PLATE_PERIOD){
        return;
    }
    m_last_plate_check = timestamp;

    std::optional<BattleSlot> to_read;
    for (BattleSlot slot : ALL_BATTLE_SLOTS){
        if (!is_slot_used(slot, m_format)){
            continue;
        }
        Plate& plate = m_plates[(size_t)slot];
        const std::optional<double> hp_ratio = read_battle_hp_ratio(frame, slot);
        if (!hp_ratio){
            plate = Plate();
            continue;
        }
        m_last_seen = timestamp;
        m_in_battle = true;
        if (!plate.hp_ratio || std::abs(*plate.hp_ratio - *hp_ratio) > MIN_HP_CHANGE){
            plate.hp_ratio = hp_ratio;
            plate.stable_since = timestamp;
            plate.read = false;
        }else if (!plate.read && timestamp - plate.stable_since >= PLATE_STABLE_TIME && timestamp >= m_plates_ready){
            to_read = slot;
        }
    }

    //  Only one at a time, so that this doesn't miss any text.
    if (to_read){
        m_plates[(size_t)*to_read].read = true;
        if (const std::optional<BattlePokemon> pokemon = read_battle_pokemon(m_logger, frame, *to_read)){
            apply_plate(frame, *to_read, *pokemon);
        }
    }
}

void MatchWatcher::apply_plate(const ImageViewRGB32& frame, BattleSlot slot, const BattlePokemon& pokemon){
    const BattleSide side = is_own_slot(slot) ? BattleSide::OWN : BattleSide::OPPONENT;
    std::string name;
    if (m_tracker.needs_name(side)){
        name = read_battle_pokemon_name(m_logger, m_language, frame, slot);
    }
    const TrackedPokemon* tracked = m_tracker.apply(slot, pokemon, name);
    if (tracked == nullptr){
        m_on_log(battle_slot_name(slot) + ": " + pokemon.to_str());
        return;
    }

    std::string state = tracked->fainted ? "fainted" : tracked->hp_to_str();
    if (tracked->status != StatusCondition::NONE){
        state += ", " + status_condition_slug(tracked->status);
    }
    std::string& last = m_logged[{side, tracked->species.empty() ? tracked->nickname : tracked->species}];
    if (state == last){
        return;
    }
    m_on_log(std::format(
        "{} {}: {}{}",
        side == BattleSide::OWN ? "Your" : "Opponent's", tracked->display_name(),
        last.empty() ? "" : last + " -> ", state
    ));
    last = std::move(state);
}


void MatchWatcher::watch_turn(const ImageViewRGB32& frame, WallClock timestamp){
    if (!m_turn_detector.detect(frame)){
        m_menu_since.reset();
        return;
    }
    m_last_seen = timestamp;
    m_in_battle = true;
    if (!m_menu_since){
        m_menu_since = timestamp;
    }
    if (!m_turn_over || timestamp - *m_menu_since < MENU_STABLE_TIME){
        return;
    }

    //  Every plate is on the screen with this menu.
    const bool own = detect_battle_plate(frame, BattleSlot::OWN_LEFT) || detect_battle_plate(frame, BattleSlot::OWN_RIGHT);
    const bool opponent = detect_battle_plate(frame, BattleSlot::OPPONENT_LEFT) || detect_battle_plate(frame, BattleSlot::OPPONENT_RIGHT);
    if ((!own || !opponent) && timestamp - *m_menu_since < MAX_PLATES_DELAY){
        return;
    }
    m_turn_over = false;

    const BattleHud hud = read_battle_hud(m_logger, frame, m_format);
    for (BattleSlot slot : ALL_BATTLE_SLOTS){
        if (hud[slot]){
            apply_plate(frame, slot, *hud[slot]);
            m_plates[(size_t)slot].read = true;
        }
    }
    m_tracker.set_active_slots(hud);

    const size_t turn = m_tracker.start_turn();
    m_on_log(std::format("===== Turn {} =====\n{}", turn, m_tracker.to_str()));
}


bool MatchWatcher::is_over(const ImageViewRGB32& frame, WallClock timestamp){
    //  The game says who won after a forfeit, and maybe after a timeout.
    const std::string& result = m_tracker.result();
    const bool winner_unknown = result == "forfeit" || result == "timeout";
    if (!result.empty() && !winner_unknown){
        return true;
    }

    if (!winner_unknown && m_tracker.result_from_faints().empty()){
        m_waiting_for_result_since.reset();
    }else if (!m_waiting_for_result_since){
        m_waiting_for_result_since = timestamp;
    }else if (timestamp - *m_waiting_for_result_since >= RESULT_DELAY){
        return true;
    }

    const WallClock::duration missing = timestamp - *m_last_seen;
    if (missing >= (m_in_battle ? MAX_TIME_WITHOUT_BATTLE : MAX_TIME_BEFORE_BATTLE)){
        m_logger.log("There is no battle on the screen anymore.", LogLevel::Warning);
        return true;
    }

    if (m_in_battle && missing >= MIN_TIME_BEFORE_PREVIEW && timestamp - m_last_preview_check >= PREVIEW_PERIOD){
        m_last_preview_check = timestamp;
        if (is_team_preview(m_logger, frame)){
            m_logger.log("This is the team preview of another battle.", LogLevel::Warning);
            return true;
        }
    }
    return false;
}



//  Show each image for a while, and compare the log.
class Test_MatchWatcher : public ImageUnitTest{
public:
    Test_MatchWatcher(
        std::string name, std::vector<std::string> images,
        BattleFormat format, std::vector<std::string> opponent_team, std::string expected
    )
        : ImageUnitTest("PokemonChampions::MatchWatcher - " + name, std::move(images))
        , m_format(format)
        , m_opponent_team(std::move(opponent_team))
        , m_expected(std::move(expected))
    {
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        std::string log;
        MatchWatcher watcher(
            logger, Language::English, m_format, m_opponent_team,
            [&](const std::string& text){ log += text + "\n"; }
        );
        WallClock now = current_time();
        for (const ImageRGB32& image : images){
            for (size_t c = 0; c < 20; c++){
                if (watcher.process_frame(image, now)){
                    return "The match is over too early.";
                }
                now += 100ms;
            }
        }
        if (log != m_expected){
            return "Expected:\n" + m_expected + "Received:\n" + log;
        }

        //  Nothing else from the battle shows up.
        ImageRGB32 black(1920, 1080);
        black.fill(0xff000000);
        now += MAX_TIME_WITHOUT_BATTLE;
        return watcher.process_frame(black, now);
    }

    const BattleFormat m_format;
    const std::vector<std::string> m_opponent_team;
    const std::string m_expected;
};

void add_tests_MatchWatcher(UnitTestDatabase& database){
    const std::string FOLDER = "PokemonChampions/Battle/";
    database.add<Test_MatchWatcher>(
        "Singles", std::vector<std::string>{
            FOLDER + "Popup_English_1.png", FOLDER + "Singles_4.png", FOLDER + "Text_English_2.png",
            FOLDER + "Text_English_4.png", FOLDER + "Text_English_1.png", FOLDER + "Singles_5.png",
            FOLDER + "Text_English_3.png", FOLDER + "Singles_6.png",
        },
        BattleFormat::SINGLES, std::vector<std::string>{"ninetales-alola", "ampharos", "ceruledge"},
        "Heatran floats in the air with its Air Balloon!  [item-revealed air-balloon: own heatran]\n"
        "Heatran's Air Balloon  [item-used: own heatran, air-balloon]\n"
        "Your Heatran: 198/198 (100%)\n"
        "Opponent's Alolan Ninetales: 100%\n"
        "===== Turn 1 =====\n"
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Heatran: 198/198 (100%) | Item: Air Balloon\n"
        "Opponent's side:\n"
        "  > Alolan Ninetales: 100%\n"
        "    Ampharos: not seen yet\n"
        "    Ceruledge: not seen yet\n"
        "\n"
        "Heatran used Flash Cannon!  [move-used: own heatran, flash-cannon]\n"
        "The opposing Ampharos has Mega Evolved into Mega Ampharos!  [mega-evolved: opponent ampharos, ampharos]\n"
        "The opposing Ampharos began charging power!  [other (BTL_STRID_SET_Juuden_E): opponent ampharos]\n"
        "Your Heatran: 198/198 (100%) -> 36/198 (18%)\n"
        "Opponent's Mega Ampharos: 42%\n"
        "===== Turn 2 =====\n"
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Heatran: 36/198 (18%) | Moves: Flash Cannon | Item: Air Balloon\n"
        "Opponent's side:\n"
        "  > Mega Ampharos: 42%\n"
        "    Alolan Ninetales: 100%\n"
        "    Ceruledge: not seen yet\n"
        "\n"
        "A critical hit!  [critical-hit]\n"
        "Your Heatran: 36/198 (18%) -> fainted\n"
        "Opponent's Mega Ampharos: 42% -> 15%\n"
        "Your Gallade: 169/169 (100%)\n"
    );
    //  This doesn't say who won, so the match isn't over yet.
    database.add<Test_MatchWatcher>(
        "Forfeit", std::vector<std::string>{FOLDER + "Text_English_5.png"},
        BattleFormat::SINGLES, std::vector<std::string>{},
        "The battle has ended due to a forfeit.  [battle-ended forfeit]\n"
    );
    //  The images are from different battles.
    database.add<Test_MatchWatcher>(
        "Doubles", std::vector<std::string>{FOLDER + "Doubles_2.png", FOLDER + "Doubles_1.png"},
        BattleFormat::DOUBLES, std::vector<std::string>{"garchomp", "dragonite"},
        "Opponent's Sneasler: 35%\n"
        "Opponent's Aerodactyl: 1%\n"
        "Your Archaludon: 165/165 (100%)\n"
        "Your Paldean Tauros Aqua Breed: 115/152 (76%)\n"
        "Your Mega Blaziken: 167/167 (100%)\n"
        "Your Farigiraf: 219/219 (100%)\n"
        "Opponent's Garchomp: 100%\n"
        "Opponent's Mega Dragonite: 100%\n"
        "===== Turn 1 =====\n"
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Mega Blaziken: 167/167 (100%)\n"
        "  > Farigiraf: 219/219 (100%)\n"
        "    Archaludon: 165/165 (100%)\n"
        "    Paldean Tauros Aqua Breed: 115/152 (76%)\n"
        "Opponent's side:\n"
        "  > Garchomp: 100%\n"
        "  > Mega Dragonite: 100%\n"
        "    Sneasler: 35%\n"
        "    Aerodactyl: 1%\n"
        "\n"
    );
}


}
}
}
