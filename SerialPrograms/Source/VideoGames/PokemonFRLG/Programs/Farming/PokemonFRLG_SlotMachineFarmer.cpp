/*  Slot Machine Farmer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The control loop lives in PokemonFRLG_SlotMachineSession.cpp; this file adapts it to the console.
 */

#include <cmath>
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/StartupChecks/VideoResolutionCheck.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_Strings.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Settings.h"
#include "VideoGames/PokemonFRLG/Inference/PokemonFRLG_SlotReelReader.h"
#include "PokemonFRLG_SlotMachineSession.h"
#include "PokemonFRLG_SlotMachineFarmer.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{


SlotMachineFarmer_Descriptor::SlotMachineFarmer_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonFRLG:SlotMachineFarmer",
        Pokemon::STRING_POKEMON + " FRLG", "Slot Machine Farmer",
        "Programs/PokemonFRLG/SlotMachineFarmer.html",
        "Win Game Corner coins by timing the slot reels (LeafGreen).",
        PanelQualityStanding::THIRD_PARTY_UNVETTED,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct SlotMachineFarmer_Descriptor::Stats : public StatsTracker{
    Stats()
        : spins(m_stats["Spins"])
        , jackpots(m_stats["Jackpots"])
        , wins(m_stats["Wins"])
        , coins_won(m_stats["Coins Won"])
        , coins_bet(m_stats["Coins Bet"])
        , off_target(m_stats["Off-target Stops"])
        , missed(m_stats["Missed Presses"])
        , errors(m_stats["Errors"])
    {
        m_display_order.emplace_back("Spins");
        m_display_order.emplace_back("Jackpots");
        m_display_order.emplace_back("Wins");
        m_display_order.emplace_back("Coins Won");
        m_display_order.emplace_back("Coins Bet");
        m_display_order.emplace_back("Off-target Stops", HIDDEN_IF_ZERO);
        m_display_order.emplace_back("Missed Presses", HIDDEN_IF_ZERO);
        m_display_order.emplace_back("Errors", HIDDEN_IF_ZERO);
    }
    std::atomic<uint64_t>& spins;
    std::atomic<uint64_t>& jackpots;
    std::atomic<uint64_t>& wins;
    std::atomic<uint64_t>& coins_won;
    std::atomic<uint64_t>& coins_bet;
    std::atomic<uint64_t>& off_target;
    std::atomic<uint64_t>& missed;
    std::atomic<uint64_t>& errors;
};
std::unique_ptr<StatsTracker> SlotMachineFarmer_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


SlotMachineFarmer::SlotMachineFarmer()
    : DESCRIPTION(
        "<b>Setup:</b> LeafGreen, sit at any Game Corner slot machine so the reels are on screen (betting phase). "
        "Have at least 3 coins. Default borders/game box. The program bets with Down (R does not bet in the "
        "default HELP button mode).<br>"
        "The first ~20 spins calibrate timing (Press Offset).<br><br>"
        "<b>Misses are normal. Not every spin is a jackpot.</b> When a spin starts, the game secretly decides "
        "whether it can win, and about half of all spins can't be won with any timing. Expect about 40% of spins "
        "to be 7-7-7 jackpots, with losing streaks in between. It comes out well ahead on average (about +125 "
        "coins per spin): from almost no coins to the 9,999 cap takes about 10 minutes."
    )
    , STOP_AFTER_CURRENT("Spin")
    , NUM_SPINS(
        "<b>Number of Spins:</b><br>Zero runs until stopped (or the coin target below is reached).",
        LockMode::UNLOCK_WHILE_RUNNING,
        0, 0
    )
    , START_COINS(
        "<b>Starting Coins:</b><br>Your coins when starting. Used only for the coin target below (0 = unknown).",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 9999
    )
    , STOP_AT_COINS(
        "<b>Stop at Coins:</b><br>Stop once the estimated coin total reaches this (the Coin Case holds 9,999). "
        "Needs Starting Coins.",
        LockMode::UNLOCK_WHILE_RUNNING,
        9990, 3, 9999
    )
    , PRESS_OFFSET(
        "<b>Press Offset (ms):</b><br>Latency correction added to every press. Auto-calibration updates this; "
        "once it is stable you can turn calibration off.",
        LockMode::LOCK_WHILE_RUNNING,
        -100, -1000, 1000
    )
    , AUTO_CALIBRATE(
        "<b>Auto-calibrate Press Offset:</b><br>Measure the press offset during the first spins, then keep "
        "checking it.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , FAST_PAYOUT(
        "<b>Fast Payout:</b><br>Press START after the win fanfare to pay out all coins at once (much faster).",
        LockMode::UNLOCK_WHILE_RUNNING,
        true
    )
    , SAVE_DEBUG_FRAMES(
        "<b>Save Debug Frames:</b><br>Save a screenshot of every reel stop to DebugDumps/ (for troubleshooting).",
        LockMode::UNLOCK_WHILE_RUNNING,
        false
    )
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_STATUS_UPDATE("Status Update", true, false, std::chrono::seconds(3600))
    , NOTIFICATIONS({
        &NOTIFICATION_STATUS_UPDATE,
        &NOTIFICATION_PROGRAM_FINISH,
        &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_OPTION(DESCRIPTION);
    PA_ADD_OPTION(STOP_AFTER_CURRENT);
    PA_ADD_OPTION(NUM_SPINS);
    PA_ADD_OPTION(START_COINS);
    PA_ADD_OPTION(STOP_AT_COINS);
    PA_ADD_OPTION(PRESS_OFFSET);
    PA_ADD_OPTION(AUTO_CALIBRATE);
    PA_ADD_OPTION(FAST_PAYOUT);
    PA_ADD_OPTION(SAVE_DEBUG_FRAMES);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);
}


