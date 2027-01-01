/*  Match Watcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Follow a whole battle, and describe what happens.
 *
 */

#ifndef PokemonAutomation_PokemonChampions_MatchWatcher_H
#define PokemonAutomation_PokemonChampions_MatchWatcher_H

#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "CommonFramework/Language.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"
#include "PokemonChampions_BattleFormatReader.h"
#include "PokemonChampions_BattleTextReader.h"
#include "PokemonChampions_BattleTracker.h"

namespace PokemonAutomation{

class Logger;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


//  Start it on the team preview. It stops the inference session when the battle is over, or when there is
//  another team preview.
class MatchWatcher : public VisualInferenceCallback{
public:
    //  Called for each thing that happens.
    //  The text can be on several lines. It is called from the thread that runs the inference.
    using LogCallback = std::function<void(const std::string& text)>;

    //  `opponent_team`: form slugs from the team preview. Leave out the ones that aren't known.
    MatchWatcher(
        Logger& logger, Language language,
        BattleFormat format, const std::vector<std::string>& opponent_team,
        LogCallback on_log
    );

    //  Something happened in the battle. This is for the watcher of the text.
    void on_event(const BattleEvent& event, WallClock timestamp);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    //  Only use these when the inference session is over.
    const BattleTracker& tracker() const{ return m_tracker; }
    //  e.g. "win". Empty if it isn't known. See `BattleEventType::BATTLE_ENDED`.
    std::string result() const;

private:
    bool is_over(const ImageViewRGB32& frame, WallClock timestamp);

private:
    Logger& m_logger;
    const LogCallback m_on_log;

    BattleTracker m_tracker;
    BattleTextWatcher m_text_watcher;

    //  The last time that something from the battle or its team preview was on the screen.
    std::optional<WallClock> m_last_seen;
    bool m_in_battle = false;
    WallClock m_last_preview_check;
    //  The battle is over, but the game didn't say who won yet.
    std::optional<WallClock> m_waiting_for_result_since;
};


void add_tests_MatchWatcher(UnitTestDatabase& database);


}
}
}
#endif
