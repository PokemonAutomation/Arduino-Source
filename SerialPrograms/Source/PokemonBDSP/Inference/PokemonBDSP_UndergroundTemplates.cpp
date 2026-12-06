/*  Underground Templates
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <deque>
#include <vector>
#include <cmath>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageRGB32_OpenCV.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "PokemonBDSP_UndergroundTemplates.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


namespace{

void to_match_format(const ImageViewRGB32& image, bool grey, cv::Mat& out){
    if (grey){
        cv::cvtColor(to_OpenCV_ref(image), out, cv::COLOR_BGRA2GRAY);
    }else{
        cv::cvtColor(to_OpenCV_ref(image), out, cv::COLOR_BGRA2BGR);
    }
}

//  Room around a cell for the 50x50 templates to slide in, in 720p pixels.
const double CELL_PADDING = 12;

//  Mysterious Shards are magenta-pink (about 212,120,168): blue well above
//  green. Red Shards (salmon, about 207,105,98) and Red Spheres (deep red,
//  R - G about 145) have the same shape scores. Over the strongly red pixels
//  of the cell, count the "magenta" ones (B - G > 25) and how deep their red
//  is. The probe cursor (bright red, G and B under 90) and the hammer flash
//  (near white or yellow) are left out.
struct RedColours{
    double red_share = 0;       //  Strongly red pixels, share of the cell.
    double magenta_share = 0;   //  Magenta ones among them, share of the cell.
    double magenta_depth = 0;   //  Mean R - G of the magenta pixels.
    //  Dark crimson, the rim of the Red Spheres. Mysterious Shards have
    //  almost none.
    double crimson_share = 0;
    //  Median hue of the magenta pixels: Mysterious Shards 319-344,
    //  purple items 280-307.
    double magenta_hue = 0;
    //  Of the strongly red pixels, the share that lean pink (blue no lower
    //  than green). Mysterious Shards 0.40 up, even on the top row of
    //  Shard L, which has no magenta. Red Shards (salmon) have none.
    double rose_share = 0;
};
RedColours red_colours(const ImageViewRGB32& cell){
    RedColours ret;
    size_t total = 0;
    size_t red = 0;
    size_t magenta = 0;
    size_t crimson = 0;
    size_t rose = 0;
    double depth = 0;
    std::vector<double> hues;
    for (size_t y = 0; y < cell.height(); y++){
        for (size_t x = 0; x < cell.width(); x++){
            uint32_t pixel = cell.pixel(x, y);
            int r = (pixel >> 16) & 0xff;
            int g = (pixel >> 8) & 0xff;
            int b = pixel & 0xff;
            total++;
            if (r > 140 && g < 70 && b >= 40 && b <= 140){
                crimson++;
            }
            if (g < 90 && b < 90){
                continue;   //  Cursor.
            }
            if (r > 200 && g > 180){
                continue;   //  Flash.
            }
            if (r > 150 && r - g > 60){
                red++;
                if (b - g >= 5){
                    rose++;
                }
                if (b - g > 25){
                    magenta++;
                    depth += r - g;
                    //  Green is the smallest here; red or blue the largest.
                    int hi = std::max(r, b);
                    double d = hi - g;
                    double hue = hi == r
                        ? 360 - 60 * (double)(b - g) / d
                        : 240 + 60 * (double)(r - g) / d;
                    hues.push_back(hue);
                }
            }
        }
    }
    if (total > 0){
        ret.red_share = (double)red / total;
        ret.magenta_share = (double)magenta / total;
        ret.crimson_share = (double)crimson / total;
    }
    if (!hues.empty()){
        std::nth_element(hues.begin(), hues.begin() + hues.size() / 2, hues.end());
        ret.magenta_hue = hues[hues.size() / 2];
    }
    if (magenta > 0){
        ret.magenta_depth = depth / magenta;
    }
    if (red > 0){
        ret.rose_share = (double)rose / red;
    }
    return ret;
}
//  Only cells with plenty of red are judged; a mostly white or yellow piece
//  (the centre of Shard L) is left to the shape match.
const double RED_MIN_SHARE = 0.15;
const int ITEM_MIN_VALUE = 90;              //  0.35 of 255.
const double ITEM_MIN_SATURATION = 0.45;
const double ITEM_BROWN_HUE_LOW = 15;
const double ITEM_BROWN_HUE_HIGH = 62;     //  Sand reaches 60.
const double ITEM_MAX_WALL_SCORE = 0.92;     //  Finds 0.89 at most, plain wall 0.96 up.
const double ITEM_MIN_SHARE = 0.05;         //  Wall 2% at most, cursor alone 4%.
const double MAGENTA_MAX_DEPTH = 120;
//  A probe that only uncovers the tip of a Mysterious Shard shows a small
//  pink corner, too little for the shape match or the item check.
const double MAGENTA_TIP_MIN_SHARE = 0.005;
const double MAGENTA_TIP_MAX_CRIMSON = 0.03;    //  Mysterious 2.5% at most, Red Sphere S 4.4% up.
const double MAGENTA_TIP_MIN_HUE = 312;         //  Mysterious 319 up, purple items 307 at most.
//  A red cell that matches a shard shape is a Red Sphere when it has the
//  dark crimson rim, and a Red Shard when none of its red leans pink.
//  Otherwise it's a Mysterious Shard: the top row of Shard L is red with
//  no magenta at all, so magenta alone can't be the test.
const double ROSE_MIN_SHARE = 0.12;
//  Share of a cell's pixels in Mysterious Shard pink that marks a possible
//  shard corner. Not measured on a real corner yet: a guess, kept low,
//  because a false alarm only costs a few pick strikes.
const double SHARD_PINK_MIN_SHARE = 0.01;             //  Mysterious 0.40 up, Red Shards 0.00.

//  Items are strongly coloured; the wall layers are grey, beige or brown.
//  Returns the share of the cell that is clearly coloured, leaving out the
//  probe cursor, the hammer flash and brown/beige hues.
double item_colour_share(const ImageViewRGB32& cell){
    size_t total = 0;
    size_t coloured = 0;
    for (size_t y = 0; y < cell.height(); y++){
        for (size_t x = 0; x < cell.width(); x++){
            uint32_t pixel = cell.pixel(x, y);
            int r = (pixel >> 16) & 0xff;
            int g = (pixel >> 8) & 0xff;
            int b = pixel & 0xff;
            total++;
            if (g < 90 && b < 90){
                continue;   //  Cursor.
            }
            if (r > 200 && g > 180){
                continue;   //  Flash.
            }
            int hi = std::max(r, std::max(g, b));
            int lo = std::min(r, std::min(g, b));
            if (hi < ITEM_MIN_VALUE || hi - lo < ITEM_MIN_SATURATION * hi){
                continue;
            }
            double hue;
            double d = hi - lo;
            if (hi == r){
                hue = 60 * std::fmod((g - b) / d + 6, 6);
            }else if (hi == g){
                hue = 60 * ((b - r) / d + 2);
            }else{
                hue = 60 * ((r - g) / d + 4);
            }
            if (hue >= ITEM_BROWN_HUE_LOW && hue <= ITEM_BROWN_HUE_HIGH){
                continue;   //  Soil and rock browns.
            }
            coloured++;
        }
    }
    return total == 0 ? 0 : (double)coloured / total;
}

}


ImageFloatBox dig_cell_box(int col, int row){
    const double W = 1280;
    const double H = 720;
    double x = DIG_WALL_LEFT + DIG_CELL_SIZE * col;
    double y = DIG_WALL_TOP + DIG_CELL_SIZE * row;
    return ImageFloatBox(x / W, y / H, DIG_CELL_SIZE / W, DIG_CELL_SIZE / H);
}



UndergroundTemplate::UndergroundTemplate(const std::string& name, bool grey, double threshold)
    : m_name(name)
    , m_grey(grey)
    , m_threshold(threshold)
{
    std::string path = RESOURCE_PATH() + "PokemonBDSP/Underground/" + name + ".png";
    ImageRGB32 image(path);
    if (!image){
        throw FileException(
            nullptr, PA_CURRENT_FUNCTION,
            "Unable to load the underground template.", path
        );
    }
    to_match_format(image, grey, m_template);
}

double UndergroundTemplate::score(const ImageViewRGB32& frame, const ImageFloatBox& area) const{
    if (!frame || frame.height() == 0){
        return -1;
    }

    ImageViewRGB32 region = extract_box_reference(frame, area);
    if (!region){
        return -1;
    }

    ImageRGB32 rescaled;
    if (frame.height() != UNDERGROUND_TEMPLATE_HEIGHT){
        double scale = (double)UNDERGROUND_TEMPLATE_HEIGHT / (double)frame.height();
        size_t width = (size_t)std::llround(region.width() * scale);
        size_t height = (size_t)std::llround(region.height() * scale);
        if (width == 0 || height == 0){
            return -1;
        }
        rescaled = region.scale_to(width, height);
        region = rescaled;
    }
    if (region.width() < (size_t)m_template.cols || region.height() < (size_t)m_template.rows){
        return -1;
    }

    cv::Mat image;
    to_match_format(region, m_grey, image);

    cv::Mat scores;
    cv::matchTemplate(image, m_template, scores, cv::TM_CCOEFF_NORMED);
    double best = -1;
    cv::minMaxLoc(scores, nullptr, &best);
    if (std::isnan(best)){
        return -1;
    }
    return best;
}



const char* dig_cell_kind_name(DigCellKind kind){
    switch (kind){
    case DigCellKind::ROCK:     return "rock";
    case DigCellKind::STONE:    return "stone";
    case DigCellKind::SOIL:     return "soil";
    case DigCellKind::HOLE:     return "hole";
    case DigCellKind::SHARD_L:  return "Shard L";
    case DigCellKind::SHARD_S:  return "Shard S";
    default:                    return "unknown";
    }
}
std::string DigCellReading::to_str() const{
    std::string ret = dig_cell_kind_name(kind);
    if (kind == DigCellKind::SHARD_L || kind == DigCellKind::SHARD_S){
        ret += " part " + std::to_string(part);
    }
    ret += " (best " + best_name + " " + tostr_fixed(best_score, 2);
    ret += ", wall " + tostr_fixed(best_wall_score, 2);
    ret += ", shard " + tostr_fixed(best_shard_score, 2) + ")";
    return ret;
}



ImageFloatBox minimap_box(){
    return ImageFloatBox(0.0, 0.0, (double)MINIMAP_WIDTH / 1280, (double)MINIMAP_HEIGHT / 720);
}

std::string MinimapReading::to_str() const{
    if (!player_found){
        return "player not found";
    }
    std::string ret = "player (" + std::to_string(player.x) + ", " + std::to_string(player.y) + "), ";
    ret += std::to_string(dig_spots.size()) + " dig spot(s)";
    if (has_route){
        ret += ", nearest (" + std::to_string(target.x) + ", " + std::to_string(target.y) + ")";
        ret += " " + std::to_string(route_length) + " px away";
        ret += ", heading to (" + std::to_string(waypoint.x) + ", " + std::to_string(waypoint.y) + ")";
        ret += ", straight for " + std::to_string(leg_length) + " px";
    }else if (!dig_spots.empty()){
        ret += ", none reachable";
    }
    return ret;
}

std::string PingReading::to_str() const{
    if (!found){
        return "no ping";
    }
    return "ping at (" + tostr_fixed(x, 3) + ", " + tostr_fixed(y, 3) + "), area " + std::to_string(area);
}
PingReading find_ping(const ImageViewRGB32& frame){
    PingReading ret;
    if (!frame){
        return ret;
    }
    const int W = 1280;
    const int H = 720;
    ImageRGB32 scaled = frame.scale_to(W, H);
    cv::Mat bgr;
    cv::cvtColor(to_OpenCV_ref(scaled), bgr, cv::COLOR_BGRA2BGR);

    //  The sparkle is a near-white four-point star about 40px across. Lamps
    //  on the walls are bright too, but in small separate stripes.
    cv::Mat bright(H, W, CV_8U, cv::Scalar(0));
    for (int y = 0; y < H; y++){
        const cv::Vec3b* row = bgr.ptr<cv::Vec3b>(y);
        for (int x = 0; x < W; x++){
            int b = row[x][0], g = row[x][1], r = row[x][2];
            bright.at<uint8_t>(y, x) = (r >= 245 && g >= 238 && b >= 200) ? 255 : 0;
        }
    }
    //  Skip the minimap, the R icon and the counter in the top-left.
    bright(cv::Rect(0, 0, 330, 270)).setTo(0);
    //  Skip the player, who lights up when R is pressed.
    bright(cv::Rect(
        (int)((PLAYER_SCREEN_X - 0.07) * W), (int)((PLAYER_SCREEN_Y - 0.06) * H),
        (int)(0.14 * W), (int)(0.22 * H)
    )).setTo(0);

    cv::Mat labels, stats, centroids;
    int n = cv::connectedComponentsWithStats(bright, labels, stats, centroids);
    for (int i = 1; i < n; i++){
        int area = stats.at<int>(i, cv::CC_STAT_AREA);
        int w = stats.at<int>(i, cv::CC_STAT_WIDTH);
        int h = stats.at<int>(i, cv::CC_STAT_HEIGHT);
        //  The sparkle pulses, so at its smallest it's only about 12px
        //  across. The wall lamps' stripes are flatter than that.
        if (area < 45 || w < 12 || h < 11){
            continue;
        }
        double aspect = (double)w / h;
        if (aspect < 0.6 || aspect > 1.67){
            continue;
        }
        //  A text box or a white screen is a solid block, the star is not.
        if (area > 0.8 * w * h || area > 700 || w > 90 || h > 90){
            continue;
        }
        //  Only the yellow sparkle marks a dig spot. Pink ones are something
        //  else, so look at the glow around the white core.
        {
            //  Look a little past the white core too, where the glow is.
            cv::Rect box(
                stats.at<int>(i, cv::CC_STAT_LEFT) - 6, stats.at<int>(i, cv::CC_STAT_TOP) - 6, w + 12, h + 12
            );
            box &= cv::Rect(0, 0, W, H);
            double sum_g = 0, sum_b = 0;
            int glow = 0;
            for (int y = box.y; y < box.y + box.height; y++){
                const cv::Vec3b* row = bgr.ptr<cv::Vec3b>(y);
                for (int x = box.x; x < box.x + box.width; x++){
                    int pb = row[x][0], pg = row[x][1], pr = row[x][2];
                    if (bright.at<uint8_t>(y, x) || pr + pg + pb <= 450){
                        continue;
                    }
                    sum_g += pg;
                    sum_b += pb;
                    glow++;
                }
            }
            //  Purple floor glints (traps, buried spheres) have a blue or
            //  pink glow. The dig sparkle's glow is yellow.
            if (glow >= 8 && (sum_g - sum_b) / glow < 50){
                continue;
            }
        }
        //  Dig spots are never in the bottom wall, but they can be in a
        //  side wall below the player. So only skip sparkles right below
        //  the player, or far down the screen.
        double cx = centroids.at<double>(i, 0) / W;
        double cy = centroids.at<double>(i, 1) / H;
        if (cy > PLAYER_SCREEN_Y + 0.12 && std::abs(cx - PLAYER_SCREEN_X) < 0.05){
            continue;
        }
        //  Side-wall spots have been seen as far as +0.43 below (dx +0.11).
        if (cy > PLAYER_SCREEN_Y + 0.47){
            continue;
        }
        //  Far below, only a side wall well off to the side counts. A bright
        //  speck in the black below the bottom wall shows at about +0.39
        //  with dx about 0.07.
        if (cy > PLAYER_SCREEN_Y + 0.18 && std::abs(cx - PLAYER_SCREEN_X) < 0.09){
            continue;
        }
        if (area > ret.area){
            ret.found = true;
            ret.area = area;
            ret.x = centroids.at<double>(i, 0) / W;
            ret.y = centroids.at<double>(i, 1) / H;
        }
    }
    return ret;
}



bool measure_scroll(const ImageViewRGB32& before, const ImageViewRGB32& after, double& dx, double& dy){
    dx = 0;
    dy = 0;
    if (!before || !after){
        return false;
    }
    const int W = 320;
    const int H = 180;
    //  Leave out the minimap on the left and the top and bottom edges.
    const cv::Rect CROP(80, 18, 240, 144);
    auto prepare = [&](const ImageViewRGB32& frame){
        ImageRGB32 scaled = frame.scale_to(W, H);
        cv::Mat grey, ret;
        cv::cvtColor(to_OpenCV_ref(scaled), grey, cv::COLOR_BGRA2GRAY);
        grey(CROP).convertTo(ret, CV_32F);
        return ret;
    };
    cv::Mat a = prepare(before);
    cv::Mat b = prepare(after);
    cv::Mat window;
    cv::createHanningWindow(window, a.size(), CV_32F);
    double response = 0;
    cv::Point2d shift = cv::phaseCorrelate(a, b, window, &response);
    if (response < 0.15){
        return false;
    }
    dx = shift.x / W;
    dy = shift.y / H;
    return true;
}



MinimapReading read_minimap(
    const ImageViewRGB32& frame, const std::vector<MinimapPoint>& skip,
    const MinimapPoint* prefer
){
    MinimapReading ret;
    if (!frame){
        return ret;
    }
    ImageViewRGB32 region = extract_box_reference(frame, minimap_box());
    if (!region){
        return ret;
    }
    ImageRGB32 scaled = region.scale_to(MINIMAP_WIDTH, MINIMAP_HEIGHT);
    cv::Mat bgr;
    cv::cvtColor(to_OpenCV_ref(scaled), bgr, cv::COLOR_BGRA2BGR);

    const int W = MINIMAP_WIDTH;
    const int H = MINIMAP_HEIGHT;
    cv::Mat pink(H, W, CV_8U, cv::Scalar(0));
    cv::Mat yellow(H, W, CV_8U, cv::Scalar(0));
    cv::Mat bright(H, W, CV_8U, cv::Scalar(0));
    cv::Mat dark_red(H, W, CV_8U, cv::Scalar(0));
    cv::Mat pink_white(H, W, CV_8U, cv::Scalar(0));
    cv::Mat path(H, W, CV_8U, cv::Scalar(0));
    for (int y = 0; y < H; y++){
        const cv::Vec3b* row = bgr.ptr<cv::Vec3b>(y);
        for (int x = 0; x < W; x++){
            int b = row[x][0], g = row[x][1], r = row[x][2];
            bool is_pink = r > 180 && g < 140 && b > 90 && r - g > 80;
            bool is_yellow = r > 200 && g > 140 && b < 90;
            bool is_bright = r > 230 && g > 190 && b > 190;
            bool is_dark_red = r > 140 && g < 60 && b < 70 && r - g > 100;
            bool is_pink_white = r > 235 && g > 180 && b > 180 && r - g >= 10;
            bool is_path = g > 190 && r > 120 && b > 110;
            pink.at<uint8_t>(y, x) = is_pink ? 255 : 0;
            yellow.at<uint8_t>(y, x) = is_yellow ? 255 : 0;
            bright.at<uint8_t>(y, x) = is_bright ? 255 : 0;
            dark_red.at<uint8_t>(y, x) = is_dark_red ? 255 : 0;
            pink_white.at<uint8_t>(y, x) = is_pink_white ? 255 : 0;
            path.at<uint8_t>(y, x) = (is_path || is_pink || is_yellow) ? 255 : 0;
        }
    }
    //  The light green line runs down the middle of each tunnel. Route along
    //  it (closing small gaps where markers sit on it) so the player keeps
    //  to the centre of the corridor. The widened mask is the fallback.
    cv::Mat core;
    cv::morphologyEx(path, core, cv::MORPH_CLOSE, cv::Mat::ones(3, 3, CV_8U));
    cv::dilate(path, path, cv::Mat::ones(3, 3, CV_8U));

    //  Player: a pink ring with a white centre. The secret base is pink too
    //  but has a dark red centre.
    auto near_secret_base = [&](const cv::Rect& box){
        cv::Rect grown(box.x - 3, box.y - 3, box.width + 6, box.height + 6);
        grown &= cv::Rect(0, 0, W, H);
        return cv::countNonZero(dark_red(grown)) >= 3;
    };
    {
        cv::Mat labels, stats, centroids;
        int n = cv::connectedComponentsWithStats(pink, labels, stats, centroids);
        int best_area = 0;
        for (int i = 1; i < n; i++){
            int area = stats.at<int>(i, cv::CC_STAT_AREA);
            if (area < 15){
                continue;
            }
            cv::Rect box(
                stats.at<int>(i, cv::CC_STAT_LEFT), stats.at<int>(i, cv::CC_STAT_TOP),
                stats.at<int>(i, cv::CC_STAT_WIDTH), stats.at<int>(i, cv::CC_STAT_HEIGHT)
            );
            if (cv::countNonZero(bright(box)) == 0 || near_secret_base(box)){
                continue;
            }
            if (area > best_area){
                best_area = area;
                ret.player_found = true;
                ret.player.x = (int)std::lround(centroids.at<double>(i, 0));
                ret.player.y = (int)std::lround(centroids.at<double>(i, 1));
            }
        }
    }

    //  When the player stands on a diamond, the yellow covers part of the
    //  ring. Fall back to its pinkish-white centre with pink around it.
    if (!ret.player_found){
        cv::Mat labels, stats, centroids;
        int n = cv::connectedComponentsWithStats(pink_white, labels, stats, centroids);
        int best_pink = 0;
        for (int i = 1; i < n; i++){
            cv::Rect centre(
                stats.at<int>(i, cv::CC_STAT_LEFT), stats.at<int>(i, cv::CC_STAT_TOP),
                stats.at<int>(i, cv::CC_STAT_WIDTH), stats.at<int>(i, cv::CC_STAT_HEIGHT)
            );
            if (near_secret_base(centre)){
                continue;
            }
            cv::Rect box(centre.x - 5, centre.y - 5, centre.width + 10, centre.height + 10);
            box &= cv::Rect(0, 0, W, H);
            int pink_count = cv::countNonZero(pink(box));
            if (pink_count >= 20 && pink_count > best_pink){
                best_pink = pink_count;
                ret.player_found = true;
                ret.player.x = (int)std::lround(centroids.at<double>(i, 0));
                ret.player.y = (int)std::lround(centroids.at<double>(i, 1));
            }
        }
    }

    //  Dig spots: yellow diamonds.
    {
        cv::Mat labels, stats, centroids;
        int n = cv::connectedComponentsWithStats(yellow, labels, stats, centroids);
        for (int i = 1; i < n; i++){
            //  The diamonds pulse, so accept small ones too.
            if (stats.at<int>(i, cv::CC_STAT_AREA) < 16){
                continue;
            }
            //  Lamps in the room behind the see-through minimap show up as
            //  big yellow patches. Diamonds are small.
            //  (Two or three diamonds next to each other can merge, so
            //  allow up to about three.)
            if (stats.at<int>(i, cv::CC_STAT_AREA) > 300 ||
                stats.at<int>(i, cv::CC_STAT_WIDTH) > 36 ||
                stats.at<int>(i, cv::CC_STAT_HEIGHT) > 36
            ){
                continue;
            }
            MinimapPoint p;
            p.x = (int)std::lround(centroids.at<double>(i, 0));
            p.y = (int)std::lround(centroids.at<double>(i, 1));
            bool skipped = false;
            for (const MinimapPoint& s : skip){
                if (std::abs(s.x - p.x) <= 6 && std::abs(s.y - p.y) <= 6){
                    skipped = true;
                }
            }
            if (!skipped){
                ret.dig_spots.push_back(p);
            }
        }
    }

    //  The minimap scrolls with the player, so the player's marker always
    //  sits at the same spot. It blinks and gets covered by diamonds, so
    //  use that spot whenever the marker isn't clearly there.
    if (!ret.player_found ||
        std::abs(ret.player.x - MINIMAP_PLAYER_X) > 8 ||
        std::abs(ret.player.y - MINIMAP_PLAYER_Y) > 8
    ){
        ret.player_found = true;
        ret.player.x = MINIMAP_PLAYER_X;
        ret.player.y = MINIMAP_PLAYER_Y;
    }

    if (ret.dig_spots.empty()){
        return ret;
    }

    std::vector<int> dist(W * H, -1);
    std::vector<int> prev(W * H, -1);
    int best_end = -1;
    int best_length = 0;
    MinimapPoint target;
    auto route = [&](const cv::Mat& mask) -> bool {
        //  Breadth-first search along the tunnels from the player.
        std::fill(dist.begin(), dist.end(), -1);
        std::fill(prev.begin(), prev.end(), -1);
        std::deque<int> queue;
        {
            //  Start from the nearest tunnel pixel to the player.
            int start = -1;
            for (int r = 0; r <= 6 && start < 0; r++){
                for (int dy = -r; dy <= r && start < 0; dy++){
                    for (int dx = -r; dx <= r && start < 0; dx++){
                        int x = ret.player.x + dx, y = ret.player.y + dy;
                        if (0 <= x && x < W && 0 <= y && y < H && mask.at<uint8_t>(y, x)){
                            start = y * W + x;
                        }
                    }
                }
            }
            if (start < 0){
                return false;
            }
            dist[start] = 0;
            queue.push_back(start);
        }
        while (!queue.empty()){
            int i = queue.front();
            queue.pop_front();
            int x = i % W, y = i / W;
            const int DX[4] = {1, -1, 0, 0};
            const int DY[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; k++){
                int nx = x + DX[k], ny = y + DY[k];
                if (nx < 0 || nx >= W || ny < 0 || ny >= H){
                    continue;
                }
                int j = ny * W + nx;
                if (dist[j] >= 0 || !mask.at<uint8_t>(ny, nx)){
                    continue;
                }
                dist[j] = dist[i] + 1;
                prev[j] = i;
                queue.push_back(j);
            }
        }

        //  The map is small, so a few pixels on it are a long walk in the game.
        //  Route to the reachable pixel closest to the diamond's centre, and
        //  count the rest of the way to the centre in the length.
        best_end = -1;
        best_length = 0;
        int preferred_end = -1;
        int preferred_length = 0;
        MinimapPoint preferred_spot;
        for (const MinimapPoint& spot : ret.dig_spots){
            int spot_end = -1;
            int spot_offset = 0;
            for (int dy = -4; dy <= 4; dy++){
                for (int dx = -4; dx <= 4; dx++){
                    int x = spot.x + dx, y = spot.y + dy;
                    if (x < 0 || x >= W || y < 0 || y >= H){
                        continue;
                    }
                    int j = y * W + x;
                    if (dist[j] < 0){
                        continue;
                    }
                    int offset = std::max(std::abs(dx), std::abs(dy));
                    if (spot_end < 0 || offset < spot_offset ||
                        (offset == spot_offset && dist[j] < dist[spot_end])
                    ){
                        spot_end = j;
                        spot_offset = offset;
                    }
                }
            }
            if (spot_end < 0){
                continue;
            }
            int length = dist[spot_end] + spot_offset;
            if (best_end < 0 || length < best_length){
                best_end = spot_end;
                best_length = length;
                target = spot;
            }
            if (prefer != nullptr &&
                std::abs(spot.x - prefer->x) <= 8 && std::abs(spot.y - prefer->y) <= 8 &&
                (preferred_end < 0 || length < preferred_length)
            ){
                preferred_end = spot_end;
                preferred_length = length;
                preferred_spot = spot;
            }
        }
        if (best_end < 0){
            return false;
        }
        if (preferred_end >= 0){
            best_end = preferred_end;
            best_length = preferred_length;
            target = preferred_spot;
        }
        return true;
    };
    if (!route(core) && !route(path)){
        return ret;
    }
    ret.target = target;

    ret.has_route = true;
    ret.route_length = best_length;

    //  Walk back from the end to the point LOOKAHEAD pixels from the start.
    const int LOOKAHEAD = 8;
    int i = best_end;
    while (dist[i] > LOOKAHEAD){
        i = prev[i];
    }
    ret.waypoint.x = i % W;
    ret.waypoint.y = i / W;

    //  The straight stretch at the start of the route: follow the route from
    //  the player while it stays on one row (or one column), allowing for
    //  the width of the tunnel line.
    {
        std::vector<int> steps;
        for (int j = best_end; j >= 0; j = prev[j]){
            steps.push_back(j);
        }
        std::reverse(steps.begin(), steps.end());
        const int SLACK = 3;
        int x0 = steps[0] % W, y0 = steps[0] / W;
        int axis = 0;   //  1 across, 2 up/down
        size_t k = 0;
        for (size_t s = 1; s < steps.size(); s++){
            int x = steps[s] % W, y = steps[s] / W;
            if (axis == 0){
                if (std::abs(x - x0) > SLACK){
                    axis = 1;
                }else if (std::abs(y - y0) > SLACK){
                    axis = 2;
                }else{
                    k = s;
                    continue;
                }
            }
            if ((axis == 1 && std::abs(y - y0) > SLACK) || (axis == 2 && std::abs(x - x0) > SLACK)){
                break;
            }
            k = s;
        }
        ret.leg_end.x = steps[k] % W;
        ret.leg_end.y = steps[k] / W;
        ret.leg_length = axis == 2 ? std::abs(ret.leg_end.y - y0) : std::abs(ret.leg_end.x - x0);
    }
    return ret;
}



const UndergroundTemplates& UndergroundTemplates::instance(){
    static UndergroundTemplates templates;
    return templates;
}

UndergroundTemplates::UndergroundTemplates()
    : m_tool_panel("mining", true, 0.85)
{
    //  Wall and hole thresholds are low on purpose: they only need to win
    //  the comparison against the shard templates.
    m_cells.push_back({DigCellKind::ROCK,  0, UndergroundTemplate("iwa",        false, 0.60)});
    m_cells.push_back({DigCellKind::ROCK,  0, UndergroundTemplate("iwa_c",      false, 0.60)});
    m_cells.push_back({DigCellKind::STONE, 0, UndergroundTemplate("isi",        false, 0.60)});
    m_cells.push_back({DigCellKind::STONE, 0, UndergroundTemplate("isi_c",      false, 0.60)});
    m_cells.push_back({DigCellKind::SOIL,  0, UndergroundTemplate("tuti",       false, 0.60)});
    m_cells.push_back({DigCellKind::SOIL,  0, UndergroundTemplate("tuti_c",     false, 0.60)});
    m_cells.push_back({DigCellKind::HOLE,  0, UndergroundTemplate("hazure",     false, 0.60)});
    m_cells.push_back({DigCellKind::HOLE,  0, UndergroundTemplate("hazure_isi", false, 0.60)});
    for (int c = 1; c <= 9; c++){
        m_cells.push_back({DigCellKind::SHARD_L, c, UndergroundTemplate("nazo_l" + std::to_string(c), false, 0.66)});
    }
    for (int c = 1; c <= 4; c++){
        m_cells.push_back({DigCellKind::SHARD_S, c, UndergroundTemplate("nazo_s" + std::to_string(c), false, 0.70)});
    }
}

//  With the hammer selected the tool buttons look different and the whole
//  panel scores about 0.44. The stone and the R label above the buttons
//  stay the same with either tool: 0.97 both ways.
const double TOOL_PANEL_TOP_SHARE = 0.28;
const double TOOL_PANEL_TOP_THRESHOLD = 0.92;

static double tool_panel_top_score(const ImageViewRGB32& frame){
    static const cv::Mat top = []{
        cv::Mat out;
        ImageRGB32 image(RESOURCE_PATH() + "PokemonBDSP/Underground/mining.png");
        if (!image){
            return out;
        }
        cv::Mat full;
        to_match_format(image, true, full);
        int rows = (int)(full.rows * TOOL_PANEL_TOP_SHARE);
        out = full(cv::Rect(0, 0, full.cols, rows)).clone();
        return out;
    }();
    if (top.empty() || !frame || frame.height() == 0){
        return -1;
    }
    ImageViewRGB32 region = extract_box_reference(frame, ImageFloatBox(0.84, 0.0, 0.16, TOOL_PANEL_TOP_SHARE + 0.02));
    if (!region){
        return -1;
    }
    ImageRGB32 rescaled;
    if (frame.height() != UNDERGROUND_TEMPLATE_HEIGHT){
        double scale = (double)UNDERGROUND_TEMPLATE_HEIGHT / (double)frame.height();
        size_t width = (size_t)std::llround(region.width() * scale);
        size_t height = (size_t)std::llround(region.height() * scale);
        if (width == 0 || height == 0){
            return -1;
        }
        rescaled = region.scale_to(width, height);
        region = rescaled;
    }
    if (region.width() < (size_t)top.cols || region.height() < (size_t)top.rows){
        return -1;
    }
    cv::Mat image;
    to_match_format(region, true, image);
    cv::Mat scores;
    cv::matchTemplate(image, top, scores, cv::TM_CCOEFF_NORMED);
    double best = -1;
    cv::minMaxLoc(scores, nullptr, &best);
    return std::isnan(best) ? -1 : best;
}

bool UndergroundTemplates::is_dig_screen(const ImageViewRGB32& frame) const{
    //  The panel is the rightmost 189 of 1280 columns.
    if (m_tool_panel.matches(frame, {0.84, 0.0, 0.16, 1.0})){
        return true;
    }
    return tool_panel_top_score(frame) >= TOOL_PANEL_TOP_THRESHOLD;
}

ImageFloatBox UndergroundTemplates::dialog_box(){
    //  Plain white inside the text box, clear of the text and the Yes/No box.
    return {0.66, 0.89, 0.10, 0.04};
}
ImageFloatBox UndergroundTemplates::dialog_text_box(){
    return {0.17, 0.80, 0.66, 0.17};
}
bool UndergroundTemplates::is_dialog_shown(const ImageViewRGB32& frame){
    //  The text box is a wide white panel along the bottom. Its text can
    //  be on either line, so count white pixels rather than needing an
    //  even colour.
    ImageViewRGB32 box = extract_box_reference(frame, ImageFloatBox(0.25, 0.84, 0.50, 0.11));
    if (!box){
        return false;
    }
    size_t white = 0;
    size_t total = 0;
    for (size_t y = 0; y < box.height(); y += 2){
        for (size_t x = 0; x < box.width(); x += 2){
            uint32_t pixel = box.pixel(x, y);
            uint32_t r = (pixel >> 16) & 0xff;
            uint32_t g = (pixel >> 8) & 0xff;
            uint32_t b = pixel & 0xff;
            if (r > 215 && g > 215 && b > 215){
                white++;
            }
            total++;
        }
    }
    return total > 0 && white >= total * 6 / 10;
}

DigCellReading UndergroundTemplates::read_cell(const ImageViewRGB32& frame, int col, int row) const{
    ImageFloatBox cell = dig_cell_box(col, row);
    double pad_x = CELL_PADDING / 1280;
    double pad_y = CELL_PADDING / 720;
    ImageFloatBox area(cell.x - pad_x, cell.y - pad_y, cell.width + 2 * pad_x, cell.height + 2 * pad_y);
    area.x = std::max(area.x, 0.0);
    area.y = std::max(area.y, 0.0);

    DigCellReading ret;
    const Entry* best = nullptr;
    const Entry* best_shard = nullptr;
    const Entry* best_wall = nullptr;
    for (const Entry& entry : m_cells){
        double score = entry.t.score(frame, area);
        bool shard = entry.kind == DigCellKind::SHARD_L || entry.kind == DigCellKind::SHARD_S;
        if (shard){
            if (score > ret.best_shard_score){
                ret.best_shard_score = score;
                best_shard = &entry;
            }
        }else if (score > ret.best_wall_score){
            ret.best_wall_score = score;
            best_wall = &entry;
        }
        if (score > ret.best_score){
            ret.best_score = score;
            best = &entry;
        }
    }
    if (best == nullptr){
        return ret;
    }
    ret.best_name = best->t.name();

    if (best_shard != nullptr &&
        ret.best_shard_score >= best_shard->t.threshold() &&
        ret.best_shard_score >= ret.best_wall_score + SHARD_MARGIN
    ){
        //  Colour check: a red item matches the shard shapes too.
        RedColours colours;
        ImageViewRGB32 pixels = extract_box_reference(frame, cell);
        if (pixels){
            colours = red_colours(pixels);
        }
        ret.best_name +=
            ", red " + tostr_fixed(colours.red_share * 100, 1) +
            "% magenta " + tostr_fixed(colours.magenta_share * 100, 1) +
            "% depth " + tostr_fixed(colours.magenta_depth, 0) +
            " crimson " + tostr_fixed(colours.crimson_share * 100, 1) +
            "% rose " + tostr_fixed(colours.rose_share * 100, 0) + "%";
        bool red_sphere = colours.crimson_share >= MAGENTA_TIP_MAX_CRIMSON;
        bool red_shard = colours.rose_share < ROSE_MIN_SHARE;
        bool purple = colours.magenta_share >= 0.01 && colours.magenta_hue < MAGENTA_TIP_MIN_HUE;
        if (colours.red_share >= RED_MIN_SHARE && (red_sphere || red_shard || purple)){
            ret.best_name += ", red item, not a Mysterious Shard";
            return ret;
        }
        ret.kind = best_shard->kind;
        ret.part = best_shard->part;
        return ret;
    }
    //  A bit of Mysterious Shard pink showing.
    {
        ImageViewRGB32 pixels = extract_box_reference(frame, cell);
        if (pixels){
            RedColours colours = red_colours(pixels);
            if (colours.magenta_share >= MAGENTA_TIP_MIN_SHARE &&
                colours.magenta_depth <= MAGENTA_MAX_DEPTH &&
                colours.crimson_share < MAGENTA_TIP_MAX_CRIMSON &&
                colours.magenta_hue >= MAGENTA_TIP_MIN_HUE
            ){
                ret.best_name += ", magenta tip " + tostr_fixed(colours.magenta_share * 100, 1) +
                    "% depth " + tostr_fixed(colours.magenta_depth, 0) +
                    " crimson " + tostr_fixed(colours.crimson_share * 100, 1) +
                    "% hue " + tostr_fixed(colours.magenta_hue, 0);
                return ret;
            }
        }
    }
    //  Something coloured showing: an item. Only when the wall templates
    //  aren't sure: the strike spark adds colour to plain wall cells.
    if (ret.best_wall_score < ITEM_MAX_WALL_SCORE){
        ImageViewRGB32 pixels = extract_box_reference(frame, cell);
        double share = pixels ? item_colour_share(pixels) : 0;
        if (share >= ITEM_MIN_SHARE){
            ret.best_name += ", item colour " + tostr_fixed(share * 100, 1) + "%";
            //  The corner cells of a Mysterious Shard are mostly empty, so
            //  the shard shapes don't match them. Their bit of pale rose
            //  (about 235,160,180) still shows: flag it.
            RedColours colours = red_colours(pixels);
            double pink = colours.red_share * colours.rose_share;
            if (pink >= SHARD_PINK_MIN_SHARE && colours.crimson_share < MAGENTA_TIP_MAX_CRIMSON){
                ret.best_name += ", shard pink " + tostr_fixed(pink * 100, 1) + "%";
            }
            return ret;
        }
    }
    if (best_wall != nullptr && ret.best_wall_score >= best_wall->t.threshold()){
        ret.kind = best_wall->kind;
    }
    return ret;
}



}
}
}
