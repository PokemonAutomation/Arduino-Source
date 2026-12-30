/*  Fix Pokemon Name OCR
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Pokemon_FixPokemonNameOCR_H
#define PokemonAutomation_Pokemon_FixPokemonNameOCR_H

#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "CommonTools/Options/FixOCRModeOption.h"
#include "ComputerPrograms/ComputerProgram.h"

namespace PokemonAutomation{
namespace Pokemon{


class FixPokemonNameOCR_Descriptor : public ComputerProgramDescriptor{
public:
    FixPokemonNameOCR_Descriptor();
};



class FixPokemonNameOCR : public ComputerProgramInstance{
public:
    using Descriptor = FixPokemonNameOCR_Descriptor;
    FixPokemonNameOCR();

    virtual void program(ProgramEnvironment& env, CancellableScope& scope) override;

private:
    StringOption DIRECTORY;
    FixOCRModeOption MODE;
    SimpleIntegerOption<uint32_t> THREADS;  //  Can't use "size_t" due to integer type ambiguity.

};



}
}
#endif
