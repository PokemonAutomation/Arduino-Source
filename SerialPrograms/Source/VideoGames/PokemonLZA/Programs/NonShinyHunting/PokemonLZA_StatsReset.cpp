/*  Stats Reset
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "CommonTools/StartupChecks/VideoResolutionCheck.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "VideoGames/PokemonLZA/Inference/Battles/PokemonLZA_RunFromBattleDetector.h"
#include "VideoGames/PokemonLZA/Inference/Boxes/PokemonLZA_IvJudgeReader.h"
#include "VideoGames/PokemonLZA/Inference/PokemonLZA_OverworldPartySelectionDetector.h"
#include "VideoGames/PokemonLZA/Programs/PokemonLZA_GameEntry.h"
#include "VideoGames/PokemonLZA/Programs/PokemonLZA_BasicNavigation.h"
#include "VideoGames/PokemonLZA/Programs/PokemonLZA_FastTravelNavigation.h"
#include "VideoGames/PokemonLZA/Programs/PokemonLZA_MenuNavigation.h"
#include "VideoGames/PokemonLZA/Programs/PokemonLZA_TrainerBattle.h"
#include "PokemonLZA_StatsReset.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLZA{


StatsReset_Descriptor::StatsReset_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonLZA:StatsReset",
        STRING_POKEMON + " LZA", "Stats Reset",
        "Programs/PokemonLZA/StatsReset.html",
        "Repeatedly catch/receive " + STRING_POKEMON + " until you get the stats you want.",
        PanelQualityStanding::OFFICIAL,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}
struct StatsReset_Descriptor::Stats : public StatsTracker{
    Stats()
        : attempts(m_stats["Attempts"])
        , catch_fail(m_stats["Catch Fails"])
        , errors(m_stats["Errors"])
        , matches(m_stats["Matches"])
    {
        m_display_order.emplace_back(Stat("Attempts"));
        m_display_order.emplace_back(Stat("Catch Fails"));
        m_display_order.emplace_back(Stat("Errors"));
        m_display_order.emplace_back(Stat("Matches"));
    }

    std::atomic<uint64_t>& attempts;
    std::atomic<uint64_t>& catch_fail;
    std::atomic<uint64_t>& errors;
    std::atomic<uint64_t>& matches;
};
std::unique_ptr<StatsTracker> StatsReset_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}



StatsReset::StatsReset()
    : GO_HOME_WHEN_DONE(true)
    , LANGUAGE(
        "<b>Game Language:</b>",
        IV_READER().languages(),
        LockMode::LOCK_WHILE_RUNNING
    )
    , POKEMON(
        "<b>Gift " + STRING_POKEMON + ":</b>",
        {
            {GiftPokemon::FLOETTE,      "floette",      "Floette" },
            {GiftPokemon::GENESECT,     "genesect",     "Genesect" },
            {GiftPokemon::MAGEARNA,     "magearna",     "Magearna"},
            {GiftPokemon::MARSHADOW,    "marshadow",    "Marshadow"},
            {GiftPokemon::MELTAN,       "meltan",       "Meltan"  },
            {GiftPokemon::MELMETAL,     "melmetal",     "Melmetal"},
            {GiftPokemon::VOLCANION,    "volcanion",    "Volcanion"},
            {GiftPokemon::HOOPA,        "hoopa",        "Hoopa"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        GiftPokemon::FLOETTE
    )
    , RIGHT_SCROLLS(
        "<b>" + STRING_POKEBALL + " Right-Scrolls:</b><br>"
                                  "Scroll this many balls to the right. Negative will scroll to the left.",
        LockMode::UNLOCK_WHILE_RUNNING,
        0, -15, 15
    )
    , SCROLL_HOLD(
        "<b>Scroll Hold:</b><br>"
        "When scrolling to the desired ball, hold the dpad button for this long.",
        LockMode::UNLOCK_WHILE_RUNNING,
        "120 ms"
    )
    , SCROLL_RELEASE(
        "<b>Scroll Release:</b><br>"
        "When scrolling to the desired ball, release dpad button for this long before the next scroll.",
        LockMode::UNLOCK_WHILE_RUNNING,
        "80 ms"
    )
    , POST_THROW_WAIT(
        "<b>Post-Throw Wait:</b><br>Wait this long after throwing a ball before resetting.",
        LockMode::UNLOCK_WHILE_RUNNING,
        "6000 ms"
    )
    , DOWN_SCROLLS(
        "<b>Donut Down-Scrolls:</b><br>"
        "Scroll this many donuts down. Input a negative number to scroll up instead.",
        LockMode::UNLOCK_WHILE_RUNNING,
        0, -50, 50
    )
    , HP("<b>HP:</b>")
    , ATTACK("<b>Attack:</b>", IvJudgeFilter::NoGood)
    , DEFENSE("<b>Defense:</b>")
    , SPATK("<b>Sp. Atk:</b>")
    , SPDEF("<b>Sp. Def:</b>")
    , SPEED("<b>Speed:</b>")
    , NOTIFICATION_PROGRAM_FINISH("Program Finished", true, true, ImageAttachmentMode::JPG)
    , NOTIFICATIONS({
        &NOTIFICATION_PROGRAM_FINISH,
        &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);

    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(POKEMON);
    PA_ADD_OPTION(RIGHT_SCROLLS);
    PA_ADD_OPTION(SCROLL_HOLD);
    PA_ADD_OPTION(SCROLL_RELEASE);
    PA_ADD_OPTION(POST_THROW_WAIT);
    PA_ADD_OPTION(DOWN_SCROLLS);
    PA_ADD_OPTION(BATTLE_AI);
    PA_ADD_OPTION(HP);
    PA_ADD_OPTION(ATTACK);
    PA_ADD_OPTION(DEFENSE);
    PA_ADD_OPTION(SPATK);
    PA_ADD_OPTION(SPDEF);
    PA_ADD_OPTION(SPEED);

    PA_ADD_OPTION(NOTIFICATIONS);

    StatsReset::on_config_value_changed(this);
    POKEMON.add_listener(*this);
}

StatsReset::~StatsReset(){
    POKEMON.remove_listener(*this);
}

void StatsReset::on_config_value_changed(void* object){
    ConfigOptionState state_ball = (
        POKEMON == GiftPokemon::GENESECT ||
        POKEMON == GiftPokemon::MARSHADOW ||
        POKEMON == GiftPokemon::MELTAN ||
        POKEMON == GiftPokemon::VOLCANION
    )
        ? ConfigOptionState::ENABLED
        : ConfigOptionState::HIDDEN;
    ConfigOptionState state_donut = (
        POKEMON == GiftPokemon::GENESECT ||
        POKEMON == GiftPokemon::MELMETAL ||
        POKEMON == GiftPokemon::HOOPA
    )
        ? ConfigOptionState::ENABLED
        : ConfigOptionState::HIDDEN;
    ConfigOptionState state_battle = (POKEMON == GiftPokemon::HOOPA)
        ? ConfigOptionState::ENABLED
        : ConfigOptionState::HIDDEN;
    RIGHT_SCROLLS.set_visibility(state_ball);
    SCROLL_HOLD.set_visibility(state_ball);
    SCROLL_RELEASE.set_visibility(state_ball);
    POST_THROW_WAIT.set_visibility(state_ball);
    DOWN_SCROLLS.set_visibility(state_donut);
    BATTLE_AI.set_visibility(state_battle);
}

void StatsReset::enter_portal(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    pbf_press_button(context, BUTTON_A, 50ms, 1s);
    int8_t scrolls = DOWN_SCROLLS;
    DpadPosition direction;
    if (scrolls >= 0){
        direction = DPAD_DOWN;
    }else{
        direction = DPAD_UP;
        scrolls = -scrolls;
    }
    while (scrolls != 0){
        pbf_press_dpad(context, direction, 50ms, 500ms);
        scrolls--;
    }
    pbf_mash_button(context, BUTTON_A, 5s);
    pbf_press_button(context, BUTTON_PLUS, 5s, 500ms);

    OverworldPartySelectionWatcher overworld(COLOR_WHITE, &env.console.overlay());

    context.wait_for_all_requests();

    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            pbf_mash_button(context, BUTTON_B, 30s);
        },
        {
            overworld,
        }
    );

    if (ret == 0){
        env.log_debug("Detected overworld");
        context.wait_for_all_requests();
    }
}

void StatsReset::run_battle(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    bool attempt_move,
    bool use_plus_move,
    bool use_mega
){
    RunFromBattleWatcher battle_menu(COLOR_GREEN, &env.console.overlay(), 10ms);

    context.wait_for_all_requests();
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            pbf_mash_button(context, BUTTON_B, 120s);
        },
        {
            battle_menu,
        }
    );

    if (ret == 0){
        env.log_debug("Detected battle menu");
        if (use_mega){
            pbf_press_button(context, BUTTON_RCLICK, 50ms, 500ms);
            pbf_wait(context, 12s);
        }
        if (attempt_move){
            pbf_press_button(context, BUTTON_Y, 50ms, 500ms);
            ssf_press_button(context, BUTTON_ZL, 0ms, 4s, 200ms);
            if (use_plus_move){
                pbf_wait(context, 500ms);
                pbf_press_button(context, BUTTON_PLUS, 50ms, 500ms);
            }
            pbf_mash_button(context, BUTTON_A, 4s);
        }
        context.wait_for_all_requests();
    }
}

void StatsReset::run_catch(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    int8_t scrolls = RIGHT_SCROLLS;
    DpadPosition direction;
    if (scrolls >= 0){
        direction = DPAD_RIGHT;
    }else{
        direction = DPAD_LEFT;
        scrolls = -scrolls;
    }

    Milliseconds hold = SCROLL_HOLD;
    Milliseconds cool = SCROLL_RELEASE;

    ssf_press_button(
        context,
        BUTTON_ZL | BUTTON_ZR,
        500ms, 500ms + (hold + cool) * scrolls,
        0ms
    );

    while (scrolls != 0){
        pbf_press_dpad(context, direction, hold, cool);
        scrolls--;
    }

    pbf_wait(context, POST_THROW_WAIT);
}

void StatsReset::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    assert_16_9_720p_min(env.logger(), env.console);

    //  Connect the controller.
    require_player(env.console, context, BUTTON_L);

    StatsReset_Descriptor::Stats& stats = env.current_stats<StatsReset_Descriptor::Stats>();

    VideoSnapshot screen;
    while (true){
        env.update_stats();
        context.wait_for_all_requests();

        if (POKEMON == GiftPokemon::FLOETTE || POKEMON == GiftPokemon::MAGEARNA){
            //  fly to Quasartico Inc.
            FastTravelState travel_status = open_map_and_fly_to(env.console, context, LANGUAGE, Location::QUASARTICO_INC);
            if (travel_status != FastTravelState::SUCCESS){
                stats.errors++;
                env.update_stats();
                OperationFailedExceptionWithScreenshot::fire(
                    ErrorReportMode::SEND_ERROR_REPORT,
                    "Failed to travel to Quasartico Inc.",
                    env.console
                );
            }
            context.wait_for(100ms);
            env.log_info("Detected overworld. Fast traveled to Quasartico Inc.");

            //  move to the door
            for (int i = 0; i < 4; ++i){
                pbf_press_button(context, BUTTON_Y, 100ms, 1s);
            }
            context.wait_for_all_requests();
            run_towards_gate_with_A_button(env.console, context, 0, +1, Seconds(2));
            if (POKEMON == GiftPokemon::FLOETTE){
                pbf_mash_button(context, BUTTON_A, 30s);
            }
            if (POKEMON == GiftPokemon::MAGEARNA){
                pbf_mash_button(context, BUTTON_A, Seconds(2));
                context.wait_for_all_requests();
                wait_until_overworld(env.console, context, Seconds(10));
                run_towards_gate_with_A_button(env.console, context, +0.15, +1, Seconds(3));
                pbf_mash_button(context, BUTTON_A, 30s);
            }
        }

        if (POKEMON == GiftPokemon::MELTAN || POKEMON == GiftPokemon::MELMETAL){
            //  fly to Lysandre Café, replace with OCR in the future
            FastTravelState travel_status = open_map_and_fly_to(
                env.console,
                context,
                LANGUAGE,
                Location::LYSANDRE_CAFE
            );
            if (travel_status != FastTravelState::SUCCESS){
                stats.errors++;
                env.update_stats();
                OperationFailedExceptionWithScreenshot::fire(
                    ErrorReportMode::SEND_ERROR_REPORT,
                    "Failed to travel to Lysandre Café",
                    env.console
                );
            }
            context.wait_for(100ms);
            env.log_info("Detected overworld. Fast traveled to Lysandre Café");

            //  move to the staircase
            pbf_move_left_joystick(context, {-1, -0.05}, 200ms, 500ms);
            pbf_press_button(context, BUTTON_L, 50ms, 500ms);
            ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
            pbf_move_left_joystick(context, {0, +1}, 6s, 500ms);
            pbf_move_left_joystick(context, {1, 0.45}, 200ms, 500ms);
            pbf_press_button(context, BUTTON_L, 50ms, 500ms);
            ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
            pbf_move_left_joystick(context, {0, +1}, 8s, 500ms);
            if (POKEMON == GiftPokemon::MELTAN){
                //  start battle, knock out in one move
                run_battle(env, context, true);

                //  expected knock out, throw ball
                run_catch(env, context);

                pbf_mash_button(context, BUTTON_A, 10s);
            }
            if (POKEMON == GiftPokemon::MELMETAL){
                enter_portal(env, context);

                pbf_press_button(context, BUTTON_L, 50ms, 500ms);
                ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
                pbf_move_left_joystick(context, {0, +1}, 2s, 1s);
                pbf_move_left_joystick(context, {+1, 0}, 200ms, 500ms);
                pbf_press_button(context, BUTTON_L, 50ms, 500ms);
                ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
                pbf_move_left_joystick(context, {0, +1}, 1s, 1s);
                pbf_move_left_joystick(context, {-1, +1}, 200ms, 500ms);
                pbf_press_button(context, BUTTON_L, 50ms, 500ms);
                ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
                pbf_move_left_joystick(context, {+0.05, +1}, 3s, 1s);

                pbf_mash_button(context, BUTTON_A, 4s);
            }
        }

        if (POKEMON == GiftPokemon::GENESECT){
            //  fly to wild zone 13
            FastTravelState travel_status = open_map_and_fly_to(
                env.console,
                context,
                LANGUAGE,
                Location::WILD_ZONE_13
            );
            if (travel_status != FastTravelState::SUCCESS){
                stats.errors++;
                env.update_stats();
                OperationFailedExceptionWithScreenshot::fire(
                    ErrorReportMode::SEND_ERROR_REPORT,
                    "Failed to travel to Wild Zone 13",
                    env.console
                );
            }
            context.wait_for(100ms);
            env.log_info("Detected overworld. Fast traveled to Wild Zone 13");

            //  move to the portal
            run_towards_gate_with_A_button(env.console, context, 0, +1, Seconds(5));
            pbf_mash_button(context, BUTTON_A, 4s);

            ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
            pbf_move_left_joystick(context, {0.6, +1}, 2500ms, 500ms);

            enter_portal(env, context);
            pbf_wait(context, 5s);

            //  initiate battle
            pbf_press_button(context, BUTTON_L, 50ms, 500ms);
            ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
            pbf_move_left_joystick(context, {0, +1}, 15s, 1s);
            pbf_move_left_joystick(context, {-1, 0}, 200ms, 500ms);
            pbf_press_button(context, BUTTON_L, 50ms, 500ms);
            ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
            pbf_move_left_joystick(context, {0.2, +1}, 15s, 1s);

            run_battle(env, context);

            run_catch(env, context);
            pbf_mash_button(context, BUTTON_A, 5s);
        }

        if (POKEMON == GiftPokemon::VOLCANION){
            //  fly to research lab
            FastTravelState travel_status = open_map_and_fly_to(env.console, context, LANGUAGE, Location::POKEMON_RESEARCH_LAB);
            if (travel_status != FastTravelState::SUCCESS){
                stats.errors++;
                env.update_stats();
                OperationFailedExceptionWithScreenshot::fire(
                    ErrorReportMode::SEND_ERROR_REPORT,
                    "Failed to travel to Research Lab",
                    env.console
                );
            }
            context.wait_for(100ms);
            env.log_info("Detected overworld. Fast traveled to Research Lab");

            run_towards_gate_with_A_button(env.console, context, 0, +1, Seconds(5));
            pbf_mash_button(context, BUTTON_A, 10s);

            //  elevator sequence
            run_towards_gate_with_A_button(env.console, context, 0, +1, Seconds(5));
            pbf_press_button(context, BUTTON_A, 50ms, 1s);
            pbf_press_button(context, BUTTON_A, 50ms, 1s);
            pbf_press_dpad(context, DPAD_DOWN, 50ms, 1s);
            pbf_mash_button(context, BUTTON_A, 10s);

            pbf_move_left_joystick(context, {+0.7, +1}, 1s, 500ms);
            pbf_move_left_joystick(context, {+0.6, -1}, 1s, 500ms);

            pbf_mash_button(context, BUTTON_A, 30s);

            run_battle(env, context, true, true);
            //  additional delay because Fissure takes longer to launch
            pbf_wait(context, 4s);

            run_catch(env, context);
            pbf_mash_button(context, BUTTON_A, 20s);
        }

        if (POKEMON == GiftPokemon::MARSHADOW){
            //  assume user is already at the nearest Pokémon Center, run towards the shadow
            //  no additional flying since this is time sensitive
            pbf_move_left_joystick(context, {-0.3, -1}, 4500ms, 500ms);
            pbf_press_button(context, BUTTON_L, 50ms, 500ms);
            pbf_move_left_joystick(context, {-0.5, 1}, 100ms, 500ms);
            pbf_press_button(context, BUTTON_L, 50ms, 500ms);
            context.wait_for_all_requests();
            run_towards_gate_with_A_button(env.console, context, 0, +1, Seconds(10));

            pbf_mash_button(context, BUTTON_A, 20s);
            run_battle(env, context, true, true, true);
            //  additional delay because Dragon Ascent takes longer to launch
            pbf_wait(context, 1s);

            run_catch(env, context);
            pbf_mash_button(context, BUTTON_A, 7s);
        }

        if (POKEMON == GiftPokemon::HOOPA){
            //  run to holovator from bleu pokemon center
            pbf_move_left_joystick(context, {1, -0.5}, 200ms, 500ms);
            pbf_press_button(context, BUTTON_Y, 100ms, 1s);
            pbf_move_left_joystick(context, {-0.14, -1}, 200ms, 500ms);
            pbf_press_button(context, BUTTON_L, 50ms, 500ms);
            ssf_press_button(context, BUTTON_B, 0ms, 1s, 0ms);
            pbf_move_left_joystick(context, {0, 1}, 6s, 0ms);
            pbf_move_left_joystick(context, {0.05, 1}, 4800ms, 0ms);
            pbf_mash_button(context, BUTTON_A, 1s);
            context.wait_for_all_requests();
            wait_until_overworld(env.console, context, 10s);

            //  run to the right of roof
            pbf_press_button(context, BUTTON_Y, 100ms, 1s);
            pbf_move_left_joystick(context, {1, 0.12}, 200ms, 500ms);
            for (int i = 0; i < 6; ++i){
                pbf_press_button(context, BUTTON_Y, 100ms, 1s);
            }

            ssf_press_button(context, BUTTON_B, 0ms, 1s, 0ms);
            pbf_move_left_joystick(context, {1, 0.12}, 1s, 500ms);

            //  run forward to the ladder
            pbf_move_left_joystick(context, {0, 1}, 200ms, 500ms);
            for (int i = 0; i < 5; ++i){
                pbf_press_button(context, BUTTON_Y, 100ms, 1s);
            }

            ssf_press_button(context, BUTTON_B, 0ms, 1s, 0ms);
            pbf_move_left_joystick(context, {0, 1}, 1s, 500ms);

            pbf_press_button(context, BUTTON_Y, 100ms, 1s);
            pbf_press_button(context, BUTTON_Y, 100ms, 1s);

            ssf_press_button(context, BUTTON_B, 0ms, 1s, 0ms);
            pbf_move_left_joystick(context, {-0.2, 1}, 4s, 0ms);
            ssf_press_button(context, BUTTON_B, 0ms, 1s, 0ms);
            pbf_move_left_joystick(context, {-0.8, 1}, 1500ms, 0ms);

            //  climb ladder
            pbf_mash_button(context, BUTTON_A, 500ms);
            pbf_move_left_joystick(context, {0, 1}, 8s, 1500ms);

            ssf_press_button(context, BUTTON_B, 0ms, 1s, 0ms);
            pbf_move_left_joystick(context, {-1, 0}, 2s, 0ms);

            enter_portal(env, context);
            context.wait_for(100ms);

            //  run toward hoopa to start battle
            ssf_press_button(context, BUTTON_B, 0ms, 1s, 0ms);
            pbf_move_left_joystick(context, {0, 1}, 8s, 0ms);

            RunFromBattleWatcher battle_menu(COLOR_GREEN, &env.console.overlay(), 10ms);
            OverworldPartySelectionWatcher overworld(COLOR_WHITE, &env.console.overlay(), 100ms);
            TrainerBattleState battle_state(BATTLE_AI);
            context.wait_for_all_requests();
            bool has_error = false;
            while (true){
                int ret = run_until<ProControllerContext>(
                    env.console, context,
                    [](ProControllerContext& context){
                        pbf_mash_button(context, BUTTON_B, 120s);
                    },
                    {
                        battle_menu,
                        overworld,
                    }
                );

                switch (ret){
                case 0:
                    env.log_debug("Detected battle menu.");
                    if (!battle_state.attempt_one_attack(env, env.console, context)){
                        pbf_press_button(context, BUTTON_UP, 500ms, 1s);
                    }
                    continue;
                case 1:
                    env.log_debug("Detected overworld.");
                    break;
                default:
                    has_error = true;
                    break;
                }
                break;
            }
            if (has_error){
                stats.errors++;
                env.log_warning("Error during battle.");
                //  fail safely and start over
                go_home(env.console, context);
                reset_game_from_home(env, env.console, context, true);
                continue;
            }
            context.wait_for(100ms);
            //  run toward hoopa to catch
            run_towards_gate_with_A_button(env.console, context, 0.063, 1, 2s);
            pbf_mash_button(context, BUTTON_A, 1s);
        }

        context.wait_for_all_requests();
        {
            BlackScreenOverWatcher detector;
            OverworldPartySelectionWatcher overworld(COLOR_WHITE, &env.console.overlay());
            RunFromBattleWatcher battle_menu(COLOR_GREEN, &env.console.overlay(), 10ms);
            int result = run_until<ProControllerContext>(
                env.console, context,
                [this](ProControllerContext& context){
                    if (POKEMON == GiftPokemon::FLOETTE || POKEMON == GiftPokemon::MELMETAL){
                        pbf_mash_button(context, BUTTON_A, 60s);
                    }else if (POKEMON == GiftPokemon::MAGEARNA){
                        pbf_mash_button(context, BUTTON_A, 60s);
                    }else if (POKEMON == GiftPokemon::HOOPA){
                        pbf_mash_button(context, BUTTON_A, 120s);
                    }else{
                        pbf_mash_button(context, BUTTON_A, 30s);
                    }
                },
                {
                    detector,
                    overworld,
                    battle_menu
                }
            );
            switch (result){
            case 0:
                env.log_info(STRING_POKEMON + " dialog finished.", COLOR_PURPLE);
                break;
            case 1:
                env.log_info("Early overworld, catch failed", COLOR_PURPLE);
                stats.catch_fail++;
                go_home(env.console, context);
                reset_game_from_home(env, env.console, context, true);
                continue;
            case 2:
                env.log_info("Still in battle, catch failed", COLOR_PURPLE);
                stats.catch_fail++;
                go_home(env.console, context);
                reset_game_from_home(env, env.console, context, true);
                continue;
            default:
                stats.errors++;
                env.log_warning(STRING_POKEMON + " dialog timed out.");
                //  fail safely and start over
                go_home(env.console, context);
                reset_game_from_home(env, env.console, context, true);
                continue;
            }
        }

        overworld_to_box_system(env.console, context);
        pbf_press_button(context, BUTTON_RCLICK, 500ms, 500ms);
        stats.attempts++;
        context.wait_for_all_requests();

        {
            IvJudgeReaderScope reader(env.console, LANGUAGE);
            screen = env.console.video().snapshot();
            IvJudgeReader::Results results = reader.read(env.console, screen);
            bool ok = true;
            ok &= HP.matches(stats.errors, results.hp);
            ok &= ATTACK.matches(stats.errors, results.attack);
            ok &= DEFENSE.matches(stats.errors, results.defense);
            ok &= SPATK.matches(stats.errors, results.spatk);
            ok &= SPDEF.matches(stats.errors, results.spdef);
            ok &= SPEED.matches(stats.errors, results.speed);
            if (ok){
                break;
            }
        }

        pbf_mash_button(context, BUTTON_B, 3s);
        go_home(env.console, context);
        reset_game_from_home(env, env.console, context, true);
    }

    stats.matches++;
    env.update_stats();
    env.log_info("Result Found!", COLOR_BLUE);

    pbf_wait(context, 5000ms);
    pbf_press_button(context, BUTTON_CAPTURE, 2000ms, 5000ms);

    send_program_finished_notification(
        env, NOTIFICATION_PROGRAM_FINISH,
        "Found a match!",
        screen, false
    );
    GO_HOME_WHEN_DONE.run_end_of_program(context);
}


}
}
}

