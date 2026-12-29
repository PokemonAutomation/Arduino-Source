/*  Map Zoom Level Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/Images/ImageFilter.h"
//#include "Tests/TestUtils.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonLA_MapZoomLevelReader.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLA{

int read_map_zoom_level(const ImageViewRGB32& screen){
    
    //  The three locations of the yellow disk on the zoom gauge, from left to right.
    //  Left most is Hisui map, zoom level 0. Right most is local view, zoom level 2.
    const ImageFloatBox boxes[3] = {
        {0.780, 0.085, 0.008, 0.014},
        {0.795, 0.082, 0.010, 0.019},
        {0.807, 0.081, 0.014, 0.022},
    };

    //  The color range of the yellow disk that indicates zoom level.
    //  The gauge is translucent, so a yellow berry icon on the map can show through it in a paler
    //  yellow, e.g. (170, 175, 124). The blue channel range limit excludes that.
    const uint32_t min_yellow = combine_rgb(160, 160, 0);
    const uint32_t max_yellow = combine_rgb(255, 255, 110);

    //  At least this fraction of a box must be yellow for the disk to be there.
    const double min_yellow_fraction = 0.1;

    double largest_yellow_fraction = min_yellow_fraction;
    int zoom_level = -1;

    for (int i = 0; i < 3; i++){
        const ImageViewRGB32 box_image = extract_box_reference(screen, boxes[i]);
        size_t num_yellow_pixels = 0;
        filter_rgb32_range(num_yellow_pixels, box_image, min_yellow, max_yellow, Color(0), false);

        const double yellow_fraction = (double)num_yellow_pixels / (box_image.width() * box_image.height());
        if (yellow_fraction > largest_yellow_fraction){
            largest_yellow_fraction = yellow_fraction;
            zoom_level = i;
        }
    }

    return zoom_level;
}








class Test_MapZoomLevelReader : public ImageUnitTest{
public:
    Test_MapZoomLevelReader(
        const std::string& image,
        int expected
    )
        : ImageUnitTest("PokemonLA::MapZoomLevelReader - " + image, {image})
        , m_expected(expected)
    {}

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        const ImageRGB32& image = images[0];
        int zoom = read_map_zoom_level(image);
        return zoom == m_expected;
    };

private:
    int m_expected;
};



void add_tests_MapZoomLevelReader(UnitTestDatabase& database){
    database.add<Test_MapZoomLevelReader>("PokemonLA/MapZoomLevelReader/macOS_bright/Icelands_1.png", 1);
    database.add<Test_MapZoomLevelReader>("PokemonLA/MapZoomLevelReader/macOS_bright/Icelands_2.png", 2);
    database.add<Test_MapZoomLevelReader>("PokemonLA/MapZoomLevelReader/macOS_bright/IcelandsBerryIconLeft_2.png", 2);
    database.add<Test_MapZoomLevelReader>("PokemonLA/MapZoomLevelReader/macOS_bright/IcelandsBerryIconMiddle_2.png", 2);
    database.add<Test_MapZoomLevelReader>("PokemonLA/MapZoomLevelReader/macOS_bright/Village_0.png", 0);

}







}
}
}
