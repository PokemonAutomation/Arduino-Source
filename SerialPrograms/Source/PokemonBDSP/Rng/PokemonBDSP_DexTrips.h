/*  BDSP Dex Trips
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Trips away from the blinks that move the RNG on:
 *  scrolling or stepping through the Pokedex, and reopening the registered item menu.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_DexTrips_H
#define PokemonAutomation_PokemonBDSP_DexTrips_H

#include <stddef.h>
#include <stdint.h>
#include <chrono>
#include <memory>
#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
    class Logger;
    class VideoStream;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Scrolling the Pokedex list from one end to the other advances the RNG many times,
//  which reaches far-off targets sooner than waiting for blinks.

//  From the overworld, open the Pokedex list. The Pokedex must be in the menu.
bool open_pokedex(VideoStream& stream, ProControllerContext& context);

//  With the list open, scroll from one end to the other "passes" times.
//  A list that is not at either end is first moved to the top, which is not counted as a pass.
//  Returns how many passes were finished, and sets "positioned" if that first move was needed.
size_t scroll_pokedex(
    VideoStream& stream, ProControllerContext& context,
    size_t passes, bool& positioned
);



//  What trips to the Pokedex add, measured once per run, to plan the next trip.
//  Three kinds of trip are measured, each followed by finding the state again:
//  opening and closing the Pokedex alone, stepping between two entries,
//  and scrolling the list down and back up.
//  Steps and scrolls are counted after taking off what opening and closing adds.
//  Each is measured the first time a target is far enough away for it,
//  so steps can be used before a scroll has been measured.
struct DexPlan{
    enum class Kind{
        None,
        Scroll,
        Steps,
    };
    Kind kind = Kind::None;
    size_t count = 0;   //  passes for a scroll, moves for steps
    bool measure = false;   //  this trip measures its kind
};

class DexHistory{
public:
    void clear();

    //  False once scrolling was measured to add too few advances to be worth it.
    bool worth_scrolling() const{ return !m_too_few; }

    //  Whether all three kinds of trip have been measured.
    bool measured() const{ return m_open_measured && m_steps_measured && !m_scrolls.empty(); }
    bool open_measured() const{ return m_open_measured; }
    bool steps_measured() const{ return m_steps_measured; }

    //  The trip to make to get closer to a press "distance" advances away:
    //  a trip that measures a kind not measured yet,
    //  if the press is far enough away for it, or else one planned from what was measured.
    //  Each trip leaves enough to find the state again and reach the press,
    //  plus "extra_seconds" for anything the program does after the last trip.
    //  Scrolls leave a larger margin, since they vary more, and steps finish the rest.
    DexPlan plan(uint64_t distance, double advances_per_second, double extra_seconds) const;

    //  How many advances a trip should add on top of the blinks, opening and closing included.
    double expected_scroll(size_t passes) const;
    double expected_steps(size_t steps) const;

    //  How far past the blinks to look for the state after a trip.
    uint64_t scroll_search_margin(size_t passes) const;
    uint64_t step_search_margin(size_t steps) const;

    //  About how many advances trips can cover in "seconds",
    //  counting the time to open and close the Pokedex and find the state again.
    //  0 while nothing has been measured.
    uint64_t advances_within(double seconds, double advances_per_second) const;

    //  "advances" is what the whole trip added on top of the blinks.
    //  "seconds" is how long the steps or the scrolls took.
    //  "trip_seconds" is the whole trip, from leaving the blinks to finding the state again.
    void record_open(Logger& logger, int64_t advances, double trip_seconds);
    void record_steps(Logger& logger, size_t steps, int64_t advances, double seconds);
    //  "moves" is how many moves were made to get from the top to the step pair,
    //  which are taken off as steps.
    void record_scroll(Logger& logger, size_t passes, size_t moves, int64_t advances, double seconds);

private:
    double per_step() const;
    double per_pass() const;
    double pass_seconds() const;

private:
    bool m_open_measured = false;
    int64_t m_open = 0;             //  advances from opening and closing alone
    double m_trip_seconds = 0;      //  a trip with no steps, start to finish

    bool m_steps_measured = false;
    double m_per_step = 0;
    double m_step_seconds = 0;      //  per step

    struct ScrollSample{
        size_t passes;
        double advances;            //  without opening, closing and the moves
        double seconds;
    };
    std::vector<ScrollSample> m_scrolls;
    bool m_too_few = false;
};


//  What a trip away from the blinks did.
//  On success, the "recovery" passed to the trip is the state found after it,
//  with advances counted from it.
struct TripResult{
    bool success = false;
    std::string failure_reason;
    uint64_t new_base = 0;      //  where the new numbering starts, counted in the old numbering
    int64_t added = 0;          //  how many advances the trip added on top of the blinks
    double seconds = 0;         //  how long the scrolling or the steps took
    size_t passes = 0;          //  Pokedex scrolls: how many passes were made
    size_t moves = 0;           //  Pokedex scrolls: how many moves down to the step pair
};

//  The button presses of a Pokedex trip, from leaving the blinks to closing the Pokedex.
//  The trips below are these, then finding the state again.
struct DexTripPresses{
    WallClock left_at{};        //  when the blinks were left
    size_t passes = 0;          //  scrolls: how many passes were made
    size_t moves = 0;           //  scrolls: how many moves down to the step pair
    double seconds = 0;         //  how long the scrolling or the steps took
    std::string failure_reason;
};

//  The presses of dex_scroll_trip(), without finding the state again.
bool dex_scroll_presses(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    size_t passes, size_t pair_entry,
    DexTripPresses& presses
);

//  The presses of dex_step_trip(), without finding the state again.
bool dex_step_presses(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    size_t steps, std::chrono::milliseconds step_wait, bool& on_first,
    DexTripPresses& presses
);

//  From the overworld with the player's eye watched:
//  open the Pokedex and scroll the list "passes" times, an even number so it ends at the top,
//  then move down to the step pair: "pair_entry" is the upper of the two, counted from 1 at the top.
//  Then come back and find the state again,
//  looking up to "search_margin" advances past the blinks alone.
//  The cursor ends on the upper entry of the pair.
TripResult dex_scroll_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config,
    size_t passes, size_t pair_entry, uint64_t search_margin,
    BlinkRecovery& recovery
);

//  From the overworld with the player's eye watched:
//  open the Pokedex and move the cursor between two entries next to each other "steps" times,
//  waiting "step_wait" after each move, then come back and find the state again,
//  looking up to "search_margin" advances past the blinks alone.
//  The cursor must already be on one of the two, and "on_first" says which: true for the upper one.
//  It is updated for where the cursor ends up.
TripResult dex_step_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config,
    size_t steps, std::chrono::milliseconds step_wait, bool& on_first, uint64_t search_margin,
    BlinkRecovery& recovery
);

//  From the overworld with the player's eye watched: close the dialogue box
//  and open the registered item menu again, "reopens" times in a row, then find the state again.
//  Each reopen should add one advance on top of the blinks,
//  which moves which advances a press can reach.
TripResult reopen_blinks_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config, size_t reopens,
    BlinkRecovery& recovery
);


}
}
}
#endif
