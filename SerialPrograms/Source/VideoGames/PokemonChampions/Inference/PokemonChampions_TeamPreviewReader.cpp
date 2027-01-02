/*  Team Preview Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <vector>
#include "Common/Cpp/Strings/StringTools.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Pokemon/Resources/Pokemon_PokemonForms.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_SpriteMatcher.h"
#include "PokemonChampions_TeamPreviewReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  Layout of the opponent's column: the top of the first slot panel, and the distance from
//  each panel to the next one. The sprite is aligned with the top of the panel.
constexpr double SLOT_TOP = 0.14537;
constexpr double SLOT_PITCH = 0.11667;

//  Diff (alpha) of the matching sprite is around 0.1. The next best sprite is usually above 0.25.
constexpr double MAX_ALPHA = 0.20;
//  Some forms only differ by their colors: Squawkabilly's White Plumage can be 0.042 behind the Blue one.
constexpr double ALPHA_SPREAD = 0.03;

//  A screen with fewer readable sprites than this isn't the team preview. Don't require all the slots:
//  a team can have as few as 3 Pokemon in singles (4 in doubles), and a sprite can be unreadable.
constexpr size_t MIN_READ_SPRITES = 3;

}


ImageFloatBox opponent_sprite_box(size_t slot){
    return ImageFloatBox(0.8427, SLOT_TOP + SLOT_PITCH * slot, 0.05625, 0.1);
}



std::array<std::string, TEAM_PREVIEW_SLOTS> read_opponent_team(
    Logger& logger,
    const ImageViewRGB32& screen
){
    std::array<std::string, TEAM_PREVIEW_SLOTS> team;
    if (!screen){
        return team;
    }

    const SpriteMatcher& matcher = SpriteMatcher::team_preview();
    for (size_t slot = 0; slot < TEAM_PREVIEW_SLOTS; slot++){
        ImageMatch::ImageMatchResult result = matcher.match(screen, opponent_sprite_box(slot), 1, ALPHA_SPREAD);
        logger.log("Opponent slot " + std::to_string(slot + 1) + ":");
        result.log(logger, MAX_ALPHA);
        result.clear_beyond_alpha(MAX_ALPHA);

        const std::vector<std::string> forms = matched_forms(result);
        if (forms.size() == 1){
            team[slot] = forms[0];
        }else if (forms.size() > 1){
            logger.log(
                "Opponent slot " + std::to_string(slot + 1) + " is ambiguous, leaving it empty. Candidates: " +
                StringTools::join(forms, ", "),
                LogLevel::Warning
            );
        }
    }
    return team;
}


std::optional<TeamPreview> read_team_preview(Logger& logger, const ImageViewRGB32& screen){
    TeamPreview preview;
    preview.format = read_battle_format(logger, screen);
    if (preview.format == BattleFormat::UNKNOWN){
        return std::nullopt;
    }
    preview.opponent_team = read_opponent_team(logger, screen);
    const std::array<std::string, TEAM_PREVIEW_SLOTS>& team = preview.opponent_team;
    const size_t empty_slots = std::count(team.begin(), team.end(), "");
    if (TEAM_PREVIEW_SLOTS - empty_slots < MIN_READ_SPRITES){
        return std::nullopt;
    }
    return preview;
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


TeamPreviewWatcher::TeamPreviewWatcher(Logger& logger)
    : VisualInferenceCallback("TeamPreviewWatcher")
    , m_logger(logger)
{}

void TeamPreviewWatcher::make_overlays(VideoOverlaySet& items) const{
    for (size_t slot = 0; slot < TEAM_PREVIEW_SLOTS; slot++){
        items.add(COLOR_RED, opponent_sprite_box(slot));
    }
}

bool TeamPreviewWatcher::process_frame(const ImageViewRGB32& frame, WallClock){
    std::optional<TeamPreview> preview = read_team_preview(m_logger, frame);
    if (!preview){
        return false;
    }
    //  The sprites slide in. So read them until they don't change.
    const bool stable = preview->opponent_team == m_preview.opponent_team;
    m_preview = std::move(*preview);
    if (stable){
        m_screen = frame.copy();
    }
    return stable;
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
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_10.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"metagross", "lucario", "primarina", "hippowdon", "latios", "corviknight"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_11.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"skeledirge", "staraptor", "squawkabilly-blue-plumage", "grimmsnarl", "gyarados", "goodra-hisui"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedDoubles_2.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"regigigas", "incineroar", "sinistcha", "salamence", "grafaiai", "starmie"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/RankedDoubles_3.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"dondozo", "tatsugiri-stretchy", "farigiraf", "kangaskhan", "torkoal", "sylveon"}
    );
    //  Unlike ranked battles, competitions don't show the type matchups.
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/CompetitionDoubles_1.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"gengar", "ditto", "staraptor", "kangaskhan", "garchomp", "gliscor"}
    );
    database.add<Test_TeamPreviewReader>(
        "PokemonChampions/TeamPreviewReader/CompetitionDoubles_2.png",
        std::array<std::string, TEAM_PREVIEW_SLOTS>{"pelipper", "tatsugiri-curly", "gengar", "archaludon", "rillaboom", "raichu"}
    );
}



}
}
}
