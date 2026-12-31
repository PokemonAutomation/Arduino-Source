/*  Battle Format Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonTools/OCR/OCR_NumberReader.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattleFormatReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{


std::string battle_format_name(BattleFormat format){
    switch (format){
    case BattleFormat::SINGLES:
        return "Singles";
    case BattleFormat::DOUBLES:
        return "Doubles";
    default:
        return "(unknown)";
    }
}

std::string battle_format_slug(BattleFormat format){
    switch (format){
    case BattleFormat::SINGLES:
        return "singles";
    case BattleFormat::DOUBLES:
        return "doubles";
    default:
        return "";
    }
}


ImageFloatBox pokemon_to_select_box(){
    return ImageFloatBox(226. / 1920, 930. / 1080, 20. / 1920, 34. / 1080);
}

BattleFormat read_battle_format(Logger& logger, const ImageViewRGB32& screen){
    //  Light gray digit on a purple button.
    const int pokemon_to_select = OCR::read_number_waterfill(
        logger,
        extract_box_reference(screen, pokemon_to_select_box()),
        0xff808080, 0xffffffff
    );
    switch (pokemon_to_select){
    case 3:
        return BattleFormat::SINGLES;
    case 4:
        return BattleFormat::DOUBLES;
    default:
        return BattleFormat::UNKNOWN;
    }
}



class Test_BattleFormatReader : public ImageUnitTest{
public:
    Test_BattleFormatReader(const std::string& image, BattleFormat expected)
        : ImageUnitTest(std::format("PokemonChampions::BattleFormatReader - {}", image), {image})
        , m_expected(expected)
    {
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        const BattleFormat format = read_battle_format(logger, images[0]);
        if (format != m_expected){
            return std::format("Expected {}, received {}", battle_format_name(m_expected), battle_format_name(format));
        }
        return true;
    }

    BattleFormat m_expected;
};

void add_tests_BattleFormatReader(UnitTestDatabase& database){
    for (int i = 1; i <= 11; i++){
        database.add<Test_BattleFormatReader>(
            std::format("PokemonChampions/TeamPreviewReader/RankedSingles_{}.png", i),
            BattleFormat::SINGLES
        );
    }
    for (int i = 1; i <= 3; i++){
        database.add<Test_BattleFormatReader>(
            std::format("PokemonChampions/TeamPreviewReader/RankedDoubles_{}.png", i),
            BattleFormat::DOUBLES
        );
    }
    for (int i = 1; i <= 2; i++){
        database.add<Test_BattleFormatReader>(
            std::format("PokemonChampions/TeamPreviewReader/CompetitionDoubles_{}.png", i),
            BattleFormat::DOUBLES
        );
    }
}



}
}
}
