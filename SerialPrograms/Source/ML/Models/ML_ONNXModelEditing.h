/*  ML ONNX Model Editing
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Edit ONNX model files directly in their protobuf encoding, without linking the
 *  ONNX or protobuf libraries. Each edit takes the model info that
 *  `read_onnx_model_info()` in ML_ONNXModelParsing.h reads.
 *
 *  We need to edit the model on macOS since some ML operators (e.g. HardSwish
 *  and HardSigmoid) are not supported by macOS GPU backend CoreML. They can be
 *  replaced here to regain full GPU support of the model on macOS.
 *
 */

#ifndef PokemonAutomation_ML_ONNXModelEditing_H
#define PokemonAutomation_ML_ONNXModelEditing_H

#include <string>
#include <string_view>
#include "ML_ONNXModelParsing.h"

namespace PokemonAutomation{

class UnitTestDatabase;

namespace ML{


//  Replace every HardSwish and HardSigmoid node in a model with the same math
//  written with basic ops. Return the edited file bytes.
//
//  This is needed because ONNX Runtime 1.23's CoreML backend cannot run the two
//  operators on GPU. It would run them on the CPU and split the model into many
//  small CoreML pieces, making the model run slower than running entirely on the
//  CPU. After replacing those ops, CoreML can run the whole model, regaining GPU
//  speed boost.
//
//  Returns the model unchanged if it has neither operator, or if it uses an ONNX
//  operator set older than 11 (where we cannot use Clip to replace the ops).
std::string replace_hard_activations(
    std::string_view model_bytes,
    const OnnxModelInfo& model_info
);

void add_tests_ONNXModelEditing(UnitTestDatabase& database);


}
}
#endif
