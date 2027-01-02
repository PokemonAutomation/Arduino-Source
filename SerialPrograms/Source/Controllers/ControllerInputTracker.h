/*  Controller Input Tracker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Controllers_ControllerInputTracker_H
#define PokemonAutomation_Controllers_ControllerInputTracker_H

#include <map>
#include "Common/Cpp/Concurrency/SpinLock.h"
#include "Common/Cpp/Time.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{

//  How long an input source's state stays live after its last update.
//  The input commands are issued with this duration, so a source that
//  stops updating within this window has had its inputs released.
constexpr Milliseconds CONTROLLER_INPUT_TRACKER_EXPIRATION = Milliseconds(2000);

//  Expired entries are kept around for this long past their expiration,
//  so that rapid presses that bounce between neutral and non-neutral reuse
//  the same map entries instead of reallocating them. The pruning happens
//  opportunistically while the live entries are being combined.
constexpr Milliseconds CONTROLLER_INPUT_TRACKER_RETENTION = Milliseconds(60000);


//  Tracks the states of all the ongoing input sources, keyed by the owner
//  stamped onto the ControllerInputState, and combines the live ones into
//  a single state while letting old ones age out.
//
//  StateType must define clear(), is_neutral(), and operator+=. The
//  operator+= defines how concurrent inputs are merged (see
//  ProControllerState and JoyconState).
//
//  The input sources deliver on different threads, so issue_state() may be
//  called concurrently and takes an internal lock. The critical sections
//  are very short, so a spinlock is used instead of a mutex.
template <typename StateType>
class ControllerInputTracker{
public:
    //  Push a new state from the specified owner.
    //  Write the combined state into "combined_state".
    void issue_state(
        StateType& combined_state,
        const void* input_source,
        const StateType& input_state
    ){
        WriteSpinLock lg(m_lock);

        WallClock now = current_time();

        Entry& entry = m_owners[input_source];
        entry.expiration = now + CONTROLLER_INPUT_TRACKER_EXPIRATION;
        entry.state = input_state;

        //  A neutral input doesn't erase the entry; it expires on its own
        //  and is pruned opportunistically below.

        //  Prune the entries that expired longer ago than the retention
        //  period, and combine the live ones.
        combined_state.clear();
        WallClock prune_before = now - CONTROLLER_INPUT_TRACKER_RETENTION;
        for (auto iter = m_owners.begin(); iter != m_owners.end(); ){
            if (iter->second.expiration < prune_before){
                iter = m_owners.erase(iter);
            }else{
                if (now < iter->second.expiration){
                    combined_state += iter->second.state;
                }
                ++iter;
            }
        }
    }

private:
    struct Entry{
        WallClock expiration;
        StateType state;
    };

    SpinLock m_lock;
    std::map<const void*, Entry> m_owners;
};


}
#endif