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
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/Language.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"
#include "PokemonChampions_BattleFormatReader.h"
#include "PokemonChampions_BattleHudReader.h"
#include "PokemonChampions_BattleTextReader.h"
#include "PokemonChampions_BattleTracker.h"
#include "PokemonChampions_FieldEffectReader.h"

namespace PokemonAutomation{

class Logger;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


//  Start it on the team preview. It stops the inference session when the battle is over, or when there is
//  another team preview.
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

    //  Something happened in the battle. This is for the watcher of the text.
    void on_event(const BattleEvent& event, WallClock timestamp);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    //  Only use these when the inference session is over.
    const BattleTracker& tracker() const{ return m_tracker; }
    //  e.g. "win". Empty if it isn't known. See `BattleEventType::BATTLE_ENDED`.
    std::string result() const;

private:
    void on_effect(const FieldEffectTurns& effect, WallClock timestamp);

    //  Read the plates that changed.
    void watch_plates(const ImageViewRGB32& frame, WallClock timestamp);
    void apply_plate(BattleSlot slot, const BattlePokemon& pokemon);
    //  Read a plate that went away before it was read.
    void read_missed_plate(BattleSlot slot);
    //  Read the plates that weren't read yet, before the Pokemon in the slots can change.
    void read_plates_before_switch();
    //  The HP bar goes down before the plate was read. The HP before that is only new if it was healed.
    void read_healed_plate(BattleSlot slot);
    void log_hp(BattleSlot slot, const TrackedPokemon& pokemon);

    //  Log when you have to choose the next Pokemon in the middle of a turn.
    void watch_required_switch(const ImageViewRGB32& frame, WallClock timestamp);
    void watch_turn(const ImageViewRGB32& frame, WallClock timestamp);
    //  Start the turn of `m_menu`.
    void start_turn();
    bool is_over(const ImageViewRGB32& frame, WallClock timestamp);

private:
    struct Plate{
        std::optional<double> hp_ratio;
        WallClock stable_since;
        bool read = false;
        //  It is on `m_unread_frame`, and it wasn't read yet.
        bool on_unread_frame = false;
        //  It wasn't read since the last time that a Pokemon was sent out.
        bool entering = false;
    };

    Logger& m_logger;
    const BattleFormat m_format;
    const LogCallback m_on_log;

    BattleTracker m_tracker;
    BattleTextWatcher m_text_watcher;
    FieldEffectWatcher m_effect_watcher;

    std::array<Plate, 4> m_plates;
    WallClock m_last_plate_check;
    //  The frame of the last plate check. Only kept if there is a plate on it that wasn't read yet.
    ImageRGB32 m_unread_frame;
    //  The plates can be out of date before this.
    WallClock m_plates_ready;
    //  The last HP and status in the log, for the `id` of each Pokemon.
    std::map<size_t, std::string> m_logged;
    //  The `id` of the ones that aren't in it yet, but were sent out for the first time. So they had full HP.
    std::set<size_t> m_first_sent_out;

    //  Something happened since the last turn started.
    bool m_turn_over = true;
    std::optional<WallClock> m_last_turn_event;

    //  Since when the screen to choose the next Pokemon is there.
    std::optional<WallClock> m_required_switch_since;
    //  It is in the log already. It can go away and come back, e.g. behind a dialog.
    bool m_required_switch_logged = false;

    //  The menu of the next turn, until that turn starts.
    struct Menu{
        ImageRGB32 frame;
        WallClock since;
    };
    std::optional<Menu> m_menu;
    //  What the menus showed since the last turn is over.
    std::vector<std::pair<WallClock, FieldEffectTurns>> m_next_turn_effects;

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
