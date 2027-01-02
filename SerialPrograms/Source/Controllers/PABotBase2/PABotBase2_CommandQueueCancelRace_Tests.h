/*  PABotBase2 Command Queue Cancellation Race Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PABotBase2_CommandQueueCancelRace_Tests_H
#define PokemonAutomation_PABotBase2_CommandQueueCancelRace_Tests_H

class UnitTestDatabase;

namespace PokemonAutomation{

class ThreadPool;

namespace PABotBase2{

void add_tests_CommandQueueCancelRace(UnitTestDatabase& database, ThreadPool& pool);

}
}

#endif