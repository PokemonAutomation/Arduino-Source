/*  Team Preview Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <set>
#include <string_view>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonTools/ImageMatch/ExactImageDictionaryMatcher.h"
#include "CommonTools/Resources/SpriteDatabase.h"
#include "Pokemon/Resources/Pokemon_PokemonForms.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattleFormatReader.h"
#include "PokemonChampions_TeamPreviewReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  Layout of the opponent's column on a 1920x1080 screen: the first slot panel starts at
//  y = 157 and each next one is 126 pixels lower. The sprite is drawn on a 108x108 square
//  at x = 1618, aligned with the top of the panel.
constexpr double SLOT_TOP = 157. / 1080;
constexpr double SLOT_PITCH = 126. / 1080;

//  Diff (alpha) of the matching sprite is around 0.1. The next best sprite is above 0.25.
constexpr double MAX_ALPHA = 0.20;
constexpr double ALPHA_SPREAD = 0.05;

//  Shiny sprites are in the sprite sheet under the form slug followed by this.
constexpr std::string_view SHINY_SUFFIX = "-shiny";

class MenuSpriteMatcher : public ImageMatch::ExactImageDictionaryMatcher{
public:
    MenuSpriteMatcher()
        : ExactImageDictionaryMatcher({1, 256})
    {
        const SpriteDatabase sprites("PokemonChampions/MenuSprites.png", "PokemonChampions/MenuSprites.json");
        for (const auto& item : sprites){
            add(item.first, item.second.sprite.copy());
        }
    }
};

const MenuSpriteMatcher& menu_sprite_matcher(){
    static const MenuSpriteMatcher matcher;
    return matcher;
}

}


ImageFloatBox opponent_sprite_box(size_t slot){
    return ImageFloatBox(1618. / 1920, SLOT_TOP + SLOT_PITCH * slot, 108. / 1920, 108. / 1080);
}



std::array<std::string, TEAM_PREVIEW_SLOTS> read_opponent_team(
    Logger& logger,
    const ImageViewRGB32& screen
){
    std::array<std::string, TEAM_PREVIEW_SLOTS> team;
    if (!screen){
        return team;
    }

    const MenuSpriteMatcher& matcher = menu_sprite_matcher();
    for (size_t slot = 0; slot < TEAM_PREVIEW_SLOTS; slot++){
        ImageMatch::ImageMatchResult result = matcher.match(screen, opponent_sprite_box(slot), 1, ALPHA_SPREAD);
        logger.log("Opponent slot " + std::to_string(slot + 1) + ":");
        result.log(logger, MAX_ALPHA);
        result.clear_beyond_alpha(MAX_ALPHA);

        //  The normal and shiny sprites of a form can both be close: they count as one.
        std::set<std::string> forms;
        for (const auto& item : result.results){
            std::string slug = item.second;
            if (slug.ends_with(SHINY_SUFFIX)){
                slug.resize(slug.size() - SHINY_SUFFIX.size());
            }
            forms.insert(std::move(slug));
        }
        if (forms.size() == 1){
            team[slot] = *forms.begin();
        }else if (forms.size() > 1){
            std::string candidates;
            for (const std::string& form : forms){
                if (!candidates.empty()){
                    candidates += ", ";
                }
                candidates += form;
            }
            logger.log(
                "Opponent slot " + std::to_string(slot + 1) + " is ambiguous, leaving it empty. Candidates: " + candidates,
                LogLevel::Warning
            );
        }
    }
    return team;
}


bool is_team_preview(Logger& logger, const ImageViewRGB32& screen){
    if (read_battle_format(logger, screen) == BattleFormat::UNKNOWN){
        return false;
    }
    const std::array<std::string, TEAM_PREVIEW_SLOTS> team = read_opponent_team(logger, screen);
    return std::count(team.begin(), team.end(), "") <= (std::ptrdiff_t)TEAM_PREVIEW_SLOTS / 2;
}

std::string champions_form_display_name(const std::string& slug){
    if (slug.empty()){
        return "(unknown)";
    }
    const Pokemon::PokemonForm* form = Pokemon::get_pokemon_form(slug);
    if (form != nullptr){
        return form->display_name();
    }
    const Pokemon::PokemonNames* names = Pokemon::get_pokemon_name_nothrow(slug);
    if (names != nullptr){
        return names->display_name();
    }
    return slug;
}



class Test_TeamPreviewReader : public ImageUnitTest{
public:
    Test_TeamPreviewReader(const std::string& image, std::array<std::string, TEAM_PREVIEW_SLOTS> expected)
        : ImageUnitTest("PokemonChampions::TeamPreviewReader - " + image, {image})
        , m_expected(std::move(expected))
    {}

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        std::array<std::string, TEAM_PREVIEW_SLOTS> team = read_opponent_team(logger, images[0]);
        for (size_t slot = 0; slot < TEAM_PREVIEW_SLOTS; slot++){
            if (team[slot] != m_expected[slot]){
                return "Slot " + std::to_string(slot + 1) + ": expected " + m_expected[slot] + ", received " + team[slot];
            }
        }
        return true;
    }

    std::array<std::string, TEAM_PREVIEW_SLOTS> m_expected;
};

void add_tests_TeamPreviewReader(UnitTestDatabase& database){
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedDoubles_1.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"heatran", "regidrago", "sneasler", "rillaboom", "farigiraf", "primarina"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_1.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"pelipper", "archaludon", "regice", "garchomp", "latios", "greninja"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_2.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"volcarona", "rillaboom", "golisopod", "basculegion-male", "garchomp", "registeel"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_3.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"azumarill", "whimsicott", "steelix", "blastoise", "gengar", "charizard"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_4.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"basculegion-male", "pelipper", "swampert", "archaludon", "golisopod", "gholdengo"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_5.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"armarouge", "primarina", "virizion", "garchomp", "swampert", "aggron"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_6.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"primarina", "garchomp", "rillaboom", "regieleki", "sneasler", "incineroar"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_7.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"scovillain", "glimmora", "meowscarada", "absol", "basculegion-male", "hydrapple"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_8.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"charizard", "venusaur", "blastoise", "snorlax", "gliscor", "gengar"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_9.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"latias", "grimmsnarl", "heracross", "blastoise", "goodra-hisui", "rotom-heat"}
    );
}



}
}
}
