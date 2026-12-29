/*  Pokemon BDSP Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Inference/PokemonBDSP_BagDetector.h"
#include "Inference/BoxSystem/PokemonBDSP_BoxDetector.h"
#include "Inference/PokemonBDSP_DexListDetector.h"
#include "Inference/PokemonBDSP_DialogDetector.h"
#include "Inference/PokemonBDSP_FlyPromptDetector.h"
#include "Inference/PokemonBDSP_ItemWheelDetector.h"
#include "Inference/PokemonBDSP_MenuCursorDetector.h"
#include "Inference/PokemonBDSP_MenuDetector.h"
#include "Inference/PokemonBDSP_PoketchDetector.h"
#include "Inference/PokemonBDSP_SummaryReader.h"
#include "Inference/PokemonBDSP_TownBannerDetector.h"
#include "Rng/PokemonBDSP_BlinkRecovery_Tests.h"
#include "PokemonBDSP_Tests.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{



void add_tests(UnitTestDatabase& database){
    add_tests_BagDetector(database);
    add_tests_BoxDetector(database);
    add_tests_DexListDetector(database);
    add_tests_DialogDetector(database);
    add_tests_FlyPromptDetector(database);
    add_tests_ItemWheelDetector(database);
    add_tests_MenuCursorDetector(database);
    add_tests_MenuDetector(database);
    add_tests_PoketchDetector(database);
    add_tests_SummaryReader(database);
    add_tests_TownBannerDetector(database);
    add_tests_BlinkRecovery(database);
}



}
}
}
