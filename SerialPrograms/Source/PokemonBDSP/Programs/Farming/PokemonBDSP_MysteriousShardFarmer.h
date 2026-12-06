/*  Mysterious Shard Farmer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Digs in the Grand Underground until enough Mysterious Shards S and L have
 *  been collected for the Ramanas Park slates.
 *
 *  The routine follows the approach of Uru's Poke-Controller command
 *  "BDSP_nazo" v1.1 (https://note.com/uruhakua/n/nc96a0020fe65): walk
 *  diagonally underground mashing R and A until a dig starts, strike a fixed
 *  12-spot pattern that hits every 3x3 block of the 13x10 wall, dig out any
 *  shard found, then hammer until the wall collapses and count the results.
 *
 *  Differences from the original: cells are read only under the cursor and a
 *  shard must out-score every wall template there, the dig/end screens are
 *  found without reading text, and results are read with English OCR.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_MysteriousShardFarmer_H
#define PokemonAutomation_PokemonBDSP_MysteriousShardFarmer_H

#include <utility>
#include <vector>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "PokemonBDSP/Inference/PokemonBDSP_UndergroundTemplates.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{



class MysteriousShardFarmer_Descriptor : public SingleSwitchProgramDescriptor{
public:
    MysteriousShardFarmer_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


class MysteriousShardFarmer : public SingleSwitchProgramInstance{
public:
    using Descriptor = MysteriousShardFarmer_Descriptor;
    MysteriousShardFarmer();
    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    //  State of one dig.
    struct Run{
        int col = 0;
        int row = 0;
        bool wall_done = false;     //  A text box came up: the wall collapsed or everything was dug up.
        std::vector<std::pair<int, int>> finds;     //  Cells where something other than wall showed.
    };

    bool dig_screen_shown(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    bool dialog_shown(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    void go_underground(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    void return_to_surface(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    void search(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    //  Walk to the dig spots shown on the minimap. Returns false if the
    //  minimap couldn't be read, so the blind search should be used instead.
    bool navigate(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    bool try_dig_here(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    //  Face "direction", press A, and dig if the wall is bulging.
    bool try_dig_facing(SingleSwitchProgramEnvironment& env, ProControllerContext& context, const JoystickPosition& direction);
    //  Press R, find the sparkle on screen, walk to it and dig.
    bool sweep_wall(SingleSwitchProgramEnvironment& env, ProControllerContext& context, int map_dx, int map_dy);
    PingReading ping(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    bool dig_at_ping(SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t rounds = 2);

    void dig_site(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    void move_to(ProControllerContext& context, Run& run, int col, int row);
    DigCellReading read_cell(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Run& run);
    DigCellReading dig_cell(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Run& run);
    void dig_shard(
        SingleSwitchProgramEnvironment& env, ProControllerContext& context, Run& run,
        const char* label, int left, int top, int size
    );
    void hammer_until_done(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Run& run);
    void read_results(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    uint64_t points() const{ return m_shards_l + m_shards_s / 3; }

private:
    StaticTextOption m_instructions;
    SimpleIntegerOption<uint16_t> TARGET_POINTS;
    SimpleIntegerOption<uint16_t> MAP_MOVES;
    SimpleIntegerOption<uint16_t> SEARCH_STEPS;
    SimpleIntegerOption<uint32_t> MAX_TRIPS;

    //  Which other items to dig out. Items are told apart by colour before
    //  they're dug, so each box covers the items that share a colour.
    StaticTextOption m_items_text;
    BooleanCheckBoxOption DIG_PINK;
    BooleanCheckBoxOption DIG_RED;
    BooleanCheckBoxOption DIG_BLUE;
    BooleanCheckBoxOption DIG_GREEN;
    BooleanCheckBoxOption DIG_WHITE;
    BooleanCheckBoxOption DIG_CYAN;
    BooleanCheckBoxOption DIG_VIOLET;
    BooleanCheckBoxOption DIG_GOLD;
    BooleanCheckBoxOption DIG_SALMON;
    BooleanCheckBoxOption DIG_OTHER;
    bool wanted(const std::string& colour) const;

    EventNotificationOption NOTIFICATION_STATUS_UPDATE;
    EventNotificationsOption NOTIFICATIONS;

    uint64_t m_shards_s = 0;
    uint64_t m_shards_l = 0;
};



}
}
}
#endif
