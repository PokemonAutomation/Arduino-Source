/*  Match Watcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Follow a whole battle, and describe what happens.
 *
 */

#ifndef PokemonAutomation_PokemonChampions_MatchWatcher_H
#define PokemonAutomation_PokemonChampions_MatchWatcher_H

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "CommonFramework/Language.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"
#include "PokemonChampions_BattleFormatReader.h"
#include "PokemonChampions_BattleHudReader.h"
#include "PokemonChampions_BattleMenuDetector.h"
#include "PokemonChampions_BattlePopupReader.h"
#include "PokemonChampions_BattleTextReader.h"
#include "PokemonChampions_BattleTracker.h"

namespace PokemonAutomation{

class Logger;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


//  Start it before the battle, or during it. It stops the inference session when the battle is over.
class MatchWatcher : public VisualInferenceCallback{
public:
    //  Called for each thing that happens, and with the whole state at the start of each turn.
    //  The text can be on several lines. It is called from the thread that runs the inference.
    using LogCallback = std::function<void(const std::string& text)>;

    //  `opponent_team`: form slugs from the team preview. Leave out the ones that aren't known.
    MatchWatcher(
        Logger& logger, Language language,
        BattleFormat format, const std::vector<std::string>& opponent_team,
        LogCallback on_log
    );

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    //  Only use these when the inference session is over.
    const BattleTracker& tracker() const{ return m_tracker; }
    //  e.g. "win". Empty if it isn't known. See `BattleEventType::BATTLE_ENDED`.
    std::string result() const;

private:
    void on_event(const BattleEvent& event, WallClock timestamp);

    //  Read the plates that changed.
    void watch_plates(const ImageViewRGB32& frame, WallClock timestamp);
    void apply_plate(const ImageViewRGB32& frame, BattleSlot slot, const BattlePokemon& pokemon);

    void watch_turn(const ImageViewRGB32& frame, WallClock timestamp);
    bool is_over(const ImageViewRGB32& frame, WallClock timestamp);

private:
    struct Plate{
        std::optional<double> hp_ratio;
        WallClock stable_since;
        bool read = false;
    };

    Logger& m_logger;
    const Language m_language;
    const BattleFormat m_format;
    const LogCallback m_on_log;

    BattleTracker m_tracker;
    BattleTextWatcher m_text_watcher;
    BattlePopupWatcher m_popup_watcher;
    BattleTurnDetector m_turn_detector;

    std::array<Plate, 4> m_plates;
    WallClock m_last_plate_check;
    //  The plates can be out of date before this.
    WallClock m_plates_ready;
    //  The last HP and status in the log, for each Pokemon.
    std::map<std::pair<BattleSide, std::string>, std::string> m_logged;

    //  Something happened since the last turn started.
    bool m_turn_over = true;
    std::optional<WallClock> m_menu_since;

    //  The last time that something from a battle was on the screen.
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
