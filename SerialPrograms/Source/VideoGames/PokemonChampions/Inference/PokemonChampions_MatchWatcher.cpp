/*  Match Watcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Color.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_MatchWatcher.h"
#include "PokemonChampions_TeamPreviewReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

using namespace std::chrono_literals;

namespace{

//  Give the game some time to say who won after the last Pokemon fainted, or after a forfeit.
constexpr std::chrono::seconds RESULT_DELAY = 15s;

//  The battle is over if there is nothing from it on the screen for this long. It takes longer before
//  the battle, because of the team preview.
constexpr std::chrono::minutes MAX_TIME_BEFORE_BATTLE = 5min;
constexpr std::chrono::minutes MAX_TIME_WITHOUT_BATTLE = 2min;

//  Look for the team preview of the next battle. The one of this battle can be unreadable for a while,
//  e.g. behind a dialog.
constexpr std::chrono::seconds PREVIEW_PERIOD = 2s;
constexpr std::chrono::seconds MIN_TIME_BEFORE_PREVIEW = 20s;


//  Does this only happen while the turn plays out? There are also messages while you choose a move.
bool is_turn_event(BattleEventType type){
    switch (type){
    case BattleEventType::MOVE_USED:
    case BattleEventType::FAINTED:
    case BattleEventType::SENT_OUT:
    case BattleEventType::WITHDREW:
    case BattleEventType::DRAGGED_OUT:
    case BattleEventType::MEGA_EVOLVED:
    case BattleEventType::FLINCHED:
    case BattleEventType::CANT_MOVE:
        return true;
    default:
        return false;
    }
}

}


MatchWatcher::MatchWatcher(
    Logger& logger, Language language,
    BattleFormat format, const std::vector<std::string>& opponent_team,
    LogCallback on_log
)
    : VisualInferenceCallback("MatchWatcher")
    , m_logger(logger)
    , m_on_log(std::move(on_log))
    , m_tracker(format, opponent_team)
    , m_text_watcher(
        logger, language,
        [this](const BattleEvent& event, WallClock timestamp){ on_event(event, timestamp); }
    )
{}

void MatchWatcher::make_overlays(VideoOverlaySet& items) const{
    m_text_watcher.make_overlays(items);
}

std::string MatchWatcher::result() const{
    return m_tracker.result().empty() ? m_tracker.result_from_faints() : m_tracker.result();
}

bool MatchWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    if (!frame){
        return false;
    }
    if (!m_last_seen){
        m_last_seen = timestamp;
    }
    m_text_watcher.process_frame(frame, timestamp);
    return is_over(frame, timestamp);
}


void MatchWatcher::on_event(const BattleEvent& event, WallClock timestamp){
    m_last_seen = timestamp;
    m_in_battle = true;
    if (is_turn_event(event.type)){
        //  The battle goes on.
        m_waiting_for_result_since.reset();
    }
    m_tracker.apply(event);
    m_on_log(event.text + "  [" + event.to_str() + "]");
}


bool MatchWatcher::is_over(const ImageViewRGB32& frame, WallClock timestamp){
    //  The game says who won after a forfeit, and maybe after a timeout.
    const std::string& result = m_tracker.result();
    const bool winner_unknown = result == "forfeit" || result == "timeout";
    if (!result.empty() && !winner_unknown){
        return true;
    }

    if (!winner_unknown && m_tracker.result_from_faints().empty()){
        m_waiting_for_result_since.reset();
    }else if (!m_waiting_for_result_since){
        m_waiting_for_result_since = timestamp;
    }else if (timestamp - *m_waiting_for_result_since >= RESULT_DELAY){
        return true;
    }

    const WallClock::duration missing = timestamp - *m_last_seen;
    if (missing >= (m_in_battle ? MAX_TIME_WITHOUT_BATTLE : MAX_TIME_BEFORE_BATTLE)){
        m_logger.log("There is no battle on the screen anymore.", LogLevel::Warning);
        return true;
    }

    const bool can_be_next = missing >= MIN_TIME_BEFORE_PREVIEW;
    if ((!m_in_battle || can_be_next) && timestamp - m_last_preview_check >= PREVIEW_PERIOD){
        m_last_preview_check = timestamp;
        if (read_team_preview(m_logger, frame)){
            if (can_be_next){
                m_logger.log("This is the team preview of another battle.", LogLevel::Warning);
                return true;
            }
            m_last_seen = timestamp;
        }
    }
    return false;
}



//  Show each image for a while, and compare the log.
class Test_MatchWatcher : public ImageUnitTest{
public:
    Test_MatchWatcher(
        std::string name, std::vector<std::string> images,
        BattleFormat format, std::vector<std::string> opponent_team, std::string expected
    )
        : ImageUnitTest("PokemonChampions::MatchWatcher - " + name, std::move(images))
        , m_format(format)
        , m_opponent_team(std::move(opponent_team))
        , m_expected(std::move(expected))
    {
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        std::string log;
        MatchWatcher watcher(
            logger, Language::English, m_format, m_opponent_team,
            [&](const std::string& text){ log += text + "\n"; }
        );
        WallClock now = current_time();
        for (size_t i = 0; i < images.size(); i++){
            for (size_t c = 0; c < 20; c++){
                if (watcher.process_frame(images[i], now)){
                    return "The match is over too early.";
                }
                now += 100ms;
            }
        }
        if (log != m_expected){
            return "Expected:\n" + m_expected + "Received:\n" + log;
        }

        //  Nothing else from the battle shows up.
        ImageRGB32 black(images[0].width(), images[0].height());
        black.fill(0xff000000);
        now += MAX_TIME_WITHOUT_BATTLE;
        return watcher.process_frame(black, now);
    }

    const BattleFormat m_format;
    const std::vector<std::string> m_opponent_team;
    const std::string m_expected;
};

//  Every Pokemon of the opponent fainted, but the game doesn't say who won. The battle is over after a
//  while.
class Test_MatchWatcher_Faints : public ImageUnitTest{
public:
    //  `image`: only for its size.
    Test_MatchWatcher_Faints(const std::string& image)
        : ImageUnitTest("PokemonChampions::MatchWatcher - Faints", {image})
    {
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        MatchWatcher watcher(
            logger, Language::English, BattleFormat::SINGLES, {"garchomp", "sneasler", "primarina"},
            [](const std::string&){}
        );
        WallClock now = current_time();
        for (const char* text : {
            "The opposing Garchomp fainted!", "The opposing Sneasler fainted!", "The opposing Primarina fainted!",
        }){
            const std::optional<BattleEvent> event = BattleTextParser::instance().parse(Language::English, text);
            if (!event){
                return std::string("Not a battle message: ") + text;
            }
            watcher.on_event(*event, now);
        }

        ImageRGB32 black(images[0].width(), images[0].height());
        black.fill(0xff000000);
        for (WallClock end = now + RESULT_DELAY - 1s; now < end; now += 500ms){
            if (watcher.process_frame(black, now)){
                return "The match is over too early.";
            }
        }
        now += 1s;
        if (!watcher.process_frame(black, now)){
            return "The match isn't over.";
        }
        if (watcher.result() != "win"){
            return "Wrong result: " + watcher.result();
        }
        return true;
    }
};

//  The battle never starts, e.g. because the opponent left. Then there is another team preview.
class Test_MatchWatcher_NextPreview : public ImageUnitTest{
public:
    Test_MatchWatcher_NextPreview(const std::string& preview, const std::string& next_preview)
        : ImageUnitTest("PokemonChampions::MatchWatcher - Next team preview", {preview, next_preview})
    {}

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        MatchWatcher watcher(logger, Language::English, BattleFormat::SINGLES, {}, [](const std::string&){});
        WallClock now = current_time();
        for (WallClock end = now + 2 * MIN_TIME_BEFORE_PREVIEW; now < end; now += PREVIEW_PERIOD){
            if (watcher.process_frame(images[0], now)){
                return "The match is over during its own team preview.";
            }
        }
        ImageRGB32 black(images[0].width(), images[0].height());
        black.fill(0xff000000);
        for (WallClock end = now + MIN_TIME_BEFORE_PREVIEW; now < end; now += PREVIEW_PERIOD){
            if (watcher.process_frame(black, now)){
                return "The match is over too early.";
            }
        }
        return watcher.process_frame(images[1], now);
    }
};

void add_tests_MatchWatcher(UnitTestDatabase& database){
    const std::string FOLDER = "PokemonChampions/Battle/";
    //  This doesn't say who won, so the match isn't over yet.
    database.add<Test_MatchWatcher>(
        "Forfeit", std::vector<std::string>{FOLDER + "Text_English_5.png"},
        BattleFormat::SINGLES, std::vector<std::string>{},
        "The battle has ended due to a forfeit.  [battle-ended forfeit]\n"
    );
    database.add<Test_MatchWatcher_Faints>(FOLDER + "Singles_1.png");
    database.add<Test_MatchWatcher_NextPreview>(
        "PokemonChampions/TeamPreviewReader/RankedSingles_1.png",
        "PokemonChampions/TeamPreviewReader/RankedSingles_2.png"
    );
}


}
}
}
