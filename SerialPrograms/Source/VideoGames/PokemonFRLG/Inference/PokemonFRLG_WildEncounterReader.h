/*  Wild Encounter Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonFRLG_WildEncounterReader_H
#define PokemonAutomation_PokemonFRLG_WildEncounterReader_H

#include <optional>
#include <string>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/Language.h"


namespace PokemonAutomation{

class Logger;
class ImageViewRGB32;
class VideoOverlaySet;

namespace NintendoSwitch{
namespace PokemonFRLG{

struct PokemonFRLG_WildEncounter{
    std::string name;
    std::optional<unsigned> level;
    //  gender
};

class WildEncounterReader {
public:
    static constexpr double MAX_LOG10P = -1.40;

    WildEncounterReader(Color color = COLOR_RED);

    void make_overlays(VideoOverlaySet& items) const;

    //  Reads species from the top left of the battle screen
    //  by matching to the provided subset of species 
    PokemonFRLG_WildEncounter read_encounter(
        Logger& logger, Language language,
        const ImageViewRGB32& frame, 
        const std::set<std::string>& subset,
        double max_log10p = MAX_LOG10P
    );

private:
    Color m_color;
    ImageFloatBox m_box_name;
    ImageFloatBox m_box_name_jpn;
    // ImageFloatBox m_box_level;
};


void add_tests_WildEncounterReader(UnitTestDatabase& database);

} //  namespace PokemonFRLG
} //  namespace NintendoSwitch
} //  namespace PokemonAutomation
#endif

