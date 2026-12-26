/*  Battle Popup Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattlePopupReader.h"
#include "PokemonChampions_BattleTextReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  Everything below is in pixels from the top left of the text box, on a 1920x1080 screen.
//  The text is white, on a dark blue plate that lets a bit of the background through.
constexpr size_t TEXT_WIDTH = 444;
constexpr size_t TEXT_HEIGHT = 120;
constexpr size_t LINE_HEIGHT = TEXT_HEIGHT / 2;

//  Where the plate is the least transparent, between the two lines of text.
constexpr size_t PLATE_TOP = 54;
constexpr size_t PLATE_BOTTOM = 66;
constexpr size_t PLATE_LEFT_OWN = 54;
constexpr size_t PLATE_LEFT_OPPONENT = 162;
constexpr size_t PLATE_WIDTH = 228;
constexpr double MAX_PLATE_BRIGHTNESS = 140;
//  The plate is about 112 on a white background. Your team on the team preview screen is 215.
constexpr double MAX_PLATE_BLUE = 170;
constexpr double MAX_PLATE_STDDEV = 120;

//  Your text starts at the left edge of the box. The opponent's ends at the right edge.
constexpr size_t MAX_TEXT_MARGIN = 20;

//  The widest space is the Japanese one, which is as wide as a letter.
constexpr size_t MAX_GAP = 45;

constexpr size_t MIN_TEXT_PIXELS = 40;
constexpr double MAX_TEXT_DENSITY = 0.45;

//  If the same popup is back after less than this, it is because it wasn't detected for a moment.
constexpr std::chrono::milliseconds SAME_POPUP_WINDOW(500);

//  If a popup can't be read, try again after this. Something may have been in front of it.
constexpr std::chrono::milliseconds RETRY_DELAY(200);
constexpr size_t MAX_ATTEMPTS = 3;


//  Where the text is on a line. The width is 0 if there is none.
ImagePixelBox find_line(const PackedBinaryMatrix& matrix, size_t line, bool from_right){
    const size_t top = line * LINE_HEIGHT;
    const size_t bottom = top + LINE_HEIGHT;

    //  Distances from the edge that the text is aligned to.
    size_t start = 0;
    size_t end = 0;
    size_t pixels = 0;
    for (size_t c = 0; c < matrix.width(); c++){
        const size_t x = from_right ? matrix.width() - 1 - c : c;
        size_t column = 0;
        for (size_t y = top; y < bottom; y++){
            column += matrix.get(x, y);
        }
        if (column == 0){
            continue;
        }
        if (pixels == 0){
            if (c > MAX_TEXT_MARGIN){
                break;
            }
            start = c;
        }else if (c - end > MAX_GAP){
            break;
        }
        end = c + 1;
        pixels += column;
    }

    if (pixels < MIN_TEXT_PIXELS || pixels > MAX_TEXT_DENSITY * (end - start) * LINE_HEIGHT){
        return ImagePixelBox(0, top, 0, bottom);
    }
    return from_right
        ? ImagePixelBox(matrix.width() - end, top, matrix.width() - start, bottom)
        : ImagePixelBox(start, top, end, bottom);
}


struct PopupText{
    ImageRGB32 image;                   //  The text box.
    PackedBinaryMatrix matrix;          //  The white pixels of it.
    std::vector<ImagePixelBox> lines;   //  Two lines, or empty if there is no popup.
};

PopupText find_popup_text(const ImageViewRGB32& screen, BattlePopupSlot slot){
    const bool own = battle_popup_side(slot) == BattleSide::OWN;
    PopupText text;
    text.image = extract_box_reference(screen, battle_popup_box(slot)).scale_to(TEXT_WIDTH, TEXT_HEIGHT);

    const size_t plate_left = own ? PLATE_LEFT_OWN : PLATE_LEFT_OPPONENT;
    const ImageStats plate = image_stats(extract_box_reference(
        text.image, ImagePixelBox(plate_left, PLATE_TOP, plate_left + PLATE_WIDTH, PLATE_BOTTOM)
    ));
    if (plate.average.r > MAX_PLATE_BRIGHTNESS ||
        plate.average.g > MAX_PLATE_BRIGHTNESS ||
        plate.average.b > MAX_PLATE_BLUE ||
        plate.stddev.sum() > MAX_PLATE_STDDEV
    ){
        return text;
    }

    text.matrix = compress_rgb32_to_binary_range(text.image, 0xffc0c0c0, 0xffffffff);
    for (size_t line = 0; line < 2; line++){
        const ImagePixelBox box = find_line(text.matrix, line, !own);
        if (box.width() == 0){
            text.lines.clear();
            break;
        }
        text.lines.emplace_back(box);
    }
    return text;
}

std::optional<BattleEvent> read_popup_text(
    Logger& logger, Language language,
    const PopupText& text, BattlePopupSlot slot
){
    if (text.lines.empty()){
        return std::nullopt;
    }

    std::array<std::string, 2> lines;
    for (size_t c = 0; c < lines.size(); c++){
        const size_t PADDING = 8;
        const ImagePixelBox& line = text.lines[c];
        ImagePixelBox box(
            line.min_x - std::min(line.min_x, PADDING), line.min_y,
            line.max_x + PADDING, line.max_y
        );
        box.clip(TEXT_WIDTH, TEXT_HEIGHT);
        lines[c] = OCR::ocr_read(language, white_text_to_black(extract_box_reference(text.image, box)));
    }

    const std::optional<BattleEvent> event = BattleTextParser::instance().parse_popup(
        language, lines[0], lines[1], battle_popup_side(slot)
    );
    const std::string str = "Battle popup: \"" + lines[0] + " " + lines[1] + "\" -> ";
    if (event){
        logger.log(str + event->to_str());
    }else{
        logger.log(str + "Not an Ability or an item.", LogLevel::Warning);
    }
    return event;
}

}



ImageFloatBox battle_popup_box(BattlePopupSlot slot){
    const bool own = battle_popup_side(slot) == BattleSide::OWN;
    const bool top = slot == BattlePopupSlot::OWN_TOP || slot == BattlePopupSlot::OPPONENT_TOP;
    return ImageFloatBox(
        (own ? 156 : 1320) / 1920., (top ? 378 : 522) / 1080.,
        TEXT_WIDTH / 1920., TEXT_HEIGHT / 1080.
    );
}

std::optional<BattleEvent> read_battle_popup(
    Logger& logger, Language language,
    const ImageViewRGB32& screen, BattlePopupSlot slot
){
    if (!screen){
        return std::nullopt;
    }
    return read_popup_text(logger, language, find_popup_text(screen, slot), slot);
}



BattlePopupWatcher::BattlePopupWatcher(Logger& logger, Language language, EventCallback on_event)
    : VisualInferenceCallback("BattlePopupWatcher")
    , m_logger(logger)
    , m_language(language)
    , m_on_event(std::move(on_event))
{}

void BattlePopupWatcher::make_overlays(VideoOverlaySet& items) const{
    for (BattlePopupSlot slot : ALL_BATTLE_POPUP_SLOTS){
        items.add(COLOR_GREEN, battle_popup_box(slot));
    }
}

bool BattlePopupWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    if (!frame){
        return false;
    }
    for (BattlePopupSlot slot : ALL_BATTLE_POPUP_SLOTS){
        process_popup(frame, timestamp, slot);
    }
    return false;
}

void BattlePopupWatcher::process_popup(const ImageViewRGB32& frame, WallClock timestamp, BattlePopupSlot slot){
    Popup& popup = m_popups[(size_t)slot];
    PopupText text = find_popup_text(frame, slot);
    if (text.lines.empty()){
        popup.lines.clear();
        popup.attempts = 0;
        return;
    }

    if (timestamp - popup.last_seen >= SAME_POPUP_WINDOW){
        popup.last_event.clear();
    }
    popup.last_seen = timestamp;

    //  The popup slides in. Its text can also change, if the Ability does. So wait until it stops changing.
    const bool same = is_same_battle_text(text.matrix, text.lines, popup.matrix, popup.lines);
    popup.matrix = std::move(text.matrix);
    popup.lines = text.lines;
    if (!same){
        popup.attempts = 0;
        return;
    }
    if (popup.attempts >= MAX_ATTEMPTS || (popup.attempts > 0 && timestamp - popup.last_attempt < RETRY_DELAY)){
        return;
    }
    popup.attempts++;
    popup.last_attempt = timestamp;

    const std::optional<BattleEvent> event = read_popup_text(m_logger, m_language, text, slot);
    if (!event){
        return;
    }
    popup.attempts = MAX_ATTEMPTS;

    std::string str = event->to_str();
    if (str != popup.last_event){
        popup.last_event = std::move(str);
        m_on_event(*event, timestamp);
    }
}



class Test_BattlePopupReader : public ImageUnitTest{
public:
    //  `expected`: `BattleEvent::to_str()` of each popup on the screen.
    Test_BattlePopupReader(const std::string& image, Language language, std::vector<std::string> expected)
        : ImageUnitTest("PokemonChampions::BattlePopupReader - " + image, {image})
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
        std::vector<std::string> received;
        BattlePopupWatcher watcher(logger, m_language, [&](const BattleEvent& event, WallClock){
            received.emplace_back(event.to_str());
        });

        //  Each popup is on the screen for many frames. The watcher has to report it once.
        WallClock time = current_time();
        for (size_t c = 0; c < 10; c++){
            watcher.process_frame(images[0], time);
            time += std::chrono::milliseconds(100);
        }

        if (received != m_expected){
            std::string str;
            for (const std::string& event : received){
                str += "\"" + event + "\" ";
            }
            return "Received " + str;
        }
        return true;
    }

    const Language m_language;
    const std::vector<std::string> m_expected;
};

void add_tests_BattlePopupReader(UnitTestDatabase& database){
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Popup_English_1.png", Language::English,
        std::vector<std::string>{"item-used: own heatran, air-balloon"}
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Popup_English_2.png", Language::English,
        std::vector<std::string>{"ability-revealed: opponent ceruledge, weak-armor"}
    );

    //  There is no popup on these.
    for (const char* image : {
        "Battle/Doubles_1.png",
        "Battle/Singles_4.png",
        "Battle/Singles_5.png",
        "Battle/Singles_6.png",
        "Battle/Text_English_2.png",
        "Battle/Text_English_3.png",
        "TeamPreviewReader/RankedDoubles_1.png",
        "TeamPreviewReader/RankedSingles_1.png",
    }){
        database.add<Test_BattlePopupReader>(
            std::string("PokemonChampions/") + image, Language::English, std::vector<std::string>{}
        );
    }
}


}
}
}
