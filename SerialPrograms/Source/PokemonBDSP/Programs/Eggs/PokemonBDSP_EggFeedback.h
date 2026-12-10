/*  Egg Feedback
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_EggFeedback_H
#define PokemonAutomation_PokemonBDSP_EggFeedback_H

#include <chrono>
#include "CommonFramework/Tools/VideoStream.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Spin until the egg hatches, for at most "timeout".
void hatch_egg(
    VideoStream& stream, ProControllerContext& context,
    std::chrono::minutes timeout = std::chrono::minutes(8)
);
void hatch_party(VideoStream& stream, ProControllerContext& context, size_t eggs = 5);

void withdraw_1st_column_from_overworld(VideoStream& stream, ProControllerContext& context);


void release(VideoStream& stream, ProControllerContext& context);



}
}
}
#endif
