/*  Stats Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonFRLG_StatsReader_H
#define PokemonAutomation_PokemonFRLG_StatsReader_H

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


enum class SummaryGender{
    Male,
    Female,
    Genderless
};

struct PokemonFRLG_Stats{
    std::string nature;
    std::optional<unsigned> level;
    std::optional<SummaryGender> gender;
    std::string name;
    std::optional<unsigned> hp;
    std::optional<unsigned> attack;
    std::optional<unsigned> defense;
    std::optional<unsigned> sp_attack;
    std::optional<unsigned> sp_defense;
    std::optional<unsigned> speed;
    std::string ability;    //  Ability name, or empty if unreadable.
};

class StatsReader {
public:
    StatsReader(Color color = COLOR_RED);

    void make_overlays(VideoOverlaySet &items) const;

    // Reads from page 1 (Nature, Level, Name)
    void read_page1(
        Logger& logger, Language language,
        const ImageViewRGB32& frame, PokemonFRLG_Stats& stats,
        const std::set<std::string>& subset = {}
    );

    // Reads from page 2 (Stats and Ability)
    void read_page2(
        Logger& logger, Language language,
        const ImageViewRGB32& frame, PokemonFRLG_Stats& stats
    );

private:
    Color m_color;
    ImageFloatBox m_box_nature;
    ImageFloatBox m_box_level;
    ImageFloatBox m_box_name;
    ImageFloatBox m_box_gender;
    ImageFloatBox m_box_hp;
    ImageFloatBox m_box_attack;
    ImageFloatBox m_box_defense;
    ImageFloatBox m_box_sp_attack;
    ImageFloatBox m_box_sp_defense;
    ImageFloatBox m_box_speed;
    ImageFloatBox m_box_ability;
    ImageFloatBox m_box_nature_jpn;
    ImageFloatBox m_box_level_jpn;
    ImageFloatBox m_box_name_jpn;
    ImageFloatBox m_box_gender_jpn;
    ImageFloatBox m_box_hp_jpn;
    ImageFloatBox m_box_attack_jpn;
    ImageFloatBox m_box_defense_jpn;
    ImageFloatBox m_box_sp_attack_jpn;
    ImageFloatBox m_box_sp_defense_jpn;
    ImageFloatBox m_box_speed_jpn;
    ImageFloatBox m_box_ability_jpn;
    //  Spanish labels the level "Nv." where the other Latin-script languages
    //  use "Lv". The trailing period pushes the digits ~6px right (at 1080p),
    //  so Spanish needs its own left edge. Right edge matches m_box_level.
    ImageFloatBox m_box_level_spa;

    // return false if the read failed

    bool read_name(
        Logger& logger, Language language,
        const ImageViewRGB32& game_screen,
        PokemonFRLG_Stats& stats,
        const std::set<std::string>& subset,
        bool save_debug_images
    );

    void read_gender( //  there are no checks that indicate failure
        Logger& logger, Language language,
        const ImageViewRGB32& game_screen,
        PokemonFRLG_Stats& stats,
        const std::set<std::string>& subset
    );

    bool read_level(
        Logger& logger, Language language,
        const ImageViewRGB32& game_screen,
        PokemonFRLG_Stats& stats,
        const std::set<std::string>& subset,
        bool save_debug_images
    );

    bool read_nature(
        Logger& logger, Language language,
        const ImageViewRGB32& game_screen,
        PokemonFRLG_Stats& stats,
        const std::set<std::string>& subset,
        bool save_debug_images
    );

    bool read_ability(
        Logger& logger, Language language,
        const ImageViewRGB32& game_screen,
        PokemonFRLG_Stats& stats
    ) const;

};


void add_tests_StatsReader(UnitTestDatabase& database);

} //  namespace PokemonFRLG
} //  namespace NintendoSwitch
} //  namespace PokemonAutomation
#endif