namespace{

class ConsoleSlotIO : public SlotIO{
public:
    ConsoleSlotIO(
        SingleSwitchProgramEnvironment& env, ProControllerContext& context,
        SlotMachineFarmer_Descriptor::Stats& stats,
        DeferredStopButtonOption& stop_button,
        SimpleIntegerOption<uint32_t>& num_spins,
        SimpleIntegerOption<uint32_t>& stop_at_coins,
        SimpleIntegerOption<int32_t>& press_offset,
        BooleanCheckBoxOption& fast_payout,
        BooleanCheckBoxOption& save_debug,
        EventNotificationOption& status_update
    )
        : m_env(env)
        , m_context(context)
        , m_stats(stats)
        , m_stop_button(stop_button)
        , m_num_spins(num_spins)
        , m_stop_at_coins(stop_at_coins)
        , m_press_offset(press_offset)
        , m_fast_payout(fast_payout)
        , m_save_debug(save_debug)
        , m_status_update(status_update)
        , m_base(current_time())
    {}

    virtual double now() override{
        return seconds(current_time());
    }

    virtual double next_frame() override{
        WallClock deadline = current_time() + std::chrono::seconds(5);
        while (true){
            VideoSnapshot snap = m_env.console.video().snapshot();
            if (snap.frame && snap.frame->width() > 0 && snap.timestamp > m_last_timestamp){
                m_last_timestamp = snap.timestamp;
                m_frame = snap.frame;
                m_game = extract_box_reference(*m_frame, GameSettings::instance().GAME_BOX);
                return seconds(snap.timestamp);
            }
            if (current_time() > deadline){
                throw SlotError("No video frames.");
            }
            m_context.wait_for(std::chrono::milliseconds(2));
        }
    }
    virtual const ImageViewRGB32& game() const override{
        return m_game;
    }
    virtual void save_frame(const std::string& name) override{
        if (m_frame){
            m_frame->save("DebugDumps/slots-" + name + ".png");
        }
    }

    virtual void press(SlotButton button, int hold_ms) override{
        send(button, hold_ms);
        m_context.wait_for_all_requests();
    }
    virtual void press_at(SlotButton button, double t, int hold_ms) override{
        //  Sleep until just before the press, then let the controller's own timing cover the rest.
        m_context.wait_for_all_requests();
        WallClock target = wall(t);
        if (target - current_time() > std::chrono::milliseconds(120)){
            m_context.wait_until(target - std::chrono::milliseconds(80));
        }
        auto remaining = std::chrono::duration_cast<Milliseconds>(target - current_time());
        if (remaining.count() > 0){
            pbf_wait(m_context, remaining);
        }
        send(button, hold_ms);
        m_context.wait_for_all_requests();
    }
    virtual void wait(double s) override{
        m_context.wait_for_all_requests();
        m_context.wait_for(std::chrono::milliseconds((int64_t)(s * 1000)));
    }

