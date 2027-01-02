/*  Pokemon Champions Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Inference/PokemonChampions_BattleFormatReader.h"
#include "Inference/PokemonChampions_BattleHudReader.h"
#include "Inference/PokemonChampions_BattleTextParser.h"
#include "Inference/PokemonChampions_BattleTextReader.h"
#include "Inference/PokemonChampions_BattleTracker.h"
#include "Inference/PokemonChampions_FieldEffectReader.h"
#include "Inference/PokemonChampions_MatchWatcher.h"
#include "Inference/PokemonChampions_RequiredSwitchDetector.h"
#include "Inference/PokemonChampions_TeamPreviewReader.h"
#include "PokemonChampions_Tests.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{


void add_tests(UnitTestDatabase& database){
    add_tests_BattleFormatReader(database);
    add_tests_BattleHudReader(database);
    add_tests_BattleTextParser(database);
    add_tests_BattleTextReader(database);
    add_tests_BattleTracker(database);
    add_tests_FieldEffectReader(database);
    add_tests_MatchWatcher(database);
    add_tests_RequiredSwitchDetector(database);
    add_tests_TeamPreviewReader(database);
}


}
}
}
