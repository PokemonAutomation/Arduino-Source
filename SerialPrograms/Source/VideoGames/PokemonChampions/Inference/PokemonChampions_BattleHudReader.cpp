/*  Battle HUD Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <string_view>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/ImageMatch/ExactImageDictionaryMatcher.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "CommonTools/OCR/OCR_NumberReader.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "CommonTools/OCR/OCR_StringNormalization.h"
#include "CommonTools/OCR/OCR_TextMatcher.h"
#include "CommonTools/Resources/SpriteDatabase.h"
#include "Kernels/Waterfill/Kernels_Waterfill_Session.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattleHudReader.h"
#include "PokemonChampions_BattleTextReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  All the plates have the same layout. Everything below is in pixels from the top left of the
//  plate, on a 1920x1080 screen.
constexpr size_t PLATE_WIDTH = 444;
constexpr size_t PLATE_HEIGHT = 168;

const ImagePixelBox SPRITE_BOX(24, 30, 24 + 108, 30 + 108);
const ImagePixelBox STATUS_BOX(85, 1, 85 + 60, 1 + 60);
const ImagePixelBox NAME_BOX(136, 38, 364, 76);
const ImagePixelBox GENDER_BOX(371, 44, 371 + 24, 44 + 24);
const ImagePixelBox HP_NUMBER_BOX(195, 100, 400, 152);

//  Where the digits after the "/" start in `HP_NUMBER_BOX`.
constexpr size_t MAX_HP_START = 126;

//  The top edge of the HP bar, above the number. The bar is slanted: each row is a bit more to the
//  left than the one above it.
constexpr size_t HP_BAR_TOP = 101;
constexpr size_t HP_BAR_BOTTOM = 107;
constexpr double HP_BAR_LEFT = 161;     //  Where the bar ends at 0%, on the row `HP_BAR_TOP`.
constexpr double HP_BAR_WIDTH = 222;
constexpr double HP_BAR_SLANT = 0.4;

//  Diff (alpha) of the matching sprite is around 0.1.
constexpr double MAX_SPRITE_ALPHA = 0.25;
constexpr double SPRITE_ALPHA_SPREAD = 0.03;
//  The same, before trying the offsets.
constexpr double SHORTLIST_ALPHA_SPREAD = 0.10;
constexpr double MAX_STATUS_ALPHA = 0.20;

//  The sum of red, green and blue of a plate is at least around 120, even behind a dialog on a dark
//  capture card. Anything darker than this is too dark to tell its color.
constexpr double MIN_PLATE_BRIGHTNESS = 60;

//  How far the HP bar can be from the number below it.
constexpr double MAX_HP_DIFFERENCE = 0.06;

//  The white pixels of the HP number are at least this bright. The game darkens the plates behind a
//  dialog, so try the second one if the first one doesn't work.
constexpr uint32_t MIN_HP_TEXT_COLORS[] = {0xffa0a0a0, 0xff5a5a5a};

//  Shiny sprites are in the sprite sheets under the form slug followed by this.
constexpr std::string_view SHINY_SUFFIX = "-shiny";


class BattleSpriteMatcher : public ImageMatch::ExactImageDictionaryMatcher{
public:
    BattleSpriteMatcher()
        : ExactImageDictionaryMatcher({1, 256})
    {
        add_sheet("PokemonChampions/MenuSprites.png", "PokemonChampions/MenuSprites.json");
        add_sheet("PokemonChampions/MegaSprites.png", "PokemonChampions/MegaSprites.json");
    }

    static const BattleSpriteMatcher& instance(){
        static const BattleSpriteMatcher matcher;
        return matcher;
    }

private:
    void add_sheet(const char* image_path, const char* json_path){
        const SpriteDatabase sprites(image_path, json_path);
        for (const auto& item : sprites){
            add(item.first, item.second.sprite.copy());
        }
    }
};

class StatusIconMatcher : public ImageMatch::ExactImageDictionaryMatcher{
public:
    StatusIconMatcher()
        : ExactImageDictionaryMatcher({1, 256})
    {
        const SpriteDatabase sprites("PokemonChampions/StatusIcons.png", "PokemonChampions/StatusIcons.json");
        for (const auto& item : sprites){
            add(item.first, item.second.sprite.copy());
        }
    }

    static const StatusIconMatcher& instance(){
        static const StatusIconMatcher matcher;
        return matcher;
    }
};


const std::map<StatusCondition, std::string>& status_condition_slugs(){
    static const std::map<StatusCondition, std::string> SLUGS{
        {StatusCondition::NONE,         ""},
        {StatusCondition::PARALYSIS,    "paralysis"},
        {StatusCondition::FREEZE,       "freeze"},
        {StatusCondition::BURN,         "burn"},
        {StatusCondition::POISON,       "poison"},
        {StatusCondition::BAD_POISON,   "bad-poison"},
        {StatusCondition::SLEEP,        "sleep"},
        {StatusCondition::FAINTED,      "fainted"},
    };
    return SLUGS;
}

StatusCondition parse_status_condition(const std::string& slug){
    for (const auto& item : status_condition_slugs()){
        if (item.second == slug){
            return item.first;
        }
    }
    throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Unknown status condition: " + slug);
}


ImageFloatBox box_in_plate(BattleSlot slot, const ImagePixelBox& box){
    const ImageFloatBox plate = battle_plate_box(slot);
    return ImageFloatBox(
        plate.x + box.min_x / 1920., plate.y + box.min_y / 1080.,
        box.width() / 1920., box.height() / 1080.
    );
}

ImageRGB32 extract_plate(const ImageViewRGB32& screen, BattleSlot slot){
    return extract_box_reference(screen, battle_plate_box(slot)).scale_to(PLATE_WIDTH, PLATE_HEIGHT);
}


enum class PlateState{
    NOT_FOUND,
    NORMAL,
    SELECTING,
};

//  The plate is purple for you and pink for the opponent. It is gray if the Pokemon fainted. Between its white outline and this color,
//  there is a dark line. While you choose what the Pokemon does, there is a lime ring on the outline.
PlateState detect_plate(const ImageRGB32& plate, bool own){
    //  Horizontal strips without the sprite, the name and the icons.
    auto strip = [&](size_t top, size_t bottom){
        return image_stats(extract_box_reference(plate, ImagePixelBox(180, top, 360, bottom)));
    };

    const FloatPixel top_color      = own ? FloatPixel{0.27, 0.26, 0.47} : FloatPixel{0.54, 0.17, 0.29};
    const FloatPixel bottom_color   = own ? FloatPixel{0.25, 0.245, 0.505} : FloatPixel{0.62, 0.10, 0.28};
    const FloatPixel FAINTED_COLOR{0.30, 0.34, 0.36};
    const ImageStats top = strip(36, 41);
    const ImageStats bottom = strip(76, 81);
    if (top.average.sum() < MIN_PLATE_BRIGHTNESS || bottom.average.sum() < MIN_PLATE_BRIGHTNESS){
        return PlateState::NOT_FOUND;
    }

    //  A capture card with a high contrast makes the bottom of your plate almost pure blue.
    const double max_bottom_distance = own ? 0.3 : 0.2;
    const bool alive = is_solid(top, top_color, 0.2, 150) && is_solid(bottom, bottom_color, max_bottom_distance, 150);
    const bool fainted = is_solid(top, FAINTED_COLOR, 0.08, 150) && is_solid(bottom, FAINTED_COLOR, 0.08, 150);
    if (!alive && !fainted){
        return PlateState::NOT_FOUND;
    }

    //  These are thin, and capture cards can move them a little. So look for them around where they are.
    auto brightest_row = [&](size_t top, size_t bottom){
        ImageStats best = strip(top, top + 1);
        for (size_t row = top + 1; row < bottom; row++){
            ImageStats current = strip(row, row + 1);
            if (current.average.sum() > best.average.sum()){
                best = current;
            }
        }
        return best;
    };
    const ImageStats top_outline = brightest_row(22, 28);
    const ImageStats top_line = strip(29, 31);
    const ImageStats bottom_line = strip(85, 87);
    const ImageStats bottom_outline = brightest_row(88, 94);

    const FloatPixel WHITE{0.32, 0.31, 0.37};
    if (is_solid(top_outline, WHITE, 0.1, 100) &&
        is_solid(bottom_outline, WHITE, 0.1, 100) &&
        top_outline.average.sum() > 1.5 * top_line.average.sum() &&
        bottom_outline.average.sum() > 1.5 * bottom_line.average.sum()
    ){
        return PlateState::NORMAL;
    }

    //  The inside of the ring is white, and it covers the dark line.
    //  Capture cards show the lime between pale (0.36, 0.46, 0.18) and saturated (0.37, 0.63, 0.00).
    //  This is in the middle, so that gray is far from it.
    const FloatPixel LIME{0.39, 0.54, 0.07};
    const ImageStats bottom_ring = strip(84, 86);
    if (own &&
        is_solid(strip(22, 25), LIME, 0.20, 150) &&
        is_solid(strip(89, 92), LIME, 0.20, 150) &&
        is_solid(bottom_ring, {0.33, 0.34, 0.33}, 0.1, 100) &&
        bottom_ring.average.sum() > 1.3 * bottom.average.sum()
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

double read_hp_ratio(const ImageRGB32& plate){
    std::vector<double> ends;
    for (size_t row = HP_BAR_TOP; row < HP_BAR_BOTTOM; row++){
        const double shift = HP_BAR_SLANT * (row - HP_BAR_TOP);
        const size_t begin = (size_t)std::lround(HP_BAR_LEFT - shift);
        const size_t end = begin + (size_t)HP_BAR_WIDTH;
        size_t x = begin;
        while (x < begin + 4 && !is_hp_bar_color(Color(plate.pixel(x, row)))){
            x++;    //  The left edge isn't always exactly there.
        }
        if (x == begin + 4){
            ends.emplace_back(0);
            continue;
        }
        while (x < end && is_hp_bar_color(Color(plate.pixel(x, row)))){
            x++;
        }
        ends.emplace_back((x - begin) / HP_BAR_WIDTH);
    }
    std::sort(ends.begin(), ends.end());
    return std::min(ends[ends.size() / 2], 1.0);
}


//  Read a number that is made of these characters of the image.
int read_hp_number(
    Logger& logger,
    const ImageViewRGB32& image,
    const std::map<size_t, Kernels::Waterfill::WaterfillObject>& characters
){
    if (characters.empty()){
        return -1;
    }

    size_t min_x = image.width();
    size_t max_x = 0;
    size_t min_y = image.height();
    size_t max_y = 0;
    for (const auto& item : characters){
        const Kernels::Waterfill::WaterfillObject& object = item.second;
        min_x = std::min(min_x, object.min_x);
        max_x = std::max(max_x, object.max_x);
        min_y = std::min(min_y, object.min_y);
        max_y = std::max(max_y, object.max_y);
    }

    const size_t PADDING = 12;
    ImageRGB32 text(max_x - min_x + 2 * PADDING, max_y - min_y + 2 * PADDING);
    text.fill(0xffffffff);
    for (const auto& item : characters){
        const Kernels::Waterfill::WaterfillObject& object = item.second;
        const PackedBinaryMatrix matrix(object.packed_matrix());
        for (size_t y = 0; y < matrix.height(); y++){
            for (size_t x = 0; x < matrix.width(); x++){
                if (matrix.get(x, y)){
                    text.pixel(object.min_x - min_x + x + PADDING, object.min_y - min_y + y + PADDING) = 0xff000000;
                }
            }
        }
    }
    return OCR::read_number(logger, text);
}

//  Read the text under the HP bar: "120/183" for you, "66%" for the opponent.
void read_hp_text(
    Logger& logger, const ImageRGB32& plate, bool own, uint32_t min_color,
    int& hp, int& max_hp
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
        auto iter = session->make_iterator(30);
        WaterfillObject object;
        while (iter->find_next(object, true)){
            const size_t height = object.height();
            if (height >= 26 && height <= 34 && object.min_y >= 11 && object.min_y <= 20){
                big_digits.emplace(object.min_x, std::move(object));
            }else if (
                height >= 15 && height <= 22 && object.min_y >= 24 && object.min_y <= 32 &&
                object.min_x >= MAX_HP_START
            ){
                small_digits.emplace(object.min_x, std::move(object));
            }
        }
    }

    hp = read_hp_number(logger, image, big_digits);
    if (!own){
        max_hp = 100;
        return;
    }
    max_hp = read_hp_number(logger, image, small_digits);
}


//  The sprites of Mega Latias and Mega Latios are the same. But their genders aren't.
enum class Gender{
    NONE,
    MALE,
    FEMALE,
};
Gender read_gender(const ImageRGB32& plate){
    const FloatPixel color = image_average(extract_box_reference(plate, GENDER_BOX));
    if (color.r > color.b + 40){
        return Gender::FEMALE;
    }
    if (color.b > color.r + 90){
        return Gender::MALE;
    }
    return Gender::NONE;
}

void read_sprite(
    Logger& logger,
    const ImageViewRGB32& screen, const ImageRGB32& plate, BattleSlot slot,
    BattlePokemon& pokemon
){
    const BattleSpriteMatcher& matcher = BattleSpriteMatcher::instance();
    const ImageFloatBox box = box_in_plate(slot, SPRITE_BOX);

    //  Trying every offset for every sprite is slow. So only do it for the closest ones.
    std::vector<std::string> closest;
    for (const auto& item : matcher.match(screen, box, 0, SHORTLIST_ALPHA_SPREAD).results){
        closest.emplace_back(item.second);
    }
    ImageMatch::ImageMatchResult result = matcher.subset_match(closest, screen, box, 1, SPRITE_ALPHA_SPREAD);
    result.log(logger, MAX_SPRITE_ALPHA);
    result.clear_beyond_alpha(MAX_SPRITE_ALPHA);

    //  The normal and shiny sprites of a form can both be close: they count as one.
    for (const auto& item : result.results){
        std::string slug = item.second;
        if (slug.ends_with(SHINY_SUFFIX)){
            slug.resize(slug.size() - SHINY_SUFFIX.size());
        }
        if (std::find(pokemon.candidates.begin(), pokemon.candidates.end(), slug) == pokemon.candidates.end()){
            pokemon.candidates.emplace_back(std::move(slug));
        }
    }

    const std::vector<std::string> MEGA_LATIS{"latias-mega", "latios-mega"};
    if (std::is_permutation(
        pokemon.candidates.begin(), pokemon.candidates.end(),
        MEGA_LATIS.begin(), MEGA_LATIS.end()
    )){
        switch (read_gender(plate)){
        case Gender::FEMALE:
            pokemon.candidates = {MEGA_LATIS[0]};
            break;
        case Gender::MALE:
            pokemon.candidates = {MEGA_LATIS[1]};
            break;
        case Gender::NONE:
            break;
        }
    }

    if (pokemon.candidates.size() == 1){
        pokemon.slug = pokemon.candidates[0];
    }
}

StatusCondition read_status(Logger& logger, const ImageViewRGB32& screen, BattleSlot slot){
    ImageMatch::ImageMatchResult result = StatusIconMatcher::instance().match(
        screen, box_in_plate(slot, STATUS_BOX), 1, 0
    );
    result.log(logger, MAX_STATUS_ALPHA);
    result.clear_beyond_alpha(MAX_STATUS_ALPHA);
    if (result.results.empty()){
        return StatusCondition::NONE;
    }
    return parse_status_condition(result.results.begin()->second);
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

const std::string& status_condition_slug(StatusCondition status){
    return status_condition_slugs().at(status);
}

std::string BattlePokemon::to_str() const{
    std::string str = slug;
    if (str.empty()){
        str = "(unknown)";
        for (size_t c = 0; c < candidates.size(); c++){
            str += (c == 0 ? " " : " or ") + candidates[c];
        }
    }
    str += ": ";
    if (hp >= 0){
        str += std::format("{}/{} ", hp, max_hp);
    }
    str += std::format("({:.0f}%)", hp_ratio * 100);
    if (status != StatusCondition::NONE){
        str += ", " + status_condition_slug(status);
    }
    if (selecting){
        str += ", selecting";
    }
    return str;
}


ImageFloatBox battle_plate_box(BattleSlot slot){
    static const std::array<std::pair<double, double>, 4> POSITIONS{{
        {24, 897},
        {420, 897},
        {1068, 15},
        {1464, 15},
    }};
    const auto& position = POSITIONS[(size_t)slot];
    return ImageFloatBox(
        position.first / 1920, position.second / 1080,
        PLATE_WIDTH / 1920., PLATE_HEIGHT / 1080.
    );
}

bool detect_battle_plate(const ImageViewRGB32& screen, BattleSlot slot){
    if (!screen){
        return false;
    }
    return detect_plate(extract_plate(screen, slot), is_own_slot(slot)) != PlateState::NOT_FOUND;
}

std::optional<double> read_battle_hp_ratio(const ImageViewRGB32& screen, BattleSlot slot){
    if (!screen){
        return std::nullopt;
    }
    const ImageRGB32 plate = extract_plate(screen, slot);
    if (detect_plate(plate, is_own_slot(slot)) == PlateState::NOT_FOUND){
        return std::nullopt;
    }
    return read_hp_ratio(plate);
}

std::string read_battle_pokemon_name(
    Logger& logger, Language language,
    const ImageViewRGB32& screen, BattleSlot slot
){
    const ImageRGB32 plate = extract_plate(screen, slot);
    const std::string name = OCR::ocr_read(language, white_text_to_black(extract_box_reference(plate, NAME_BOX)));
    logger.log(battle_slot_name(slot) + " is named \"" + name + "\".");
    return name;
}

std::optional<BattlePokemon> read_battle_pokemon(
    Logger& logger,
    const ImageViewRGB32& screen, BattleSlot slot
){
    if (!screen){
        return std::nullopt;
    }
    const bool own = is_own_slot(slot);
    const ImageRGB32 plate = extract_plate(screen, slot);
    const PlateState state = detect_plate(plate, own);
    if (state == PlateState::NOT_FOUND){
        return std::nullopt;
    }

    BattlePokemon pokemon;
    pokemon.selecting = state == PlateState::SELECTING;
    pokemon.status = read_status(logger, screen, slot);
    read_sprite(logger, screen, plate, slot, pokemon);

    //  The number is exact, but it can be misread. So it has to agree with the bar.
    pokemon.hp_ratio = read_hp_ratio(plate);
    int hp = -1;
    int max_hp = -1;
    for (uint32_t min_color : MIN_HP_TEXT_COLORS){
        read_hp_text(logger, plate, own, min_color, hp, max_hp);
        if (hp >= 0 && max_hp > 0 && hp <= max_hp){
            const double ratio = (double)hp / max_hp;
            if (std::abs(ratio - pokemon.hp_ratio) <= MAX_HP_DIFFERENCE){
                pokemon.hp = hp;
                pokemon.max_hp = max_hp;
                pokemon.hp_ratio = ratio;
                break;
            }
        }
    }
    if (pokemon.hp < 0){
        logger.log(
            std::format("The HP number ({}/{}) doesn't agree with the HP bar ({:.2f}).", hp, max_hp, pokemon.hp_ratio),
            LogLevel::Warning
        );
    }

    logger.log(battle_slot_name(slot) + ": " + pokemon.to_str());
    return pokemon;
}


bool BattleHud::empty() const{
    return std::none_of(pokemon.begin(), pokemon.end(), [](const auto& item){ return item.has_value(); });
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

class Test_BattlePokemonName : public ImageUnitTest{
public:
    Test_BattlePokemonName(const std::string& image, BattleSlot slot, Language language, std::string expected)
        : ImageUnitTest("PokemonChampions::BattlePokemonName - " + image + " " + battle_slot_name(slot), {image})
        , m_slot(slot)
        , m_language(language)
        , m_expected(std::move(expected))
    {
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        const std::string name = read_battle_pokemon_name(logger, m_language, images[0], m_slot);
        //  `BattleTracker` allows for wrong letters.
        if (OCR::levenshtein_distance(OCR::normalize_utf32(name), OCR::normalize_utf32(m_expected)) > 1){
            return "Expected \"" + m_expected + "\", received \"" + name + "\"";
        }
        return true;
    }

    const BattleSlot m_slot;
    const Language m_language;
    const std::string m_expected;
};

void add_tests_BattleHudReader(UnitTestDatabase& database){
    auto add = [&](const std::string& image, std::array<std::string, 4> expected){
        database.add<Test_BattleHudReader>("PokemonChampions/" + image, std::move(expected));
    };
    add("Battle/Doubles_1.png", {
        "blaziken-mega: 167/167 (100%), selecting", "farigiraf: 219/219 (100%)",
        "garchomp: 100/100 (100%)", "dragonite-mega: 100/100 (100%)",
    });
    add("Battle/Doubles_2.png", {
        "tauros-paldea-aqua-breed: 115/152 (76%)", "archaludon: 165/165 (100%)",
        "aerodactyl: 1/100 (1%)", "sneasler: 35/100 (35%)",
    });
    add("Battle/Doubles_3.png", {
        "dondozo: 257/257 (100%), selecting", "glimmora: 167/167 (100%)",
        "garchomp: 100/100 (100%)", "farigiraf: 100/100 (100%)",
    });
    add("Battle/Doubles_4.png", {"", "metagross-mega: 0/186 (0%), fainted", "", ""});
    add("Battle/Singles_1.png", {
        "chesnaught: 147/195 (75%), paralysis, selecting", "", "", "rotom-wash: 100/100 (100%)",
    });
    add("Battle/Singles_2.png", {
        "latios: 115/155 (74%), selecting", "", "", "charizard-mega-y: 76/100 (76%)",
    });
    add("Battle/Singles_3.png", {
        "sinistcha: 124/171 (73%), selecting", "", "", "rillaboom: 45/100 (45%)",
    });
    add("Battle/Singles_4.png", {
        "heatran: 198/198 (100%), selecting", "", "", "ninetales-alola: 100/100 (100%)",
    });
    add("Battle/Singles_5.png", {
        "heatran: 36/198 (18%), selecting", "", "", "ampharos-mega: 42/100 (42%)",
    });
    add("Battle/Singles_6.png", {
        "gallade: 169/169 (100%), selecting", "", "", "ampharos-mega: 15/100 (15%)",
    });
    add("Battle/Singles_7.png", {
        "", "", "", "ceruledge: 0/100 (0%), fainted",
    });
    add("Battle/Singles_8.png", {
        "heatran: 131/198 (66%), selecting", "", "", "salamence: 63/100 (63%)",
    });
    //  The plates are dark behind the dialog to forfeit. The sprite of the opponent can't be read.
    add("Battle/Dialog_English_1.png", {
        "golisopod-mega: 181/181 (100%), selecting", "", "", "(unknown): 100/100 (100%)",
    });
    add("Battle/Text_English_3.png", {"heatran: 0/198 (0%), fainted", "", "", ""});
    add("Battle/Popup_English_2.png", {"", "", "", "ceruledge: 19/100 (19%)"});
    add("TeamPreviewReader/RankedDoubles_1.png", {"", "", "", ""});
    add("TeamPreviewReader/RankedSingles_1.png", {"", "", "", ""});

    auto add_name = [&](const std::string& image, BattleSlot slot, Language language, std::string expected){
        database.add<Test_BattlePokemonName>("PokemonChampions/Battle/" + image, slot, language, std::move(expected));
    };
    add_name("Singles_2.png", BattleSlot::OWN_LEFT, Language::English, "Delta");
    add_name("Singles_4.png", BattleSlot::OWN_LEFT, Language::English, "Heatran");
    add_name("Doubles_2.png", BattleSlot::OPPONENT_LEFT, Language::English, "Aerodactyl");
    add_name("Doubles_2.png", BattleSlot::OPPONENT_RIGHT, Language::English, "Sneasler");
    add_name("Doubles_1.png", BattleSlot::OWN_LEFT, Language::English, "Blaziken");
    add_name("Singles_3.png", BattleSlot::OPPONENT_RIGHT, Language::Korean, "고릴타");
}


}
}
}