    virtual void log(const std::string& message, SlotLogLevel level) override{
        Color color = COLOR_BLACK;
        switch (level){
        case SlotLogLevel::INFO:        color = COLOR_BLACK; break;
        case SlotLogLevel::RESULT:      color = COLOR_BLACK; break;
        case SlotLogLevel::WIN:         color = COLOR_BLUE; break;
        case SlotLogLevel::WARNING:     color = COLOR_ORANGE; break;
        case SlotLogLevel::CALIBRATION: color = COLOR_PURPLE; break;
        case SlotLogLevel::ERROR:       color = COLOR_RED; break;
        }
        m_env.log(message, color);
    }
    virtual void stats_changed(const SlotStats& s) override{
        m_stats.spins = s.spins;
        m_stats.jackpots = s.jackpots;
        m_stats.wins = s.wins;
        m_stats.coins_won = s.coins_won;
        m_stats.coins_bet = s.coins_bet;
        m_stats.off_target = s.off_target;
        m_stats.missed = s.missed;
        m_stats.errors = s.errors;
        m_env.update_stats();
    }
    virtual void offset_changed(int offset_ms) override{
        m_press_offset.set(offset_ms);
    }
    virtual bool begin_spin(SlotConfig& config) override{
        if (m_stop_button.should_stop()){
            return false;
        }
        config.num_spins = m_num_spins;
        config.stop_at_coins = m_stop_at_coins;
        config.fast_payout = m_fast_payout;
        config.save_debug_frames = m_save_debug;
        send_program_status_notification(m_env, m_status_update);
        return true;
    }

private:
    double seconds(WallClock t) const{
        return std::chrono::duration<double>(t - m_base).count();
    }
    WallClock wall(double s) const{
        return m_base + std::chrono::microseconds((int64_t)(s * 1e6));
    }
    void send(SlotButton button, int hold_ms){
        Milliseconds hold(hold_ms);
        switch (button){
        case SlotButton::A:
            pbf_press_button(m_context, BUTTON_A, hold, 0ms);
            break;
        case SlotButton::A_PLUS:
            pbf_press_button(m_context, BUTTON_A | BUTTON_PLUS, hold, 0ms);
            break;
        case SlotButton::DOWN:
            pbf_press_dpad(m_context, DPAD_DOWN, hold, 0ms);
            break;
        }
    }

    SingleSwitchProgramEnvironment& m_env;
    ProControllerContext& m_context;
    SlotMachineFarmer_Descriptor::Stats& m_stats;
    DeferredStopButtonOption& m_stop_button;
    SimpleIntegerOption<uint32_t>& m_num_spins;
    SimpleIntegerOption<uint32_t>& m_stop_at_coins;
    SimpleIntegerOption<int32_t>& m_press_offset;
    BooleanCheckBoxOption& m_fast_payout;
    BooleanCheckBoxOption& m_save_debug;
    EventNotificationOption& m_status_update;
    WallClock m_base;
    WallClock m_last_timestamp = WallClock::min();
    std::shared_ptr<const ImageRGB32> m_frame;
    ImageViewRGB32 m_game;
};

}   //  anonymous namespace


void SlotMachineFarmer::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    SlotMachineFarmer_Descriptor::Stats& stats = env.current_stats<SlotMachineFarmer_Descriptor::Stats>();
    DeferredStopButtonOption::ResetOnExit reset_on_exit(STOP_AFTER_CURRENT);
    assert_16_9_720p_min(env.logger(), env.console);

    ConsoleSlotIO io(
        env, context, stats, STOP_AFTER_CURRENT, NUM_SPINS, STOP_AT_COINS, PRESS_OFFSET,
        FAST_PAYOUT, SAVE_DEBUG_FRAMES, NOTIFICATION_STATUS_UPDATE
    );
    SlotReelReader reader;
    SlotConfig config;
    config.start_coins = START_COINS;

    try{
        run_slot_session(io, reader, config, PRESS_OFFSET.current_value(), AUTO_CALIBRATE);
    }catch (SlotError& e){
        env.log(std::string("Slot Machine Farmer: ") + e.what(), COLOR_RED);
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::NO_ERROR_REPORT,
            std::string("Slot Machine Farmer: ") + e.what(),
            env.console
        );
    }

    if (GO_HOME_WHEN_DONE){
        pbf_press_button(context, BUTTON_HOME, 200ms, 1000ms);
    }
    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);
}


}
}
}
