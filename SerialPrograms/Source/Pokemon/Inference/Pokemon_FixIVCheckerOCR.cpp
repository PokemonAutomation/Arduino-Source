/*  Fix IV Checker OCR
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <thread>
#include "CommonFramework/Tools/ProgramEnvironment.h"
#include "CommonTools/OCR/OCR_FixSession.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon_IvJudgeReader.h"
#include "Pokemon_FixIVCheckerOCR.h"

namespace PokemonAutomation{
namespace Pokemon{


FixIVCheckerOCR_Descriptor::FixIVCheckerOCR_Descriptor()
    : ComputerProgramDescriptor(
        "PokemonSwSh:FixIVCheckerOCR",
        STRING_POKEMON, "Fix IV Checker OCR",
        "",
        "Run OCR on labeled screenshots of the IV Checker and save a dictionary "
        "with the misread text added as extra spellings.",
        PanelQualityStanding::DEVELOPER
    )
{}



FixIVCheckerOCR::FixIVCheckerOCR()
    : DIRECTORY(
        false,
        "<b>Labeled Screenshot Directory:</b> (Relative to \"TrainingData/\")",
        LockMode::LOCK_WHILE_RUNNING,
        "IVCheckerOCR/",
        "IVCheckerOCR/"
    )
    , THREADS(
        "<b>Worker Threads:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        std::thread::hardware_concurrency()
    )
{
    PA_ADD_OPTION(DIRECTORY);
    PA_ADD_OPTION(MODE);
    PA_ADD_OPTION(THREADS);
}



void FixIVCheckerOCR::program(ProgramEnvironment& env, CancellableScope& scope){
    OCR::OCRFixSession session(env.logger(), scope, DIRECTORY);
    session.generate_small_dictionary(
        "Pokemon/IVCheckerOCR.json",
        "IVCheckerOCR.json",
        MODE == FixOCRMode::INCREMENTAL, THREADS,
        OCR::BLACK_TEXT_FILTERS(),
        IvJudgeReader::MAX_LOG10P,
        IvJudgeReader::MAX_LOG10P_SPREAD
    );
}



}
}
