/*  Fix IV Checker OCR
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Pokemon_FixIVCheckerOCR_H
#define PokemonAutomation_Pokemon_FixIVCheckerOCR_H

#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "CommonTools/Options/FixOCRModeOption.h"
#include "ComputerPrograms/ComputerProgram.h"

namespace PokemonAutomation{
namespace Pokemon{


class FixIVCheckerOCR_Descriptor : public ComputerProgramDescriptor{
public:
    FixIVCheckerOCR_Descriptor();
};



class FixIVCheckerOCR : public ComputerProgramInstance{
public:
    using Descriptor = FixIVCheckerOCR_Descriptor;
    FixIVCheckerOCR();

    virtual void program(ProgramEnvironment& env, CancellableScope& scope) override;

private:
    StringOption DIRECTORY;
    FixOCRModeOption MODE;
    SimpleIntegerOption<uint32_t> THREADS;  //  Can't use "size_t" due to integer type ambiguity.

};



}
}
#endif
