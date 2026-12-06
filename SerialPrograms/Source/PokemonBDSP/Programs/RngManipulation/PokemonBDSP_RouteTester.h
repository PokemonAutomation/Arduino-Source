/*  BDSP Route Tester
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Run a route written in the short route form ("15L L3000 A W1000 HH") to
 *  check it before putting it into an RNG program.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RouteTester_H
#define PokemonAutomation_PokemonBDSP_RouteTester_H

#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


class RouteTester_Descriptor : public SingleSwitchProgramDescriptor{
public:
    RouteTester_Descriptor();
};


class RouteTester : public SingleSwitchProgramInstance{
public:
    using Descriptor = RouteTester_Descriptor;
    RouteTester();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    StringOption ROUTE;
    SimpleIntegerOption<uint16_t> GAP_MS;
    SimpleIntegerOption<uint16_t> REPEATS;
};


}
}
}
#endif
