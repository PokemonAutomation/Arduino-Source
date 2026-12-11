/*  Video Overlay Drawer Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Checks that `draw_overlay()` renders a fully transparent image for
 *  an empty session, and that overlay content lands on the expected pixels
 *  with the overlay's alpha, so the image can be composited over a video.
 *
 */

#include <cstdint>
#include <string>
#include <vector>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/VideoPipeline/UI/VideoOverlayDrawer.h"
#include "CommonFramework/VideoPipeline/VideoOverlayOption.h"
#include "CommonFramework/VideoPipeline/VideoOverlaySession.h"
#include "CommonFramework/VideoPipeline/VideoOverlayTypes.h"
#include "VideoOverlayDrawer_Tests.h"

namespace PokemonAutomation{
namespace{



std::string check(bool condition, const std::string& message){
    return condition ? "" : message;
}

bool is_fully_transparent(const ImageRGB32& image){
    for (size_t y = 0; y < image.height(); y++){
        for (size_t x = 0; x < image.width(); x++){
            if (image.pixel(x, y) != 0){
                return false;
            }
        }
    }
    return true;
}



class Test_VideoOverlayDrawer_Empty : public UnitTest{
public:
    Test_VideoOverlayDrawer_Empty()
        : UnitTest("CommonFramework::VideoOverlayDrawer - an empty session renders fully transparent")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const Resolution resolution(64, 48);

        VideoOverlayOption option;
        VideoOverlaySession session(logger, option);

        std::vector<std::string> errors;
        ImageRGB32 image = draw_overlay(session, resolution);
        errors.push_back(check((bool)image, "The drawer returned a null image."));
        if (!image){
            return UnitTestResult("The drawer returned a null image.");
        }
        errors.push_back(check(
            image.width() == resolution.width && image.height() == resolution.height,
            "The image should match the requested resolution."
        ));
        errors.push_back(check(
            is_fully_transparent(image),
            "An empty session should render an image with no visible pixels."
        ));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};


class Test_VideoOverlayDrawer_Box : public UnitTest{
public:
    Test_VideoOverlayDrawer_Box()
        : UnitTest("CommonFramework::VideoOverlayDrawer - boxes render with their color and leave the rest transparent")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        //  The box spans x/y in [4, 12] of a 16x16 image, and the border is
        //  drawn from (5, 5) with the widget's off-center correction.
        const Resolution resolution(16, 16);
        const uint32_t BOX_COLOR = 0xff00ff00;

        VideoOverlayOption option;
        VideoOverlaySession session(logger, option);
        //  `add_box()` stores a pointer to the box, so the box must outlive
        //  the session.
        const OverlayBox box(Color(BOX_COLOR), ImageFloatBox(0.25, 0.25, 0.5, 0.5), "");
        session.add_box(box);

        std::vector<std::string> errors;
        ImageRGB32 image = draw_overlay(session, resolution);
        errors.push_back(check((bool)image, "The drawer returned a null image."));
        if (!image){
            return UnitTestResult("The drawer returned a null image.");
        }
        errors.push_back(check(
            image.pixel(5, 5) == BOX_COLOR,
            "The box border pixel should be drawn with the box color."
        ));
        errors.push_back(check(
            image.pixel(8, 8) == 0,
            "The inside of a box outline should stay transparent."
        ));
        errors.push_back(check(
            image.pixel(0, 0) == 0,
            "Pixels outside the box should stay transparent."
        ));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};


class Test_VideoOverlayDrawer_Log : public UnitTest{
public:
    Test_VideoOverlayDrawer_Log()
        : UnitTest("CommonFramework::VideoOverlayDrawer - the log background keeps its alpha")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const Resolution resolution(16, 16);

        VideoOverlayOption option;
        VideoOverlaySession session(logger, option);
        session.set_enabled_log(true);
        session.add_log("hello");

