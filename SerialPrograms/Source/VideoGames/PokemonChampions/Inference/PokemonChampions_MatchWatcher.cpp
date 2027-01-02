/*  Match Watcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <format>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_MatchWatcher.h"
#include "PokemonChampions_RequiredSwitchDetector.h"
#include "PokemonChampions_TeamPreviewReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

using namespace std::chrono_literals;

namespace{

//  Looking at the HP bars is fast. Reading a whole plate isn't, so only do it when the bar stops moving.
constexpr std::chrono::milliseconds PLATE_PERIOD = 200ms;
constexpr std::chrono::milliseconds PLATE_STABLE_TIME = 400ms;
//  The end of the bar can flicker by around 0.0045.
constexpr double MIN_HP_CHANGE = 0.007;

//  The plate of a Pokemon can still be on the screen when the message about the next one shows up.
constexpr std::chrono::milliseconds SWITCH_TIME = 1000ms;

//  The menu can still be moving in, and the field effect may not be read yet. So give them this long.
constexpr std::chrono::milliseconds MENU_STABLE_TIME = 250ms;

//  What happens in a turn is on the screen for longer than this before the menu of the next turn.
constexpr std::chrono::milliseconds MIN_TIME_BEFORE_MENU = 1000ms;

//  The effects can be on the screen this long before the menu that they belong to.
constexpr std::chrono::milliseconds MAX_EFFECT_LEAD = 1000ms;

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


//  Can there be another Pokemon in a slot after this?
bool changes_slots(BattleEventType type){
    switch (type){
    case BattleEventType::SENT_OUT:
    case BattleEventType::DRAGGED_OUT:
    case BattleEventType::WITHDREW:
    case BattleEventType::POSITIONS_SWAPPED:
        return true;
    default:
        return false;
    }
}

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
    , m_format(format)
    , m_on_log(std::move(on_log))
    , m_tracker(format, opponent_team)
    , m_text_watcher(
        logger, language,
        [this](const BattleEvent& event, WallClock timestamp){ on_event(event, timestamp); }
    )
    , m_effect_watcher(
        logger, language,
        [this](const FieldEffectTurns& effect, WallClock timestamp){ on_effect(effect, timestamp); }
    )
{}

void MatchWatcher::make_overlays(VideoOverlaySet& items) const{
    m_text_watcher.make_overlays(items);
    m_effect_watcher.make_overlays(items);
    make_battle_hud_overlays(items, m_format);
    make_required_switch_overlays(items);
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
    m_effect_watcher.process_frame(frame, timestamp);
    watch_plates(frame, timestamp);
    watch_required_switch(frame, timestamp);
    watch_turn(frame, timestamp);
    return is_over(frame, timestamp);
}


void MatchWatcher::on_event(const BattleEvent& event, WallClock timestamp){
    m_last_seen = timestamp;
    m_in_battle = true;
    if (is_turn_event(event.type)){
        if (m_menu){
            //  You chose a move quickly. This already belongs to the turn of that menu.
            start_turn();
        }
        m_turn_over = true;
        m_last_turn_event = timestamp;
        m_required_switch_logged = false;
        //  The battle goes on.
        m_waiting_for_result_since.reset();
    }
    if (changes_slots(event.type)){
        read_plates_before_switch();
    }
    m_tracker.apply(event);
    m_on_log(event.text + "  [" + event.to_str() + "]");
    if (event.type == BattleEventType::SENT_OUT || event.type == BattleEventType::DRAGGED_OUT){
        for (BattleSide side : {BattleSide::OWN, BattleSide::OPPONENT}){
            for (const TrackedPokemon& pokemon : std::as_const(m_tracker).side(side).pokemon){
                if (pokemon.active && pokemon.hp_ratio == 1 && !m_logged.contains(pokemon.id)){
                    m_first_sent_out.insert(pokemon.id);
                }
            }
        }
    }

    if (changes_slots(event.type)){
        //  The next Pokemon can have the same HP.
        for (Plate& plate : m_plates){
            plate.read = false;
            //  It can be the plate of the one that left.
            plate.on_unread_frame = false;
            plate.entering = true;
        }
        m_plates_ready = timestamp + SWITCH_TIME;
    }
}


void MatchWatcher::on_effect(const FieldEffectTurns& effect, WallClock timestamp){
    m_last_seen = timestamp;
    m_in_battle = true;

    FieldEffectTurns known = effect;
    if (m_turn_over){
        //  This can be the menu of the next turn, or the one to replace a Pokemon in the middle of this
        //  one. So don't use the number of turns before the next turn starts.
        m_next_turn_effects.emplace_back(timestamp, effect);
        if (m_menu){
            return;
        }
        known.turns = 0;
        known.total_turns = 0;
    }
    const std::string log = m_tracker.apply(known);
    if (!log.empty()){
        m_on_log(log);
    }
}


void MatchWatcher::watch_plates(const ImageViewRGB32& frame, WallClock timestamp){
    //  The plate of a Pokemon that was just sent out can show up right before its HP goes down. So look at
    //  every frame then.
    const bool entering = timestamp >= m_plates_ready &&
        std::any_of(ALL_BATTLE_SLOTS.begin(), ALL_BATTLE_SLOTS.end(), [&](BattleSlot slot){
            return m_plates[(size_t)slot].entering && is_slot_used(slot, m_format);
        });
    if (!entering && timestamp - m_last_plate_check < PLATE_PERIOD){
        return;
    }
    m_last_plate_check = timestamp;

    std::optional<BattleSlot> to_read;
    for (BattleSlot slot : ALL_BATTLE_SLOTS){
        if (!is_slot_used(slot, m_format)){
            continue;
        }
        Plate& plate = m_plates[(size_t)slot];
        const std::optional<double> hp_ratio = read_battle_hp_ratio(frame, slot);
        if (!hp_ratio){
            if (plate.on_unread_frame){
                read_missed_plate(slot);
            }
            const bool still_entering = plate.entering;
            plate = Plate();
            plate.entering = still_entering;
            continue;
        }
        m_last_seen = timestamp;
        m_in_battle = true;
        if (!plate.hp_ratio || std::abs(*plate.hp_ratio - *hp_ratio) > MIN_HP_CHANGE){
            if (plate.entering && plate.on_unread_frame){
                if (*hp_ratio < *plate.hp_ratio){
                    read_healed_plate(slot);
                }
                plate.entering = false;
            }
            plate.hp_ratio = hp_ratio;
            plate.stable_since = timestamp;
            plate.read = false;
        }else if (!plate.read && timestamp - plate.stable_since >= PLATE_STABLE_TIME && timestamp >= m_plates_ready){
            to_read = slot;
        }
    }

    //  Only one at a time, so that this doesn't miss any text.
    if (to_read){
        m_plates[(size_t)*to_read].read = true;
        m_plates[(size_t)*to_read].entering = false;
        if (const std::optional<BattlePokemon> pokemon = read_battle_pokemon(m_logger, frame, *to_read)){
            apply_plate(*to_read, *pokemon);
        }
    }

    bool any_unread = false;
    for (Plate& plate : m_plates){
        plate.on_unread_frame = plate.hp_ratio && !plate.read && timestamp >= m_plates_ready;
        any_unread |= plate.on_unread_frame;
    }
    m_unread_frame = any_unread ? frame.copy() : ImageRGB32();
}

void MatchWatcher::read_missed_plate(BattleSlot slot){
    const std::optional<BattlePokemon> pokemon = read_battle_pokemon(m_logger, m_unread_frame, slot);
    //  The plate may have been fading out already. Then the number doesn't agree with the bar.
    if (pokemon && pokemon->hp){
        m_plates[(size_t)slot].entering = false;
        apply_plate(slot, *pokemon);
    }
}

void MatchWatcher::read_plates_before_switch(){
    for (BattleSlot slot : ALL_BATTLE_SLOTS){
        const Plate& plate = m_plates[(size_t)slot];
        //  If the last check didn't see the same HP as the one before, the bar can still be moving.
        if (plate.on_unread_frame && m_last_plate_check > plate.stable_since){
            read_missed_plate(slot);
        }
    }
}

void MatchWatcher::read_healed_plate(BattleSlot slot){
    const std::optional<BattlePokemon> pokemon = read_battle_pokemon(m_logger, m_unread_frame, slot);
    if (!pokemon || !pokemon->hp){
        return;
    }
    if (const TrackedPokemon* tracked = m_tracker.apply_if_healed(slot, *pokemon)){
        log_hp(slot, *tracked);
    }
}

void MatchWatcher::apply_plate(BattleSlot slot, const BattlePokemon& pokemon){
    const TrackedPokemon* tracked = m_tracker.apply(slot, pokemon);
    if (tracked == nullptr){
        m_on_log(battle_slot_name(slot) + ": " + pokemon.to_str());
        return;
    }
    log_hp(slot, *tracked);
}

void MatchWatcher::log_hp(BattleSlot slot, const TrackedPokemon& pokemon){
    std::string state = pokemon.fainted ? "fainted" : pokemon.hp_to_str();
    if (pokemon.status != StatusCondition::NONE){
        state += ", " + STATUS_CONDITION_SLUGS().get_string(pokemon.status);
    }
    std::string& last = m_logged[pokemon.id];
    if (state == last){
        return;
    }
    std::string before = last;
    if (m_first_sent_out.erase(pokemon.id) != 0 && last.empty() && pokemon.hp_ratio < 1){
        before = "100%";
    }
    m_on_log(std::format(
        "{} {}: {}{}",
        is_own_slot(slot) ? "Your" : "Opponent's", pokemon.display_name(),
        before.empty() ? "" : before + " -> ", state
    ));
    last = std::move(state);
}


void MatchWatcher::watch_required_switch(const ImageViewRGB32& frame, WallClock timestamp){
    //  You can open the same screen yourself while you choose what to do.
    if (!m_turn_over || m_menu || !detect_required_switch(frame)){
        m_required_switch_since.reset();
        return;
    }
    m_last_seen = timestamp;
    m_in_battle = true;
    //  You still have a Pokemon to send out. So the battle isn't over, even if this counted too many that fainted.
    m_waiting_for_result_since.reset();

    if (!m_required_switch_since){
        m_required_switch_since = timestamp;
    }
    if (!m_required_switch_logged && timestamp - *m_required_switch_since >= MENU_STABLE_TIME){
        m_required_switch_logged = true;
        m_on_log("You have to choose the next Pokemon.  [switch-required]");
    }
}


void MatchWatcher::watch_turn(const ImageViewRGB32& frame, WallClock timestamp){
    if (detect_battle_menu(frame)){
        //  You can still choose what to do. So the battle isn't over, even if this counted too many that fainted.
        m_waiting_for_result_since.reset();

        const bool too_early = m_last_turn_event && timestamp - *m_last_turn_event < MIN_TIME_BEFORE_MENU;
        if (m_turn_over && !too_early && (
            detect_battle_plate(frame, BattleSlot::OPPONENT_LEFT) ||
            detect_battle_plate(frame, BattleSlot::OPPONENT_RIGHT)
        )){
            m_menu = Menu{frame.copy(), m_menu ? m_menu->since : timestamp};
        }
    }
    //  The menu can be gone already, if you chose a move quickly.
    if (m_menu && timestamp - m_menu->since >= MENU_STABLE_TIME){
        start_turn();
    }
}

void MatchWatcher::start_turn(){
    const Menu menu = std::move(*m_menu);
    m_menu.reset();
    m_turn_over = false;

    const BattleHud hud = read_battle_hud(m_logger, menu.frame, m_format);
    for (BattleSlot slot : ALL_BATTLE_SLOTS){
        if (hud[slot]){
            apply_plate(slot, *hud[slot]);
            m_plates[(size_t)slot].read = true;
        }
        m_plates[(size_t)slot].entering = false;
    }
    m_tracker.set_active_slots(hud);

    const size_t turn = m_tracker.start_turn();
    for (const auto& item : m_next_turn_effects){
        if (item.first >= menu.since - MAX_EFFECT_LEAD){
            m_tracker.apply(item.second);
        }
    }
    m_next_turn_effects.clear();
    m_on_log(std::format("===== Turn {} =====\n{}", turn, m_tracker.to_str()));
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



//  Show each image for a while, or for the number of frames in `frames`, and compare the log.
class Test_MatchWatcher : public ImageUnitTest{
public:
    Test_MatchWatcher(
        std::string name, std::vector<std::string> images,
        BattleFormat format, std::vector<std::string> opponent_team, std::string expected,
        std::vector<size_t> frames = {}
    )
        : ImageUnitTest("PokemonChampions::MatchWatcher - " + name, std::move(images))
        , m_frames(std::move(frames))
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
            const size_t frames = i < m_frames.size() ? m_frames[i] : 20;
            for (size_t c = 0; c < frames; c++){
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

    const std::vector<size_t> m_frames;
    const BattleFormat m_format;
    const std::vector<std::string> m_opponent_team;
    const std::string m_expected;
};

//  Every Pokemon of the opponent fainted, but the game doesn't say who won. The battle is over after a
//  while, but not as long as there is a menu: then this missed something.
class Test_MatchWatcher_Faints : public ImageUnitTest{
public:
    //  `menu`: the menu of a turn, in Singles.
    Test_MatchWatcher_Faints(const std::string& menu)
        : ImageUnitTest("PokemonChampions::MatchWatcher - Faints", {menu})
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

        for (WallClock end = now + 2 * RESULT_DELAY; now < end; now += 500ms){
            if (watcher.process_frame(images[0], now)){
                return "The match is over during a turn.";
            }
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
    database.add<Test_MatchWatcher>(
        "Singles", std::vector<std::string>{
            FOLDER + "Popup_English_1.png", FOLDER + "Singles_1.png", FOLDER + "Text_English_2.png",
            FOLDER + "Text_English_4.png", FOLDER + "Text_English_1.png", FOLDER + "Singles_2.png",
            FOLDER + "Text_English_3.png", FOLDER + "Singles_3.png",
        },
        BattleFormat::SINGLES, std::vector<std::string>{"ninetales-alola", "ampharos", "ceruledge"},
        "Heatran floats in the air with its Air Balloon!  [item-revealed air-balloon: own heatran]\n"
        "Heatran's Air Balloon  [item-used: own heatran, air-balloon]\n"
        "Your Heatran: 198/198 (100%)\n"
        "Opponent's Alolan Ninetales: 100%\n"
        "===== Turn 1 =====\n"
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Heatran: 198/198 (100%) | Items: Air Balloon\n"
        "Opponent's side:\n"
        "  > Alolan Ninetales: 100%\n"
        "    Ampharos: not seen yet\n"
        "    Ceruledge: not seen yet\n"
        "\n"
        "Heatran used Flash Cannon!  [move-used: own heatran, flash-cannon]\n"
        "The opposing Ampharos has Mega Evolved into Mega Ampharos!  [mega-evolved: opponent ampharos, ampharos]\n"
        "The opposing Ampharos began charging power!  [other (BTL_STRID_SET_Juuden_E): opponent ampharos]\n"
        "Your Heatran: 198/198 (100%) -> 36/198 (18%)\n"
        "Opponent's Mega Ampharos: 42%\n"
        "===== Turn 2 =====\n"
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Heatran: 36/198 (18%) | Moves: Flash Cannon | Items: Air Balloon\n"
        "Opponent's side:\n"
        "  > Mega Ampharos: 42%\n"
        "    Alolan Ninetales: 100%\n"
        "    Ceruledge: not seen yet\n"
        "\n"
        "A critical hit!  [critical-hit]\n"
        "Your Heatran: 36/198 (18%) -> fainted\n"
        "Opponent's Mega Ampharos: 42% -> 15%\n"
        "Your Gallade: 169/169 (100%)\n"
    );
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
    //  The plate goes away right after the HP bar stops moving.
    database.add<Test_MatchWatcher>(
        "Short plate", std::vector<std::string>{FOLDER + "Doubles_6.png", FOLDER + "Text_English_9.png"},
        BattleFormat::DOUBLES, std::vector<std::string>{},
        "It hurt itself in its confusion!  [damaged confusion]\n"
        "The opposing Ditto transformed into Staraptor!  [transformed: opponent ditto, own staraptor]\n"
        "Your Regidrago: 86/277 (31%)\n",
        std::vector<size_t>{3, 20}
    );
    //  Regenerator healed it while it wasn't on the field. Its plate only shows up right before it is hit.
    database.add<Test_MatchWatcher>(
        "Healed before it was sent out", std::vector<std::string>{
            FOLDER + "Singles_9.png", FOLDER + "Text_English_11.png", FOLDER + "Singles_10.png", FOLDER + "Singles_11.png",
        },
        BattleFormat::SINGLES, std::vector<std::string>{"slowking-galar"},
        "Opponent's Galarian Slowking: 36%\n"
        "The Trainer sent out Slowking!  [sent-out: opponent slowking]\n"
        "Opponent's Galarian Slowking: 36% -> 69%\n"
        "Opponent's Galarian Slowking: 69% -> 15%\n",
        std::vector<size_t>{10, 20, 1, 10}
    );
    //  The end of the HP bar flickers.
    database.add<Test_MatchWatcher>(
        "Flickering HP bar", std::vector<std::string>{
            FOLDER + "Singles_7.png", FOLDER + "Singles_8.png", FOLDER + "Singles_7.png",
            FOLDER + "Singles_8.png", FOLDER + "Singles_7.png", FOLDER + "Singles_8.png",
        },
        BattleFormat::SINGLES, std::vector<std::string>{},
        "It's not very effective...  [effectiveness not-very-effective]\n"
        "Your Gliscor: 168/182 (92%)\n",
        std::vector<size_t>{2, 2, 2, 2, 2, 2}
    );
    //  The move is chosen while the menu is still moving in. The images are from different battles.
    database.add<Test_MatchWatcher>(
        "Short menu", std::vector<std::string>{FOLDER + "Singles_6.png", FOLDER + "Text_English_2.png"},
        BattleFormat::SINGLES, std::vector<std::string>{},
        "Your Empoleon: 133/191 (70%)\n"
        "Opponent's Male Indeedee: 28%\n"
        "===== Turn 1 =====\n"
        "Weather: none | Terrain: psychic 1/5\n"
        "Your side:\n"
        "  > Empoleon: 133/191 (70%)\n"
        "Opponent's side:\n"
        "  > Male Indeedee: 28%\n"
        "\n"
        "Heatran used Flash Cannon!  [move-used: own heatran, flash-cannon]\n",
        std::vector<size_t>{2, 20}
    );
    //  It is only logged once, even if something covers it for a while. The screen of the last image is opened
    //  from the menu.
    database.add<Test_MatchWatcher>(
        "Required switch", std::vector<std::string>{
            FOLDER + "Text_English_3.png", FOLDER + "RequiredSwitch_1.png", FOLDER + "Singles_4.png",
            FOLDER + "RequiredSwitch_1.png", FOLDER + "OptionalSwitch_1.png",
        },
        BattleFormat::SINGLES, std::vector<std::string>{},
        "A critical hit!  [critical-hit]\n"
        "Your Heatran: fainted\n"
        "You have to choose the next Pokemon.  [switch-required]\n"
        "It's super effective!  [effectiveness super-effective]\n"
        "Opponent's Ceruledge: fainted\n"
    );
    //  The images are from different battles.
    database.add<Test_MatchWatcher>(
        "Doubles", std::vector<std::string>{FOLDER + "Doubles_2.png", FOLDER + "Doubles_1.png"},
        BattleFormat::DOUBLES, std::vector<std::string>{"metagross", "whimsicott"},
        "Opponent's Gengar: 100%\n"
        "Opponent's Ditto: 100%\n"
        "Your Alolan Ninetales: 26/158 (16%), sleep\n"
        "Your Mega Staraptor: 85/164 (52%)\n"
        "Your Alolan Ninetales: 26/158 (16%), sleep -> 158/158 (100%)\n"
        "Your Male Basculegion: 197/197 (100%)\n"
        "Opponent's Mega Metagross: 100%\n"
        "Opponent's Whimsicott: 100%\n"
        "===== Turn 1 =====\n"
        "Weather: snow 4/5 | Terrain: none\n"
        "Your side:\n"
        "  > Alolan Ninetales (left): 158/158 (100%)\n"
        "  > Male Basculegion (right): 197/197 (100%)\n"
        "    Mega Staraptor: 85/164 (52%)\n"
        "Opponent's side:\n"
        "  > Mega Metagross (left): 100%\n"
        "  > Whimsicott (right): 100%\n"
        "    Gengar: 100%\n"
        "    Ditto: 100%\n"
        "\n"
    );
}


}
}
}
