/*  PABotBase2: OEM Controller (Nintendo Switch 2)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch2_PABotBase2_OemController_H
#define PokemonAutomation_NintendoSwitch2_PABotBase2_OemController_H

#include <atomic>
#include <cstdint>

#include "Controllers/ControllerStatusThread.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "NintendoSwitch_PABotBase2_Controller.h"

namespace PokemonAutomation{
namespace NintendoSwitch2{



class PABotBase2_OemController :
    public NintendoSwitch::PABotBase2_Controller,
    private ControllerStatusThreadCallback
{
public:
    using ContextType = NintendoSwitch::ProControllerContext;
    using ControllerPlayerNumber = NintendoSwitch::ControllerPlayerNumber;

    static void add_message_loggers(PABotBase2::MessageLogger& message_logger);


public:
    PABotBase2_OemController(
        Logger& logger,
        RecursiveThrottler& logging_throttler,
        PABotBase2::Connection& connection,
        ControllerType controller_type,
        std::function<void(double magnitude)> on_rumble
    );
    ~PABotBase2_OemController();
    void stop();

    static bool run_preconnect_configure(
        Logger& logger,
        PABotBase2::Connection& connection,
        ControllerType controller_type
    );

    ControllerPlayerNumber get_player_number(Cancellable& cancellable);


private:
    virtual void update_status(Cancellable& cancellable) override;
    virtual void stop_with_error(std::string message) override;


protected:
    //  Do not change after construction.
    const ControllerType m_controller_type;
    ControllerPerformanceClass m_performance_class;
    Milliseconds m_ticksize;
    Milliseconds m_cooldown;
    Milliseconds m_timing_variation;

    std::function<void(double magnitude)> m_on_rumble;

    //  Rumble message throttle: the console sends a rumble frame about
    //  every 5 ms while it is rumbling. Keep at most one per 100 ms.
    //  Milliseconds since the epoch; 0 lets the first message through.
    std::atomic<int64_t> m_last_rumble_time_ms{0};

    std::unique_ptr<ControllerStatusThread> m_status_thread;

//    std::string m_color_html;
    std::atomic<ControllerPlayerNumber> m_player_number;
};






}
}
#endif