        std::vector<std::string> errors;
        ImageRGB32 image = draw_overlay(session, resolution);
        errors.push_back(check((bool)image, "The drawer returned a null image."));
        if (!image){
            return UnitTestResult("The drawer returned a null image.");
        }
        //  The log background box starts at (1, 2) and is semi-transparent
        //  dark gray: (10, 10, 10) with alpha 200.
        const uint32_t pixel = image.pixel(2, 3);
        const uint32_t alpha = (pixel >> 24) & 0xff;
        const uint32_t red   = (pixel >> 16) & 0xff;
        const uint32_t green = (pixel >> 8) & 0xff;
        const uint32_t blue  = (pixel >> 0) & 0xff;
        errors.push_back(check(
            alpha == 200,
            "The log background should be drawn with alpha 200, got " + std::to_string(alpha) + "."
        ));
        errors.push_back(check(
            red < 16 && green < 16 && blue < 16,
            "The log background should be dark gray."
        ));
        errors.push_back(check(
            red == green && green == blue,
            "The log background should be neutral gray."
        ));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};



class Test_VideoOverlayDrawer_BoxPadding : public UnitTest{
public:
    Test_VideoOverlayDrawer_BoxPadding()
        : UnitTest("CommonFramework::VideoOverlayDrawer - a padded row stride lands the box on the right pixels")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        //  30 pixels wide is 120 bytes per row, which the buffer rounds up to
        //  128. A render that used the wrong stride would drift the rows by 8
        //  bytes each and miss the box border checked below.
        const Resolution resolution(30, 12);
        const uint32_t BOX_COLOR = 0xff0000ff;

        VideoOverlayOption option;
        VideoOverlaySession session(logger, option);
        //  `add_box()` stores a pointer to the box, so the box must outlive
        //  the session.
        const OverlayBox box(Color(BOX_COLOR), ImageFloatBox(0.2, 0.2, 0.6, 0.6), "");
        session.add_box(box);

        std::vector<std::string> errors;
        ImageRGB32 image = draw_overlay(session, resolution);
        errors.push_back(check((bool)image, "The drawer returned a null image."));
        if (!image){
            return UnitTestResult("The drawer returned a null image.");
        }
        //  The box spans x/y in [6, 24] x [2, 9], and the border is drawn from
        //  (7, 3). Check the left border on a middle row.
        errors.push_back(check(
            image.pixel(7, 6) == BOX_COLOR,
            "The left box border should be drawn on its column on every row."
        ));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};


class Test_VideoOverlayDrawer_Reuse : public UnitTest{
public:
    Test_VideoOverlayDrawer_Reuse()
        : UnitTest("CommonFramework::VideoOverlayDrawer - a reused buffer comes back fully transparent")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        //  A resolution no other test uses, so the pool for it only ever sees
        //  the buffers of this test.
        const Resolution resolution(48, 32);
        const uint32_t BOX_COLOR = 0xff00ff00;

        VideoOverlayOption option;
        VideoOverlaySession session(logger, option);
        //  `add_box()` stores a pointer to the box, so the box must outlive
        //  the session.
        const OverlayBox box(Color(BOX_COLOR), ImageFloatBox(0.25, 0.25, 0.5, 0.5), "");
        session.add_box(box);

        std::vector<std::string> errors;
        {
            //  Draw the box, then let the image go back to the buffer pool.
            ImageRGB32 image = draw_overlay(session, resolution);
            errors.push_back(check((bool)image, "The drawer returned a null image."));
            if (!image){
                return UnitTestResult("The drawer returned a null image.");
            }
            //  The box spans x/y in [12, 36] x [8, 24], and the border is
            //  drawn from (13, 9).
            errors.push_back(check(
                image.pixel(13, 9) == BOX_COLOR,
                "The box border should be drawn with the box color."
            ));
        }

        //  Draw again at the same resolution. The pool hands the same buffer
        //  back, so without clearing it first, the old box would still show.
        session.remove_box(box);
        ImageRGB32 image = draw_overlay(session, resolution);
        errors.push_back(check((bool)image, "The drawer returned a null image."));
        if (!image){
            return UnitTestResult("The drawer returned a null image.");
        }
        errors.push_back(check(
            is_fully_transparent(image),
            "The reused buffer still holds pixels from the previous render."
        ));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};



} // anonymous namespace



void add_tests_VideoOverlayDrawer(UnitTestDatabase& database){
    database.add<Test_VideoOverlayDrawer_Empty>();
    database.add<Test_VideoOverlayDrawer_Box>();
    database.add<Test_VideoOverlayDrawer_Log>();
    database.add<Test_VideoOverlayDrawer_BoxPadding>();
    database.add<Test_VideoOverlayDrawer_Reuse>();
}



}