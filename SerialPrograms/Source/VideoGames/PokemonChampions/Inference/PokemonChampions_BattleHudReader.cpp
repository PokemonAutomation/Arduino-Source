/*  Battle HUD Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <memory>
#include <utility>
#include <vector>
#include "Common/Cpp/Strings/StringTools.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "CommonTools/OCR/OCR_NumberReader.h"
#include "Kernels/Waterfill/Kernels_Waterfill_Session.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattleHudReader.h"
#include "PokemonChampions_SpriteMatcher.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  All the plates have the same layout. These boxes are relative to the plate.
const ImageFloatBox SPRITE_BOX(0.0541, 0.1786, 0.2432, 0.6429);
const ImageFloatBox STATUS_BOX(0.1914, 0.0060, 0.1351, 0.3571);
const ImageFloatBox HP_NUMBER_BOX(0.4392, 0.5952, 0.4617, 0.3095);

//  Where the digits after the "/" start in `HP_NUMBER_BOX`.
constexpr double MAX_HP_START = 0.612;

//  The top edge of the HP bar, above the number. It is relative to the plate too.
constexpr double HP_BAR_TOP = 0.6012;
constexpr double HP_BAR_BOTTOM = 0.6369;
constexpr double HP_BAR_LEFT = 0.3626;  //  Where the bar ends at 0%, on the row `HP_BAR_TOP`.
constexpr double HP_BAR_WIDTH = 0.5;
//  The bar is slanted: each row is this many pixels more to the left than the one above it.
constexpr double HP_BAR_SLANT = 0.4;

//  Diff (alpha) of the matching sprite is 0.157 at most. Without a match, the closest one is at least 0.25.
constexpr double MAX_SPRITE_ALPHA = 0.17;
//  Some forms have (almost) the same sprite, like Mega Latias and Mega Latios. The next closest one is 0.057 behind.
constexpr double SPRITE_ALPHA_SPREAD = 0.03;

//  Diff (alpha) of the matching icon is 0.133 at most. The other ones are at least 0.16, and 0.29 on a
//  plate without an icon.
constexpr double MAX_STATUS_ALPHA = 0.15;

//  The sum of red, green and blue of a plate is at least around 120, even behind a dialog on a dark
//  capture card. Anything darker than this is too dark to tell its color.
constexpr double MIN_PLATE_BRIGHTNESS = 60;

//  The number is only used if it agrees with the HP bar: "85/164" is 0.518, so the bar has to be between
//  0.498 and 0.538. Otherwise a digit was misread. The test images differ by 0.0135 at most.
constexpr double MAX_HP_DIFFERENCE = 0.02;

//  The white pixels of the HP number are at least this bright. The game darkens the plates behind a
//  dialog, so try the second one if the first one doesn't work.
constexpr uint32_t MIN_HP_TEXT_COLORS[] = {0xffa0a0a0, 0xff5a5a5a};


ImageViewRGB32 extract_plate(const ImageViewRGB32& screen, BattleSlot slot){
    return extract_box_reference(screen, battle_plate_box(slot));
}


enum class PlateState{
    NOT_FOUND,
    NORMAL,
    SELECTING,
};

//  The plate is purple for you and pink for the opponent. It is gray if the Pokemon fainted. Between its
//  white outline and this color, there is a dark line. While you choose what the Pokemon does, there is a
//  lime ring on the outline.
PlateState detect_plate(const ImageViewRGB32& plate, bool own){
    //  Horizontal strips without the sprite, the name and the icons.
    auto extract_strip = [&](double y, double height){
        return extract_box_reference(plate, ImageFloatBox(0.4054, y, 0.4054, height));
    };
    auto strip = [&](double y, double height){
        return image_stats(extract_strip(y, height));
    };

    const FloatPixel top_color      = own ? FloatPixel{0.27, 0.26, 0.47} : FloatPixel{0.54, 0.17, 0.29};
    const FloatPixel bottom_color   = own ? FloatPixel{0.25, 0.245, 0.505} : FloatPixel{0.62, 0.10, 0.28};
    const FloatPixel FAINTED_COLOR{0.30, 0.34, 0.36};
    const ImageStats top = strip(0.2143, 0.0298);
    const ImageStats bottom = strip(0.4524, 0.0298);
    if (top.average.sum() < MIN_PLATE_BRIGHTNESS || bottom.average.sum() < MIN_PLATE_BRIGHTNESS){
        return PlateState::NOT_FOUND;
    }

    //  The plates have a gradient. This is a bit above what the test images have on all capture cards.
    const double MAX_TOP_STDDEV = 100;
    const double MAX_BOTTOM_STDDEV = 120;
    //  A capture card with a high contrast makes the bottom of your plate almost pure blue.
    const double max_bottom_distance = own ? 0.27 : 0.17;
    const bool alive =
        is_solid(top, top_color, 0.19, MAX_TOP_STDDEV) &&
        is_solid(bottom, bottom_color, max_bottom_distance, MAX_BOTTOM_STDDEV);
    const bool fainted =
        is_solid(top, FAINTED_COLOR, 0.08, MAX_TOP_STDDEV) &&
        is_solid(bottom, FAINTED_COLOR, 0.06, MAX_BOTTOM_STDDEV);
    if (!alive && !fainted){
        return PlateState::NOT_FOUND;
    }

    //  These are thin, and capture cards can move them a little. So look for them around where they are.
    auto brightest_row = [&](double y, double height){
        const ImageViewRGB32 rows = extract_strip(y, height);
        ImageStats best;
        for (size_t row = 0; row < rows.height(); row++){
            const ImageStats current = image_stats(rows.sub_image(0, row, rows.width(), 1));
            if (row == 0 || current.average.sum() > best.average.sum()){
                best = current;
            }
        }
        return best;
    };
    const ImageStats top_outline = brightest_row(0.1310, 0.0357);
    const ImageStats top_line = strip(0.1726, 0.0119);
    const ImageStats bottom_line = strip(0.5060, 0.0119);
    const ImageStats bottom_outline = brightest_row(0.5238, 0.0357);

    const FloatPixel WHITE{0.32, 0.31, 0.37};
    if (is_solid(top_outline, WHITE, 0.08, 45) &&
        is_solid(bottom_outline, WHITE, 0.08, 45) &&
        top_outline.average.sum() > 1.5 * top_line.average.sum() &&
        bottom_outline.average.sum() > 1.5 * bottom_line.average.sum() &&
        //  The top line is also darker than the plate. The beams of a stadium can look like the rest.
        top_line.average.sum() < 0.7 * top.average.sum()
    ){
        return PlateState::NORMAL;
    }

    //  The inside of the ring is white, and it covers the dark line.
    //  Capture cards show the lime between pale (0.36, 0.46, 0.18) and saturated (0.37, 0.63, 0.00).
    //  This is in the middle, so that gray is far from it.
    const FloatPixel LIME{0.39, 0.54, 0.07};
    const ImageStats bottom_ring = strip(0.5000, 0.0119);
    if (own &&
        is_solid(strip(0.1310, 0.0179), LIME, 0.13, 125) &&
        is_solid(strip(0.5298, 0.0179), LIME, 0.13, 125) &&
        is_solid(bottom_ring, {0.33, 0.34, 0.33}, 0.05, 50) &&
        bottom_ring.average.sum() > 1.5 * bottom.average.sum()
    ){
        return PlateState::SELECTING;
    }

    return PlateState::NOT_FOUND;
}


bool is_hp_bar_color(Color color){
    const int max = std::max({color.red(), color.green(), color.blue()});
    const int min = std::min({color.red(), color.green(), color.blue()});
    //  The bar is green, orange or red. What is left is dark gray.
    return max > 90 && (max - min) * 20 > max * 9;
}

double read_hp_ratio(const ImageViewRGB32& plate){
    const size_t top = (size_t)std::lround(HP_BAR_TOP * plate.height());
    const size_t bottom = (size_t)std::lround(HP_BAR_BOTTOM * plate.height());
    const size_t width = (size_t)std::lround(HP_BAR_WIDTH * plate.width());

    std::vector<double> ends;
    for (size_t row = top; row < bottom; row++){
        const double shift = HP_BAR_SLANT * (row - top);
        const size_t begin = (size_t)std::lround(HP_BAR_LEFT * plate.width() - shift);
        const size_t end = begin + width;
        size_t x = begin;
        while (x < end && is_hp_bar_color(Color(plate.pixel(x, row)))){
            x++;
        }
        ends.emplace_back((double)(x - begin) / width);
    }
    std::sort(ends.begin(), ends.end());
    return std::min(ends[ends.size() / 2], 1.0);
}


//  Read a number that is made of these characters. `padding`: the space to leave around them for the OCR.
std::optional<int> read_hp_number(
    Logger& logger, size_t padding,
    const std::map<size_t, Kernels::Waterfill::WaterfillObject>& characters
){
    if (characters.empty()){
        return std::nullopt;
    }

    Kernels::Waterfill::WaterfillObject merged;
    for (const auto& item : characters){
        merged.merge_assume_no_overlap(item.second);
    }

    ImageRGB32 text(merged.width() + 2 * padding, merged.height() + 2 * padding);
    text.fill(0xffffffff);
    filter_by_mask(merged.packed_matrix(), text, padding, padding, COLOR_BLACK, false);
    const int number = OCR::read_number(logger, text);
    if (number < 0){
        return std::nullopt;
    }
    return number;
}

//  Read the text under the HP bar: "120/183" for you, "66%" for the opponent.
std::optional<BattleHp> read_hp_text(
    Logger& logger, const ImageViewRGB32& plate, bool own, uint32_t min_color
){
    using namespace Kernels::Waterfill;

    const ImageViewRGB32 image = extract_box_reference(plate, HP_NUMBER_BOX);
    PackedBinaryMatrix matrix = compress_rgb32_to_binary_range(image, min_color, 0xffffffff);

    //  The current HP is in big digits. The rest is in small ones, lower than the big ones. There can
    //  be bright things around the text.
    std::map<size_t, WaterfillObject> big_digits;
    std::map<size_t, WaterfillObject> small_digits;
    {
        std::unique_ptr<WaterfillSession> session = make_WaterfillSession(matrix);
        auto iter = session->make_iterator((size_t)(0.00282 * image.width() * image.height()));
        WaterfillObject object;
        while (iter->find_next(object, true)){
            const double height = (double)object.height() / image.height();
            const double top = (double)object.min_y / image.height();
            const double left = (double)object.min_x / image.width();
            if (height > 0.490 && height < 0.663 && top > 0.202 && top < 0.394){
                big_digits.emplace(object.min_x, std::move(object));
            }else if (height > 0.279 && height < 0.433 && top > 0.452 && top < 0.625 && left > MAX_HP_START){
                small_digits.emplace(object.min_x, std::move(object));
            }
        }
    }

    const size_t padding = (size_t)std::lround(0.23 * image.height());
    const std::optional<int> current = read_hp_number(logger, padding, big_digits);
    const std::optional<int> max = own ? read_hp_number(logger, padding, small_digits) : 100;
    if (!current || !max || *max == 0 || *current > *max){
        return std::nullopt;
    }
    return BattleHp{*current, *max};
}


//  The slugs of the forms that look like the sprite, from the closest one.
std::vector<std::string> read_sprite(Logger& logger, const ImageViewRGB32& screen, BattleSlot slot){
    const ImageFloatBox box = translate_to_parent(battle_plate_box(slot), SPRITE_BOX);
    ImageMatch::ImageMatchResult result = SpriteMatcher::battle().match(screen, box, 0, SPRITE_ALPHA_SPREAD);
    result.log(logger, MAX_SPRITE_ALPHA);
    result.clear_beyond_alpha(MAX_SPRITE_ALPHA);
    return matched_forms(result);
}

StatusCondition read_status(Logger& logger, const ImageViewRGB32& screen, BattleSlot slot){
    ImageMatch::ImageMatchResult result = SpriteMatcher::status_icons().match(
        screen, translate_to_parent(battle_plate_box(slot), STATUS_BOX), 0, 0
    );
    result.log(logger, MAX_STATUS_ALPHA);
    result.clear_beyond_alpha(MAX_STATUS_ALPHA);
    if (result.results.empty()){
        return StatusCondition::NONE;
    }
    return STATUS_CONDITION_SLUGS().get_enum(result.results.begin()->second);
}

}


bool is_slot_used(BattleSlot slot, BattleFormat format){
    return format != BattleFormat::SINGLES || slot == BattleSlot::OWN_LEFT || slot == BattleSlot::OPPONENT_RIGHT;
}

const std::string& battle_slot_name(BattleSlot slot){
    static const std::array<std::string, 4> NAMES{
        "Your left Pokemon",
        "Your right Pokemon",
        "Opponent's left Pokemon",
        "Opponent's right Pokemon",
    };
    return NAMES[(size_t)slot];
}


const EnumStringMap<StatusCondition>& STATUS_CONDITION_SLUGS(){
    static const EnumStringMap<StatusCondition> database{
        {StatusCondition::NONE,         ""},
        {StatusCondition::PARALYSIS,    "paralysis"},
        {StatusCondition::FREEZE,       "freeze"},
        {StatusCondition::BURN,         "burn"},
        {StatusCondition::POISON,       "poison"},
        {StatusCondition::BAD_POISON,   "bad-poison"},
        {StatusCondition::SLEEP,        "sleep"},
        {StatusCondition::FAINTED,      "fainted"},
    };
    return database;
}

std::string BattlePokemon::to_str() const{
    std::string str = slug;
    if (str.empty()){
        str = "(unknown)";
        if (!candidates.empty()){
            str += " " + StringTools::join(candidates, " or ");
        }
    }
    str += ": ";
    if (hp){
        str += std::format("{}/{} ", hp->current, hp->max);
    }
    str += std::format("({:.0f}%)", hp_ratio * 100);
    if (status != StatusCondition::NONE){
        str += ", " + STATUS_CONDITION_SLUGS().get_string(status);
    }
    return str;
}


ImageFloatBox battle_plate_box(BattleSlot slot){
    static const std::array<ImageFloatBox, 4> BOXES{{
        {0.0125, 0.8306, 0.23125, 0.1556},
        {0.21875, 0.8306, 0.23125, 0.1556},
        {0.55625, 0.0139, 0.23125, 0.1556},
        {0.7625, 0.0139, 0.23125, 0.1556},
    }};
    return BOXES[(size_t)slot];
}

bool detect_battle_plate(const ImageViewRGB32& screen, BattleSlot slot){
    if (!screen){
        return false;
    }
    return detect_plate(extract_plate(screen, slot), is_own_slot(slot)) != PlateState::NOT_FOUND;
}

bool detect_battle_menu(const ImageViewRGB32& screen){
    if (!screen){
        return false;
    }
    return detect_plate(extract_plate(screen, BattleSlot::OWN_LEFT), true) == PlateState::SELECTING ||
        detect_plate(extract_plate(screen, BattleSlot::OWN_RIGHT), true) == PlateState::SELECTING;
}

std::optional<double> read_battle_hp_ratio(const ImageViewRGB32& screen, BattleSlot slot){
    if (!screen){
        return std::nullopt;
    }
    const ImageViewRGB32 plate = extract_plate(screen, slot);
    if (detect_plate(plate, is_own_slot(slot)) == PlateState::NOT_FOUND){
        return std::nullopt;
    }
    return read_hp_ratio(plate);
}

std::optional<BattlePokemon> read_battle_pokemon(
    Logger& logger,
    const ImageViewRGB32& screen, BattleSlot slot
){
    if (!screen){
        return std::nullopt;
    }
    const bool own = is_own_slot(slot);
    const ImageViewRGB32 plate = extract_plate(screen, slot);
    if (detect_plate(plate, own) == PlateState::NOT_FOUND){
        return std::nullopt;
    }

    BattlePokemon pokemon;
    pokemon.status = read_status(logger, screen, slot);
    pokemon.candidates = read_sprite(logger, screen, slot);
    if (pokemon.candidates.size() == 1){
        pokemon.slug = pokemon.candidates[0];
    }

    //  The number is exact, but it can be misread. So it has to agree with the bar.
    pokemon.hp_ratio = read_hp_ratio(plate);
    for (uint32_t min_color : MIN_HP_TEXT_COLORS){
        const std::optional<BattleHp> hp = read_hp_text(logger, plate, own, min_color);
        if (!hp){
            continue;
        }
        const double ratio = (double)hp->current / hp->max;
        if (std::abs(ratio - pokemon.hp_ratio) <= MAX_HP_DIFFERENCE){
            pokemon.hp = hp;
            pokemon.hp_ratio = ratio;
            break;
        }
        logger.log(
            std::format("The HP number ({}/{}) doesn't agree with the HP bar ({:.3f}).", hp->current, hp->max, pokemon.hp_ratio),
            LogLevel::Warning
        );
    }
    if (!pokemon.hp){
        logger.log("Unable to read the HP number.", LogLevel::Warning);
        //  A gray background can have the colors of the plate of a Pokemon that fainted.
        if (pokemon.hp_ratio == 0 && pokemon.slug.empty() && pokemon.status != StatusCondition::FAINTED){
            logger.log(battle_slot_name(slot) + ": There is nothing on this plate.", LogLevel::Warning);
            return std::nullopt;
        }
    }

    //  The icon only shows up a moment after the HP bar is empty.
    if (pokemon.hp && pokemon.hp->current == 0){
        pokemon.status = StatusCondition::FAINTED;
    }

    logger.log(battle_slot_name(slot) + ": " + pokemon.to_str());
    return pokemon;
}


BattleHud read_battle_hud(Logger& logger, const ImageViewRGB32& screen, BattleFormat format){
    BattleHud hud;
    for (BattleSlot slot : ALL_BATTLE_SLOTS){
        if (is_slot_used(slot, format)){
            hud[slot] = read_battle_pokemon(logger, screen, slot);
        }
    }
    return hud;
}

void make_battle_hud_overlays(VideoOverlaySet& items, BattleFormat format){
    for (BattleSlot slot : ALL_BATTLE_SLOTS){
        if (is_slot_used(slot, format)){
            items.add(is_own_slot(slot) ? COLOR_BLUE : COLOR_RED, battle_plate_box(slot));
        }
    }
}



class Test_BattlePlateDetector : public ImageUnitTest{
public:
    //  `plates`: is there a plate in each slot?
    Test_BattlePlateDetector(const std::string& image, std::array<bool, 4> plates, bool menu)
        : ImageUnitTest("PokemonChampions::BattlePlateDetector - " + image, {image})
        , m_plates(plates)
        , m_menu(menu)
    {}

private:
    UnitTestResult run_on_images(
        Logger&, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        for (BattleSlot slot : ALL_BATTLE_SLOTS){
            const bool expected = m_plates[(size_t)slot];
            if (detect_battle_plate(images[0], slot) != expected){
                return battle_slot_name(slot) + (expected ? ": The plate isn't detected." : ": There is no plate.");
            }
        }
        if (detect_battle_menu(images[0]) != m_menu){
            return m_menu ? "The menu isn't detected." : "There is no menu.";
        }
        return true;
    }

    const std::array<bool, 4> m_plates;
    const bool m_menu;
};

class Test_BattleHudReader : public ImageUnitTest{
public:
    //  `expected`: `BattlePokemon::to_str()` of each slot. Empty if its plate isn't on the screen.
    Test_BattleHudReader(const std::string& image, std::array<std::string, 4> expected)
        : ImageUnitTest("PokemonChampions::BattleHudReader - " + image, {image})
        , m_expected(std::move(expected))
    {
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        const BattleHud hud = read_battle_hud(logger, images[0]);
        for (BattleSlot slot : ALL_BATTLE_SLOTS){
            const std::string received = hud[slot] ? hud[slot]->to_str() : "";
            const std::string& expected = m_expected[(size_t)slot];
            if (received != expected){
                return battle_slot_name(slot) + ": expected \"" + expected + "\", received \"" + received + "\"";
            }
        }
        return true;
    }

    std::array<std::string, 4> m_expected;
};

void add_tests_BattleHudReader(UnitTestDatabase& database){
    auto add = [&](const std::string& image, std::array<bool, 4> plates, bool menu){
        database.add<Test_BattlePlateDetector>("PokemonChampions/" + image, plates, menu);
    };
    add("Battle/Doubles_1.png", {true, true, true, true}, true);
    add("Battle/Doubles_2.png", {true, true, true, true}, false);
    add("Battle/Doubles_3.png", {false, true, false, false}, false);
    add("Battle/Doubles_4.png", {true, true, true, true}, true);
    add("Battle/Doubles_5.png", {false, true, false, true}, false);
    add("Battle/Doubles_6.png", {false, true, false, false}, false);
    add("Battle/Doubles_7.png", {true, true, true, true}, true);
    add("Battle/Doubles_8.png", {true, true, true, true}, true);
    add("Battle/Doubles_9.png", {false, false, false, false}, false);
    add("Battle/Doubles_10.png", {true, true, true, true}, true);
    //  The background of a Mega Evolution has the colors of a plate.
    add("Battle/Doubles_11.png", {false, false, false, false}, false);
    add("Battle/Doubles_12.png", {true, true, true, true}, true);
    add("Battle/Doubles_13.png", {true, true, true, true}, true);
    add("Battle/Doubles_14.png", {true, true, true, true}, true);
    //  Only one Pokemon is left on each side.
    add("Battle/Doubles_15.png", {false, true, true, false}, true);
    add("Battle/Doubles_16.png", {true, true, true, true}, true);
    add("Battle/Doubles_17.png", {true, true, true, true}, true);
    add("Battle/Doubles_18.png", {false, false, true, true}, false);
    add("Battle/Singles_1.png", {true, false, false, true}, true);
    add("Battle/Singles_2.png", {true, false, false, true}, true);
    add("Battle/Singles_3.png", {true, false, false, true}, true);
    add("Battle/Singles_4.png", {false, false, false, true}, false);
    add("Battle/Singles_5.png", {true, false, false, true}, true);
    add("Battle/Singles_6.png", {true, false, false, true}, true);
    add("Battle/Singles_7.png", {true, false, false, false}, false);
    add("Battle/Singles_9.png", {false, false, false, true}, false);
    add("Battle/Singles_10.png", {false, false, false, true}, false);
    add("Battle/Singles_11.png", {false, false, false, true}, false);
    add("Battle/Singles_12.png", {true, false, false, true}, true);
    add("Battle/Singles_13.png", {true, false, false, true}, true);
    add("Battle/Singles_14.png", {true, false, false, true}, true);
    add("Battle/Singles_15.png", {true, false, false, true}, true);
    add("Battle/Singles_16.png", {true, false, false, true}, true);
    add("Battle/Singles_17.png", {true, false, false, true}, true);
    //  The list of the Pokemon has no plates.
    add("Battle/OptionalSwitch_3.png", {false, false, false, false}, false);
    add("Battle/RequiredSwitch_6.png", {false, false, false, false}, false);
    //  The plates are dark behind the dialog to forfeit.
    add("Battle/Dialog_English_1.png", {true, false, false, true}, true);
    add("Battle/Text_English_3.png", {true, false, false, false}, false);
    add("Battle/Popup_English_2.png", {false, false, false, true}, false);
    add("TeamPreviewReader/RankedDoubles_1.png", {false, false, false, false}, false);
    add("TeamPreviewReader/RankedSingles_1.png", {false, false, false, false}, false);

    auto add_hud = [&](const std::string& image, std::array<std::string, 4> expected){
        database.add<Test_BattleHudReader>("PokemonChampions/Battle/" + image, std::move(expected));
    };
    add_hud("Doubles_1.png", {
        "ninetales-alola: 158/158 (100%)", "basculegion-male: 197/197 (100%)",
        "metagross-mega: 100/100 (100%)", "whimsicott: 100/100 (100%)",
    });
    add_hud("Doubles_2.png", {
        "staraptor-mega: 85/164 (52%)", "ninetales-alola: 26/158 (16%), sleep",
        "ditto: 100/100 (100%)", "gengar: 100/100 (100%)",
    });
    add_hud("Doubles_3.png", {"", "heatran: 0/198 (0%), fainted", "", ""});
    add_hud("Doubles_4.png", {
        "staraptor: 164/164 (100%)", "ninetales-alola: 158/158 (100%)",
        "kangaskhan: 100/100 (100%)", "gengar: 100/100 (100%)",
    });
    //  Basculegion just fainted: the icon isn't there yet.
    add_hud("Doubles_5.png", {
        "", "basculegion-male: 0/197 (0%), fainted", "", "indeedee-female: 13/100 (13%)",
    });
    add_hud("Doubles_6.png", {"", "regidrago: 86/277 (31%)", "", ""});
    //  The Mega forms of Tatsugiri have the same sprite.
    add_hud("Doubles_7.png", {
        "farigiraf: 90/227 (40%)", "heatran: 64/198 (32%)",
        "(unknown) tatsugiri-curly-mega or tatsugiri-droopy-mega or tatsugiri-stretchy-mega: 100/100 (100%)",
        "gengar: 11/100 (11%)",
    });
    add_hud("Doubles_8.png", {
        "ninetales-alola: 158/158 (100%)", "basculegion-male: 1/197 (1%)",
        "sneasler: 100/100 (100%)", "indeedee-female: 71/100 (71%)",
    });
    add_hud("Doubles_10.png", {
        "basculegion-male: 197/197 (100%)", "regidrago: 113/277 (41%)",
        "archaludon: 100/100 (100%)", "pelipper: 51/100 (51%)",
    });
    add_hud("Doubles_12.png", {
        "farigiraf: 153/227 (67%)", "staraptor-mega: 38/164 (23%), paralysis",
        "jolteon: 52/100 (52%), burn", "sceptile: 100/100 (100%)",
    });
    add_hud("Doubles_13.png", {
        "basculegion-male: 197/197 (100%)", "regidrago: 99/277 (36%)",
        "pelipper: 1/100 (1%)", "golisopod-mega: 100/100 (100%)",
    });
    add_hud("Doubles_14.png", {
        "farigiraf: 63/227 (28%)", "staraptor-mega: 164/164 (100%)",
        "rillaboom: 46/100 (46%)", "primarina: 49/100 (49%)",
    });
    add_hud("Doubles_15.png", {
        "", "staraptor-mega: 11/164 (7%)", "ninetales-alola: 64/100 (64%)", "",
    });
    add_hud("Doubles_16.png", {
        "staraptor-mega: 164/164 (100%)", "regidrago: 41/277 (15%)",
        "meowscarada: 100/100 (100%)", "whimsicott: 63/100 (63%)",
    });
    add_hud("Doubles_17.png", {
        "farigiraf: 107/227 (47%)", "staraptor: 13/164 (8%)",
        "absol-mega-z: 100/100 (100%)", "sneasler: 100/100 (100%)",
    });
    add_hud("Doubles_18.png", {
        "", "", "floette-eternal-flower-mega: 57/100 (57%)", "rillaboom: 6/100 (6%)",
    });
    add_hud("Singles_1.png", {
        "heatran: 198/198 (100%)", "", "", "ninetales-alola: 100/100 (100%)",
    });
    add_hud("Singles_2.png", {
        "heatran: 36/198 (18%)", "", "", "ampharos-mega: 42/100 (42%)",
    });
    add_hud("Singles_3.png", {
        "gallade: 169/169 (100%)", "", "", "ampharos-mega: 15/100 (15%)",
    });
    add_hud("Singles_4.png", {
        "", "", "", "ceruledge: 0/100 (0%), fainted",
    });
    add_hud("Singles_5.png", {
        "heatran: 131/198 (66%)", "", "", "salamence: 63/100 (63%)",
    });
    add_hud("Singles_6.png", {
        "empoleon: 133/191 (70%)", "", "", "indeedee-male: 28/100 (28%)",
    });
    add_hud("Singles_7.png", {"gliscor: 168/182 (92%)", "", "", ""});
    add_hud("Singles_9.png", {"", "", "", "slowking-galar: 36/100 (36%)"});
    //  The HP is about to go down.
    add_hud("Singles_10.png", {"", "", "", "slowking-galar: 69/100 (69%)"});
    add_hud("Singles_11.png", {"", "", "", "slowking-galar: 15/100 (15%)"});
    add_hud("Singles_12.png", {
        "gallade: 149/169 (88%)", "", "", "hippowdon: 32/100 (32%)",
    });
    add_hud("Singles_13.png", {
        "gallade: 159/169 (94%), bad-poison", "", "", "gliscor: 47/100 (47%), bad-poison",
    });
    add_hud("Singles_14.png", {
        "golisopod-mega: 54/181 (30%), burn", "", "", "gengar-mega: 50/100 (50%)",
    });
    add_hud("Singles_15.png", {
        "heatran: 182/198 (92%), freeze", "", "", "goodra-hisui: 88/100 (88%)",
    });
    add_hud("Singles_16.png", {
        "gallade: 159/169 (94%)", "", "", "lucario-mega-z: 9/100 (9%)",
    });
    add_hud("Singles_17.png", {
        "golisopod: 181/181 (100%)", "", "", "squawkabilly-blue-plumage: 100/100 (100%)",
    });
    //  The plates are dark behind the dialog to forfeit. The sprite of the opponent can't be read.
    add_hud("Dialog_English_1.png", {
        "golisopod-mega: 181/181 (100%)", "", "", "(unknown): 100/100 (100%)",
    });
    add_hud("Text_English_3.png", {"heatran: 0/198 (0%), fainted", "", "", ""});
    add_hud("Text_English_14.png", {"", "", "", "archaludon: 1/100 (1%)"});
    add_hud("Text_English_15.png", {"", "", "", "heatran-mega: 68/100 (68%)"});
    add_hud("Text_English_16.png", {"latios: 0/155 (0%), fainted", "", "", ""});
    add_hud("Text_English_17.png", {"heatran: 182/198 (92%), freeze", "", "", ""});
    add_hud("Popup_English_2.png", {"", "", "", "ceruledge: 19/100 (19%)"});
}


}
}
}
