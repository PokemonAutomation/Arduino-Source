/*  Unique Names
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_UniqueNames_H
#define PokemonAutomation_UniqueNames_H

#include <string>
#include <string_view>
#include <unordered_set>

namespace PokemonAutomation{


//  Make new names that don't clash with any name already in use.
//  First register every name already in use with `register_name()`. Then each call
//  to `make()` returns a name that is not in use yet, and registers it.
//  e.g. with "conv" and "conv_2" registered, `make("conv")` returns "conv_3" and
//  `make("relu")` returns "relu".
//  Used by `replace_hard_activations()` (ML_ONNXModelEditing.cpp) to name the nodes
//  and tensors it adds to an ONNX model.
class UniqueNames{
public:
    //  Register a name already in use, so `make()` never returns it.
    void register_name(std::string_view name);

    //  Return `base` if it is not in use yet, else the first of `base` + "_2",
    //  `base` + "_3", ... that is not in use. The returned name is registered.
    std::string make(const std::string& base);

private:
    std::unordered_set<std::string> m_used;
};


}
#endif
