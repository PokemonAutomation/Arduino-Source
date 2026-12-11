/*  Camera Matching Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoPipeline_CameraMatching_Tests_H
#define PokemonAutomation_VideoPipeline_CameraMatching_Tests_H

class UnitTestDatabase;

namespace PokemonAutomation{


//  Tests for match_camera() and for saving/loading a camera descriptor.
void add_tests_CameraMatching(UnitTestDatabase& database);



}
#endif
