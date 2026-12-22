/*  BDSP State Recovery
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StateRecovery_H
#define PokemonAutomation_PokemonBDSP_StateRecovery_H

#include <stdint.h>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonFramework/Options/BoxOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BoxDrawing.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetAdvancer.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


class StateRecovery_Descriptor : public SingleSwitchProgramDescriptor{
public:
    StateRecovery_Descriptor();
};


class StateRecovery : public SingleSwitchProgramInstance{
public:
    using Descriptor = StateRecovery_Descriptor;
    StateRecovery();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    BoxOption EYE_BOX;
    BooleanCheckBoxOption DRAW_EYE_BOX;
    BoxConfirmButton USE_EYE_BOX;
    SimpleIntegerOption<uint8_t> HUMANOIDS;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;

    GoHomeWhenDoneOption GO_HOME_WHEN_DONE;

    //  After the options, since it keeps references to the displays.
    TargetAdvancer m_advancer;
};


}
}
}
#endif
