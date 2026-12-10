/*  Underground Templates
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Screen reading for the Grand Underground digging minigame, used by the
 *  Mysterious Shard Farmer.
 *
 *  The cell templates live in Resources/PokemonBDSP/Underground/ and were
 *  cropped from a 1280x720 capture, so every frame is scaled to 720 lines
 *  before matching with normalized cross-correlation (TM_CCOEFF_NORMED).
 *
 *  Unlike a whole-screen search, a cell is read only where it is: the 13x10
 *  wall has a fixed position on screen, and a cell is called a shard only when
 *  a shard template beats every wall and hole template there.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_UndergroundTemplates_H
#define PokemonAutomation_PokemonBDSP_UndergroundTemplates_H

#include <string>
#include <vector>
#include <opencv2/core/mat.hpp>
#include "Common/Cpp/Color.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"

namespace PokemonAutomation{
    class VideoOverlaySet;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Height of the capture the underground templates were cropped from.
const size_t UNDERGROUND_TEMPLATE_HEIGHT = 720;

constexpr int DIG_COLUMNS = 13;
constexpr int DIG_ROWS = 10;

//  Wall geometry on a 1280x720 frame, measured from a gridded screenshot.
constexpr double DIG_WALL_LEFT = 172.5;
constexpr double DIG_WALL_TOP = 85.0;
constexpr double DIG_CELL_SIZE = 60.5;

//  A cell as a fraction of the screen.
ImageFloatBox dig_cell_box(int col, int row);


class UndergroundTemplate{
public:
    //  name: file name without ".png" under Resources/PokemonBDSP/Underground/.
    //  grey: match in greyscale. Otherwise all three colour channels are matched.
    UndergroundTemplate(const std::string& name, bool grey, double threshold);

    const std::string& name() const{ return m_name; }
    double threshold() const{ return m_threshold; }

    //  Best match score inside "area" (the whole frame by default),
    //  -1 if it can't be measured.
    double score(const ImageViewRGB32& frame, const ImageFloatBox& area = {0, 0, 1, 1}) const;
    bool matches(const ImageViewRGB32& frame, const ImageFloatBox& area = {0, 0, 1, 1}) const{
        return score(frame, area) >= m_threshold;
    }

private:
    std::string m_name;
    bool m_grey;
    double m_threshold;
    cv::Mat m_template;
};


enum class DigCellKind{
    ROCK,       //  3 hits
    STONE,      //  2 hits
    SOIL,       //  1 hit
    HOLE,       //  Dug out, nothing there.
    SHARD_L,    //  Part of a Mysterious Shard L (part 1-9 in reading order).
    SHARD_S,    //  Part of a Mysterious Shard S (part 1-4 in reading order).
    UNKNOWN,    //  Something else: another item, bedrock, or nothing matched.
};
const char* dig_cell_kind_name(DigCellKind kind);

struct DigCellReading{
    DigCellKind kind = DigCellKind::UNKNOWN;
    int part = 0;               //  For shards.
    std::string best_name;
    double best_score = -1;
    double best_wall_score = -1;    //  Best rock/stone/soil/hole score.
    double best_shard_score = -1;

    bool is_wall() const{
        return kind == DigCellKind::ROCK || kind == DigCellKind::STONE || kind == DigCellKind::SOIL;
    }
    size_t hits() const{
        switch (kind){
        case DigCellKind::ROCK:  return 3;
        case DigCellKind::STONE: return 2;
        case DigCellKind::SOIL:  return 1;
        default: return 0;
        }
    }
    std::string to_str() const;
};


//  The Underground minimap in the top-left corner (north-up).
//  Coordinates are pixels of the map scaled to MINIMAP_WIDTH x MINIMAP_HEIGHT.
constexpr int MINIMAP_WIDTH = 275;
constexpr int MINIMAP_HEIGHT = 216;
ImageFloatBox minimap_box();
//  The minimap scrolls so the player's marker stays here.
constexpr int MINIMAP_PLAYER_X = 139;
constexpr int MINIMAP_PLAYER_Y = 108;
//  Walking speed on the minimap, in map pixels per second, measured from
//  the author's walked routes (about 3.2 up, 3.7 across). The faster one is used so
//  that timed walks stop short rather than overshoot.
constexpr double MINIMAP_PIXELS_PER_SECOND = 3.7;

struct MinimapPoint{
    int x = 0;
    int y = 0;
};

struct MinimapReading{
    bool player_found = false;
    MinimapPoint player;                    //  Pink ring with a white centre.
    std::vector<MinimapPoint> dig_spots;    //  Yellow diamonds, minus skipped ones.

    bool has_route = false;
    MinimapPoint target;        //  Nearest reachable dig spot along the tunnels.
    MinimapPoint waypoint;      //  A point a few pixels along the route.
    int route_length = 0;       //  In map pixels.
    //  How far the route runs in a straight line from the player before it
    //  turns, so a whole straight stretch can be walked in one go.
    MinimapPoint leg_end;
    int leg_length = 0;         //  In map pixels.

    std::string to_str() const;
};

//  skip: dig spots to ignore (already tried this trip).
//  prefer: the spot we were heading to. It stays the target whenever it's
//  visible and reachable, so the route doesn't flip between two spots.
MinimapReading read_minimap(
    const ImageViewRGB32& frame, const std::vector<MinimapPoint>& skip,
    const MinimapPoint* prefer = nullptr
);


//  The sparkle an R ping leaves on a diggable wall, in the game view.
//  x and y are fractions of the screen.
struct PingReading{
    bool found = false;
    double x = 0;
    double y = 0;
    int area = 0;       //  Bright pixels on a 1280x720 frame.
    std::string to_str() const;
};
PingReading find_ping(const ImageViewRGB32& frame);

//  How far the game view scrolled between two frames, as fractions of the
//  screen (positive: the scenery moved right/down). The camera follows the
//  player, so this tracks a spot on the wall after its sparkle fades.
//  Returns false if the frames can't be matched.
bool measure_scroll(const ImageViewRGB32& before, const ImageViewRGB32& after, double& dx, double& dy);

//  Where the player stands in the game view (the camera follows the player).
constexpr double PLAYER_SCREEN_X = 0.497;
constexpr double PLAYER_SCREEN_Y = 0.48;


//  The whole set, loaded once.
class UndergroundTemplates{
public:
    static const UndergroundTemplates& instance();

    //  The tool panel on the right of the dig screen.
    bool is_dig_screen(const ImageViewRGB32& frame) const;

    //  A white text box along the bottom: "Everything was dug up!",
    //  "The wall collapsed...", item messages, and so on.
    static ImageFloatBox dialog_box();
    static ImageFloatBox dialog_text_box();
    static bool is_dialog_shown(const ImageViewRGB32& frame);

    DigCellReading read_cell(const ImageViewRGB32& frame, int col, int row) const;

    //  Minimum lead a shard template needs over every wall/hole template.
    static constexpr double SHARD_MARGIN = 0.03;

private:
    UndergroundTemplates();

    struct Entry{
        DigCellKind kind;
        int part;
        UndergroundTemplate t;
    };

    UndergroundTemplate m_tool_panel;
    std::vector<Entry> m_cells;
};



}
}
}
#endif
