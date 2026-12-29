/*  Test Utils
 *
 *  From: https://github.com/PokemonAutomation/
 *  
 *  
 */


#ifndef PokemonAutomation_Tests_TestUtils_H
#define PokemonAutomation_Tests_TestUtils_H

#include <string>
#include <vector>
#include <map>
#include "CommonFramework/AudioPipeline/AudioFeed.h"
//#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlay.h"
//#include "NintendoSwitch/NintendoSwitch_ConsoleHandle.h"


namespace PokemonAutomation{

//  Parse filename base into words.
//  Words are separated by '_'.
std::vector<std::string> parse_words(const std::string& filename_base);

//  Convert string to size_t. Return true if succeed.
bool parse_size_t(const std::string& word, size_t& number);

//  Convert string to int. Return true if succeed.
bool parse_int(const std::string& word, int& number);

//  Convert string to float. Return true if succeed.
bool parse_float(const std::string& word, float& number);

//  Convert string of "True" or "False" to bool. Return true if succeed.
bool parse_bool(const std::string& word, bool& value);

//  Load sprite counts from a text file.
//  Each line is:
//  <slug> (optional number of slug count, default 1)
bool load_sprite_count(const std::string& filepath, std::map<std::string, int>& sprites);

//  Load a list of slugs from a text file.
//  Each line is a slug.
bool load_slug_list(const std::string& filepath, std::vector<std::string>& sprites);

//  Slug with a 2D relative coordinate on image.
struct SlugWith2DCoordinate{
    std::string slug;
    double x = 0.;  //  range: [0.0, 1.0)
    double y = 0.;  //  range: [0.0, 1.0)
};

//  Load a list of slugs, each with a 2D point, from a text file.
//  Each line is "<slug> <x> <y>", e.g. "psyduck 0.6276 0.4426". Empty lines are skipped.
// x and y are relative to the image size, from 0.0 to 1.0: x from the left edge to the right edge,
//  y from the top edge to the bottom edge. So the file still works on a resized copy of the image.
//  Return false if the file can't be opened.
//  Throws ParseException if a line has no point, a word that isn't a number, a number outside 0.0 to 1.0
//  (e.g. a point in pixels), or extra words.
bool load_slug_list_with_2d_coordinates(const std::string& filepath, std::vector<SlugWith2DCoordinate>& slugs);


//  Implement the dummy interface of VideoFeed so that we can test
//  the video inference code that relies on a VideoFeed.
class DummyVideoFeed: public VideoFeed{
public:
    DummyVideoFeed(){}

    virtual void add_frame_listener(VideoFrameListener& listener) override{}
    virtual void remove_frame_listener(VideoFrameListener& listener) override{}

    //  Can call from anywhere.
    virtual void reset() override{}

    virtual VideoSnapshot snapshot_latest_blocking() override{ return VideoSnapshot(); }
    virtual VideoSnapshot snapshot_recent_nonblocking(WallClock min_time) override{ return VideoSnapshot(); }

    virtual double fps_source() const override{ return 0; }
    virtual double fps_display() const override{ return 0; }
};

//  Implement the dummy interface of VideoOverlay so that we can test
//  the video inference code that relies on a VideoOverlay.
class DummyVideoOverlay: public VideoOverlay{
public:
    DummyVideoOverlay(){}

    virtual void add_box(const OverlayBox& box) override{}
    virtual void remove_box(const OverlayBox& box) override{}

    virtual void add_text(const OverlayText& text) override{}
    virtual void remove_text(const OverlayText& text) override{}

    virtual void add_image(const OverlayImage& image) override{}
    virtual void remove_image(const OverlayImage& image) override{}

    virtual void add_log(std::string message, Color color) override{}
    virtual void clear_log() override{}

    virtual void add_stat(OverlayStat& stat) override{}
    virtual void remove_stat(OverlayStat& stat) override{}

    virtual void add_hid_listener(VideoDisplayHidListener& listener) override{}
    virtual void remove_hid_listener(VideoDisplayHidListener& listener) override{}
};

//  Implement the dummy interface of AudioFeed so that we can test
//  the audio inference code that relies on an AudioFeed.
class DummyAudioFeed: public AudioFeed{
public:
    DummyAudioFeed(){}
    virtual void reset() override {}

    virtual std::vector<AudioSpectrum> spectrums_since(uint64_t starting_seqnum) override { return std::vector<AudioSpectrum>(); }

    virtual std::vector<AudioSpectrum> spectrums_latest(size_t num_last_spectrums) override { return std::vector<AudioSpectrum>(); }

    void add_overlay(uint64_t starting_seqnum, size_t end_seqnum, Color color) override {}
};





#define TEST_RESULT_EQUAL_STR(result, target) \
    do { \
        if ((result) != (target)){\
            std::stringstream _ss;   \
            _ss << "Error: " << __func__ << ":" << __LINE__ << " result is " << (result) << " but should be " << (target) << "." << std::endl; \
            return _ss.str(); \
        } \
    } while (0)

#define TEST_RESULT_COMPONENT_EQUAL_STR(result, target, component_name) \
    do { \
        if ((result) != (target)){\
            std::stringstream _ss;   \
            _ss << "Error: " << __func__ << ":" << __LINE__ << " " << component_name << " result is " << (result) << " but should be " << \
                (target) << "." << std::endl; \
            return _ss.str(); \
        } \
    } while (0)

#define TEST_RESULT_COMPONENT_EQUAL_WITH_PRINT_FUNC_STR(result, target, component_name, print_func) \
    do { \
        if ((result) != (target)){\
            std::stringstream _ss;   \
            _ss << "Error: " << __func__ << ":" << __LINE__ << " " << component_name << " result is " << print_func(result) << " but should be " << \
                print_func(target) << "." << std::endl; \
            return _ss.str(); \
        } \
    } while (0)

#define TEST_RESULT_APPROXIMATE_STR(result, target, threshold) \
    do { \
        if (std::fabs((result) - (target)) > (threshold)){\
            std::stringstream _ss;   \
            _ss << "Error: " << __func__ << ":" << __LINE__ << " result is " << (result) << " but should be close to " << (target) << \
                " with threshold: " << (threshold) << "." << std::endl; \
            return _ss.str(); \
        } \
    } while (0)

#define TEST_RESULT_APPROXIMATE_STR(result, target, threshold) \
    do { \
        if (std::fabs((result) - (target)) > (threshold)){\
            std::stringstream _ss;   \
            _ss << "Error: " << __func__ << ":" << __LINE__ << " result is " << (result) << " but should be close to " << (target) << \
                " with threshold: " << (threshold) << "." << std::endl; \
            return _ss.str(); \
        } \
    } while (0)


}

#endif
