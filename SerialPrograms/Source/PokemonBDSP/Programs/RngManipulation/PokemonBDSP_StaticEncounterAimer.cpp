/*  BDSP Static Encounter Aimer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP_SecretBaseNavigation.h"
#include "PokemonBDSP_StaticEncounterAimer.h"
#include "PokemonBDSP_StaticNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


StaticEncounterAimer::StaticEncounterAimer(
    BooleanCheckBoxOption& draw_eye_box, BoxConfirmButton& use_eye_box,
    BlinkCollectionDisplay& collection_display, RngStateDisplay& state_display, RngTargetDisplay& target_display
)
    : m_draw_eye_box(draw_eye_box)
    , m_use_eye_box(use_eye_box)
    , m_state_display(state_display)
    , m_target_display(target_display)
    , m_advancer(collection_display, state_display)
{}

void StaticEncounterAimer::reset_run(
    const StaticEncounter& encounter, BoxOption& eye_box, uint8_t synchronize_nature,
    uint64_t dex_search_advances, int64_t correction
){
    m_advancer.reset_run();
    m_encounter = &encounter;
    m_eye_box = &eye_box;
    m_synchronize_nature = synchronize_nature;
    m_dex_search_advances = dex_search_advances;
    m_correction.reset(correction);
}


bool StaticEncounterAimer::run(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!find_state_outside(env, context, attempt)
        || !walk_in(env, context, attempt)
        || !find_state_inside(env, context, attempt)
    ){
        return false;
    }
    if (!aim_inside(env, context, attempt)){
        //  Keep the blinks next to the Pokemon, to use as test data.
        //  After stepping up, they were saved already.
        if (!(attempt.interacted && m_encounter->interaction == StaticInteraction::StepUp)){
            m_advancer.save_record_with_pokemon(env, "abandoned");
        }
        return false;
    }
    return press_a_on_time(env, context, attempt);
}


StaticAttempt StaticEncounterAimer::to_judge(const Attempt& attempt) const{
    StaticAttempt result;
    result.base_state = attempt.base_state;
    result.pokemon = attempt.pokemon;
    result.synchronize_nature = m_synchronize_nature;
    result.target_advance = attempt.target;
    result.target = attempt.target_result;
    result.radius = 40;
    result.humanoids = m_encounter->humanoids;
    return result;
}


bool StaticEncounterAimer::find_state_outside(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (m_encounter->recovery_place == StaticRecoveryPlace::SecretBase){
        if (!enter_secret_base(env, context, attempt.failure)){
            return false;
        }
        TargetAdvancerConfig config;
        config.humanoids = 1;
        if (!m_advancer.start_attempt(
            env, context, *m_eye_box, m_draw_eye_box, m_use_eye_box, config,
            secret_base_blink_scene(), "Secret base"
        )){
            attempt.failure = m_advancer.failure();
            return false;
        }
        return true;
    }

    //  By default, the number of humanoids is found from the blinks.
    if (!m_advancer.start_attempt(
        env, context, *m_eye_box, m_draw_eye_box, m_use_eye_box, TargetAdvancerConfig(),
        m_encounter->outside_eye_steadiness
    )){
        attempt.failure = m_advancer.failure();
        return false;
    }
    return true;
}


bool StaticEncounterAimer::walk_in(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    const BlinkRecovery& recovery = m_advancer.recovery();
    attempt.base_state = recovery.state;
    attempt.leave_advance = recovery.clock.advance_at(current_time());
    env.log_info("Leaving the blinks at advance " + std::to_string(attempt.leave_advance) + ".", COLOR_BLUE);
    m_advancer.stop_watching();
    if (m_encounter->recovery_place == StaticRecoveryPlace::SecretBase
        && !leave_secret_base_to_overworld(env, context, attempt.failure)
    ){
        return false;
    }
    return walk_to_static_pokemon(env, context, *m_encounter, attempt.failure);
}


bool StaticEncounterAimer::find_state_inside(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!m_advancer.watch_player_eye(
        env, context, m_encounter->beside_eye_box, nullptr, m_encounter->eye_steadiness
    )){
        attempt.failure = m_advancer.failure();
        return false;
    }

    BlinkRecoveryConfig config;
    config.humanoids = m_encounter->humanoids;
    config.slots = {0};

    PokemonBlinkModel model;
    model.humanoids = m_encounter->humanoids;
    model.pokemon = m_encounter->pokemon;
    model.tick_seconds = GameSettings::instance().BLINK_TICK_SECONDS;

    //  Looking much further than the walk in takes risks a wrong match when a blink is misread.
    if (!m_advancer.find_state_with_pokemon(
        env, context, config, model, attempt.base_state,
        attempt.leave_advance, attempt.leave_advance + 4000
    )){
        attempt.failure = m_advancer.failure();
        return false;
    }

    uint64_t first = m_advancer.pokemon_state().guesses[0].first_advance;
    env.log_info("The walk in added " + std::to_string(first - attempt.leave_advance) + " advances.", COLOR_BLUE);
    return true;
}


bool StaticEncounterAimer::choose_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    TargetAdvancerConfig config;
    //  From leaving the blinks to the Pokemon being made, with a second to plan the press.
    config.lead_seconds = m_encounter->interact_ahead_seconds + 1 + m_encounter->battle_gap_seconds;
    config.dex_scrolling = true;
    config.max_target_advances = m_dex_search_advances;

    //  The Pokemon is made "delay" advances after the rolls aimed at.
    uint64_t delay = m_correction.apply(m_encounter->start_advances);
    if (!m_advancer.reach_target_with_pokemon(
        env, context, config, delay, attempt.search,
        [&](uint64_t target){
            BdspStaticSearcher searcher(
                m_advancer.pokemon_state().base_state, attempt.pokemon, 0, m_synchronize_nature
            );
            attempt.target_result = BdspPokemonDetails(attempt.pokemon.species, searcher.generate(target));
            m_target_display.set_target(attempt.target_result, m_state_display.from_first_state(target));
        }
    )){
        attempt.failure = m_advancer.failure();
        return false;
    }

    //  Pokedex trips may have moved the state advances are counted from.
    attempt.base_state = m_advancer.pokemon_state().base_state;
    attempt.target = m_advancer.target_advance();
    attempt.rolls_wanted = attempt.target - delay;
    attempt.have_press = false;
    log_target(env.logger(), "Target", attempt.target, attempt.target_result);
    env.log_info("Pressing in about " + tostr_default(seconds_between(current_time(), estimate_press_time(attempt))) + "s.",
        COLOR_BLUE);
    return true;
}


WallClock StaticEncounterAimer::estimate_press_time(const Attempt& attempt) const{
    const PokemonBlinkRecovery& pokemon_state = m_advancer.pokemon_state();
    //  Before interacting, its rolls are still to come.
    uint64_t oldest = pokemon_state.lowest_next_advance()
        + (attempt.interacted ? 0 : (m_encounter->interact_least_rolls + m_encounter->interact_most_rolls) / 2);
    double seconds = attempt.rolls_wanted > oldest
        ? (double)(attempt.rolls_wanted - oldest) / pokemon_state.model.advances_per_second()
        : 0;
    return pokemon_state.tick_time(pokemon_state.guesses[0].next_tick) + to_duration(seconds - m_encounter->battle_gap_seconds);
}


PokemonBlinkExtraRolls StaticEncounterAimer::interaction_rolls(uint64_t after_tick) const{
    return PokemonBlinkExtraRolls{
        after_tick, m_encounter->interact_least_rolls, m_encounter->interact_most_rolls,
        m_encounter->interact_none_chance,
        //  Cresselia's blink timer keeps running through the timed press.
        m_encounter->interaction != StaticInteraction::TimedTalk
    };
}

PokemonBlinkModel StaticEncounterAimer::model_with_interaction(const Attempt& attempt, WallClock press_time) const{
    const PokemonBlinkRecovery& pokemon_state = m_advancer.pokemon_state();
    PokemonBlinkModel model = pokemon_state.model;
    //  Stepping up adds no rolls, since the step starts as the menu closes.
    if (attempt.interacted || m_encounter->interaction == StaticInteraction::StepUp){
        return model;
    }
    //  For TimedTalk, the interaction is the press itself.
    double ahead_seconds = m_encounter->interaction == StaticInteraction::TimedTalk
        ? 0
        : m_encounter->interact_ahead_seconds;
    WallClock interact_time = std::max(current_time() + 200ms, press_time - to_duration(ahead_seconds));
    model.extra_rolls.push_back(interaction_rolls(
        std::max(pokemon_state.ticks, pokemon_state.tick_after(interact_time))
    ));
    return model;
}


double StaticEncounterAimer::plan_from_seconds(const Attempt& attempt) const{
    double now_seconds = seconds_between(m_advancer.pokemon_state().tick_zero, current_time());
    //  Leave time to close the menu and interact with the Pokemon before the press, or just to press after.
    //  Talking takes about 4 s. The others are always done their full time ahead.
    double interact_seconds = m_encounter->interaction == StaticInteraction::Talk
        ? 4
        : m_encounter->interact_ahead_seconds;
    double from_seconds = now_seconds
        + (attempt.interacted ? 0.5 : interact_seconds) + m_encounter->battle_gap_seconds;
    //  The press already planned may move a little sooner, since it was planned with that time left.
    if (attempt.have_press){
        from_seconds = std::min(from_seconds, attempt.moment.seconds - 0.5);
    }
    //  But never so soon that the press can't be sent in time.
    return std::max(from_seconds, now_seconds + 0.3 + m_encounter->battle_gap_seconds);
}

StaticEncounterAimer::PressPlan StaticEncounterAimer::plan_press(
    SingleSwitchProgramEnvironment& env, Attempt& attempt
){
    const PokemonBlinkRecovery& pokemon_state = m_advancer.pokemon_state();

    //  Look a little past when the Pokemon is expected to be made, in case the estimate is early.
    double from_seconds = plan_from_seconds(attempt);
    double expected_seconds = seconds_between(pokemon_state.tick_zero, estimate_press_time(attempt))
        + m_encounter->battle_gap_seconds;
    double to_seconds = std::max(from_seconds, expected_seconds) + 20;

    //  Before interacting, its rolls are counted at the interaction planned for this press.
    //  The interaction moves with the press, so plan again until it stays on the same tick.
    WallClock press_guess = attempt.have_press ? attempt.press_time : estimate_press_time(attempt);
    PokemonBlinkMoment moment;
    for (size_t tries = 0; tries < 3; tries++){
        if (!pick_pokemon_blink_moment(
            pokemon_state.base_state, model_with_interaction(attempt, press_guess),
            pokemon_state.guesses, attempt.rolls_wanted,
            from_seconds, to_seconds, moment, m_encounter->battle_gap_spread_seconds
        )){
            return PressPlan::TooManyGuesses;
        }
        if (attempt.interacted || !moment.found || moment.passed){
            break;
        }
        WallClock press = pokemon_state.tick_zero + to_duration(moment.seconds - m_encounter->battle_gap_seconds);
        if (std::abs(seconds_between(press_guess, press)) < pokemon_state.model.tick_seconds / 2){
            break;
        }
        press_guess = press;
    }
    if (moment.passed){
        return PressPlan::Passed;
    }
    if (attempt.interacted && (!moment.found || moment.odds < 0.5)){
        //  The wanted rolls may only last a moment, between the Pokemon's blink and a tick.
        //  Another target can't be picked any more, so the press is still made if its odds are worth it.
        PokemonBlinkMoment unsure;
        if (pick_pokemon_blink_moment(
                pokemon_state.base_state, pokemon_state.model, pokemon_state.guesses, attempt.rolls_wanted,
                from_seconds, to_seconds, unsure, m_encounter->battle_gap_spread_seconds, true
            )
            && unsure.found && unsure.odds >= 0.2
            && (!moment.found || unsure.odds > moment.odds + 0.005)
        ){
            if (!attempt.have_press){
                env.log_warning("The target comes too close to a blink to be sure of. Pressing anyway.");
            }
            moment = unsure;
        }
    }
    if (!moment.found){
        return PressPlan::NotYet;
    }

    bool changed = !attempt.have_press
        || std::abs(moment.seconds - attempt.moment.seconds) > 0.05
        || std::abs(moment.odds - attempt.moment.odds) > 0.005
        || moment.guesses != attempt.moment.guesses;
    attempt.have_press = true;
    attempt.moment = moment;
    attempt.press_time = pokemon_state.tick_zero + to_duration(moment.seconds - m_encounter->battle_gap_seconds);
    if (changed){
        env.log_info("Pressing in " + tostr_default(seconds_between(current_time(), attempt.press_time))
            + "s, with " + tostr_fixed(100 * moment.odds, 0) + "% odds.",
            moment.agreeing == moment.guesses ? COLOR_BLUE : COLOR_ORANGE);
    }
    return PressPlan::Ready;
}


bool StaticEncounterAimer::waiting_to_settle(const Attempt& attempt) const{
    if (!m_encounter->watch_pokemon_eye || !attempt.interacted){
        return false;
    }
    const PokemonBlinkRecovery& pokemon_state = m_advancer.pokemon_state();

    //  After running up, the guesses don't count the rolls on the way until the Pokemon's first blink is seen.
    if (m_encounter->interaction == StaticInteraction::RunUp
        && pokemon_state.guesses[0].next_tick <= pokemon_state.interaction_counted.after_tick
    ){
        //  Stop waiting when the press could be about 10 s away, if the most rolls were added.
        double furthest = pokemon_state.advance_estimate(current_time()) + m_encounter->interact_most_rolls;
        return (double)attempt.rolls_wanted > furthest + 12;
    }

    //  A blink next to a tick can leave the guesses one advance apart for good.
    uint64_t highest = pokemon_state.highest_next_advance();
    if (highest - pokemon_state.lowest_next_advance() <= 1){
        return false;
    }
    //  Stop waiting when the press could be about 10 s away.
    return attempt.rolls_wanted > highest + 12;
}


bool StaticEncounterAimer::aim_inside(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    attempt.search = static_target_search(attempt.pokemon, attempt.filters, context, m_synchronize_nature);
    if (!choose_target(env, context, attempt)){
        return false;
    }

    //  Give up on the target and pick a later one, instead of abandoning the attempt.
    //  After a few in a row, something else is wrong.
    size_t target_tries = 1;
    auto pick_another = [&](const std::string& why) -> bool{
        //  With the Pokemon's dialogue box up, the Pokedex can't be used to reach another target.
        if (attempt.interacted){
            attempt.failure = why + ", after interacting with the " + STRING_POKEMON;
            return false;
        }
        if (target_tries >= 5){
            attempt.failure = why + ", for " + std::to_string(target_tries) + " targets in a row";
            return false;
        }
        target_tries++;
        env.log_info("Target advance " + std::to_string(attempt.target) + ": " + why + ". Picking another.", COLOR_ORANGE);
        m_advancer.skip_target_with_pokemon();
        return choose_target(env, context, attempt);
    };

    //  The press is planned once it is this far away, leaving time to interact before it.
    //  Further ahead, the guesses split at each of the Pokemon's blinks near a tick, and grow too many to follow.
    const WallDuration PLAN_AHEAD = 55s;

    while (true){
        WallClock now = current_time();
        //  Plan again every 15 s, as the guesses narrow.
        //  After interacting, plan more often, since each blink can move the press sooner.
        WallClock until = now + (attempt.interacted ? 2s : 15s);
        WallClock expected = estimate_press_time(attempt);

        if (m_encounter->watch_pokemon_eye && !attempt.interacted){
            //  Its own blinks place the press after interacting, so nothing is planned before.
            WallClock interact_time = expected - to_duration(m_encounter->interact_ahead_seconds);
            if (interact_time <= now + 200ms){
                if (!interact_with_pokemon(env, context, attempt)){
                    return false;
                }
                continue;
            }
            until = std::min(until, interact_time);
        }else if (waiting_to_settle(attempt)){
            //  Until the guesses about the interaction's rolls agree, any press would be a guess.
            until = now + 2s;
        }else if (attempt.have_press || expected - now <= PLAN_AHEAD){
            switch (plan_press(env, attempt)){
            case PressPlan::Ready:{
                if (attempt.interacted){
                    //  Leave the blinks just before the press.
                    WallClock leave = attempt.press_time - 500ms;
                    if (leave <= now + 200ms){
                        return true;
                    }
                    until = std::min(until, leave);
                    break;
                }
                WallClock interact_time = attempt.press_time - to_duration(m_encounter->interact_ahead_seconds);
                if (interact_time > now + 200ms){
                    until = std::min(until, interact_time);
                    break;
                }
                if (m_encounter->interaction == StaticInteraction::StepUp){
                    //  Nothing more can be learned after stepping up, so the press stays as planned.
                    return step_up_to_pokemon(env, context, attempt);
                }
                if (m_encounter->interaction == StaticInteraction::TimedTalk){
                    //  The timed press is the interaction, so the press stays as planned.
                    return true;
                }
                if (!interact_with_pokemon(env, context, attempt)){
                    return false;
                }
                continue;
            }
            case PressPlan::NotYet:
                if (expected < now - 30s){
                    if (!pick_another("its press could not be planned in time")){
                        return false;
                    }
                    continue;
                }
                attempt.have_press = false;
                break;
            case PressPlan::Passed:
                if (!pick_another("its moment passed before the press could be made")){
                    return false;
                }
                continue;
            case PressPlan::TooManyGuesses:
                //  Far ahead, the guesses can split too much. Wait for them to narrow.
                if (expected - now > PLAN_AHEAD){
                    attempt.have_press = false;
                    break;
                }
                attempt.failure = "there are too many ways the " + STRING_POKEMON + "'s blinks could go to plan a press";
                return false;
            }
        }else{
            until = std::min(until, expected - PLAN_AHEAD);
        }

        if (!m_advancer.follow_state_with_pokemon(env, context, until)){
            //  Now and then, the state moves from something out of our control.
            //  Before interacting, the state can be found again from new blinks.
            if (attempt.interacted){
                attempt.failure = m_advancer.failure();
                return false;
            }
            env.log_warning("The state was lost. Finding it again from new blinks.");
            if (!m_advancer.find_state_again_with_pokemon(env, context)){
                attempt.failure = m_advancer.failure();
                return false;
            }
            //  Keeps the target if it can still be reached.
            if (!choose_target(env, context, attempt)){
                return false;
            }
        }
    }
}


bool StaticEncounterAimer::interact_with_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    //  Interact after the next tick, so its blink is seen first.
    uint64_t tick = m_advancer.pokemon_state().tick_after(current_time() + 200ms);
    bool interacted;
    if (m_encounter->interaction == StaticInteraction::RunUp){
        interacted = m_advancer.approach_pokemon(
            env, context, tick, interaction_rolls(tick),
            [&](std::string& failure){ return run_up_to_static_pokemon(env, context, failure); },
            m_encounter->interacting_search_box, m_encounter->pokemon_eye
        );
    }else{
        //  The walk in ends with a step toward the Pokemon, so that direction faces it.
        interacted = m_advancer.static_interact(
            env, context, interaction_rolls(tick), m_encounter->walk_to_pokemon.back().direction,
            m_encounter->interacting_eye_box, m_encounter->interacting_search_box,
            m_encounter->watch_pokemon_eye, m_encounter->pokemon_eye
        );
    }
    if (!interacted){
        attempt.failure = m_advancer.failure();
        return false;
    }
    attempt.interacted = true;
    //  Plan the press again, with the interaction at the tick it was actually made.
    attempt.have_press = false;
    return true;
}


bool StaticEncounterAimer::step_up_to_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    //  The player's eye can't be seen from here on.
    m_advancer.save_record_with_pokemon(env, "aimed");
    m_advancer.stop_watching();
    attempt.interacted = true;
    return step_up_to_static_pokemon(env, context, attempt.press_time - 1s, attempt.failure);
}


bool StaticEncounterAimer::press_a_on_time(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    //  After stepping up, the blinks were saved and left already.
    if (m_encounter->interaction != StaticInteraction::StepUp){
        m_advancer.save_record_with_pokemon(env, "aimed");
        m_advancer.stop_watching();
    }

    if (m_encounter->interaction == StaticInteraction::TimedTalk){
        //  close_menu_and_talk() makes its A press 1000ms after it starts.
        if (!wait_until_moment(context, env.logger(), attempt.press_time - 1000ms)){
            attempt.failure = "the moment to close the menu passed before the press";
            return false;
        }
        close_menu_and_talk(context, DPAD_UP);
        context.wait_for_all_requests();
        env.log_info("Closed the menu and made the timed A press.", COLOR_BLUE);
        return true;
    }

    //  The Pokemon's dialogue box has been up since interacting with it.
    ShortDialogDetector dialog;
    VideoSnapshot frame = env.console.video().snapshot();
    if (!frame || !dialog.detect(frame)){
        env.log_warning("The " + STRING_POKEMON + "'s dialogue box was not seen. Pressing on time anyway.");
    }

    if (press_at(context, env.logger(), attempt.press_time) < 0){
        attempt.failure = "the moment to press A passed before the press";
        return false;
    }
    env.log_info("Made the timed A press.", COLOR_BLUE);
    return true;
}


}
}
}
