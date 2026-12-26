/*  Battle Menu Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Detect that it is your turn to choose what a Pokemon does. This doesn't depend on the language.
 *
 *  In doubles, you choose for one Pokemon at a time. `BattlePokemon::selecting` tells for which.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleMenuDetector_H
#define PokemonAutomation_PokemonChampions_BattleMenuDetector_H

#include <chrono>
#include "CommonTools/VisualDetector.h"

namespace PokemonAutomation{

class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


//  The first menu, with the two round buttons "Fight" and "Pokemon".
class BattleCommandDetector : public StaticScreenDetector{
public:
    enum class Selected{
        NONE,
        FIGHT,
        POKEMON,
    };

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

    //  The button that the cursor is on. `NONE` if the last screen wasn't this menu.
    Selected selected() const{ return m_selected; }

private:
    Selected m_selected = Selected::NONE;
};
class BattleCommandWatcher : public DetectorToFinder<BattleCommandDetector>{
public:
    BattleCommandWatcher(std::chrono::milliseconds duration = std::chrono::milliseconds(250))
        : DetectorToFinder("BattleCommandWatcher", duration)
    {}
};


//  The list of moves, after you choose "Fight".
class BattleMoveSelectDetector : public StaticScreenDetector{
public:
    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

    //  The move that the cursor is on, from 0 to 3. -1 if the last screen wasn't this menu.
    int selected() const{ return m_selected; }

private:
    int m_selected = -1;
};
class BattleMoveSelectWatcher : public DetectorToFinder<BattleMoveSelectDetector>{
public:
    BattleMoveSelectWatcher(std::chrono::milliseconds duration = std::chrono::milliseconds(250))
        : DetectorToFinder("BattleMoveSelectWatcher", duration)
    {}
};


//  Either of the menus above: it is your turn.
class BattleTurnDetector : public StaticScreenDetector{
public:
    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

    const BattleCommandDetector& command() const{ return m_command; }
    const BattleMoveSelectDetector& move_select() const{ return m_move_select; }

private:
    BattleCommandDetector m_command;
    BattleMoveSelectDetector m_move_select;
};
class BattleTurnWatcher : public DetectorToFinder<BattleTurnDetector>{
public:
    BattleTurnWatcher(std::chrono::milliseconds duration = std::chrono::milliseconds(250))
        : DetectorToFinder("BattleTurnWatcher", duration)
    {}
};


void add_tests_BattleMenuDetector(UnitTestDatabase& database);


}
}
}
#endif
