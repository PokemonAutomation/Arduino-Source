/*  ML ONNX Field Numbers
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The protobuf field numbers of the ONNX messages used in
 *  ML_ONNXModelParsing.cpp and ML_ONNXModelEditing.cpp.
 *
 */

#ifndef PokemonAutomation_ML_ONNXFieldNumbers_H
#define PokemonAutomation_ML_ONNXFieldNumbers_H

#include <cstdint>

namespace PokemonAutomation{
namespace ML{


//  ONNX message field numbers, from onnx.proto (v1.18.0):
//  https://github.com/onnx/onnx/blob/v1.18.0/onnx/onnx.proto
//
//  The ONNX file is a hierarchy of ProtoFields:
//  - ModelProto, aka the entire model, made by two fields:
//    - MODEL_OPSET_IMPORT, OperatorSetIdProto, made by two fields:
//      - OPSET_DOMAIN
//      - OPSET_VERSION
//    - MODEL_GRAPH, GraphProto, a model graph made by four fields:
//      - GRAPH_NODE, NodeProto, a node in the model graph
//        - NODE_INPUT
//        - NODE_OUTPUT
//        - NODE_NAME
//        - NODE_OP_TYPE
//        - NODE_ATTRIBUTE
//        - NODE_DOMAIN
//      - GRAPH_INITIALIZER, a stored tensor (aka weights)
//        - TENSOR_DATA_TYPE
//        - TENSOR_NAME
//        - TENSOR_RAW_DATA
//      - GRAPH_INPUT, a graph input tensor
//        - VALUE_INFO_NAME, tensor name
//        - VALUE_INFO_TYPE
//          - TYPE_TENSOR
//            - TENSOR_TYPE_SHAPE
//              - SHAPE_DIM, a tensor dim
//                - DIM_PARAM, dim name
//                - DIM_VALUE, dim value
//      - GRAPH_OUTPUT
//        - VALUE_INFO_NAME
//        - VALUE_INFO_TYPE
//          - TYPE_TENSOR
//            - TENSOR_...

//  ModelProto
constexpr uint32_t MODEL_GRAPH          = 7;
constexpr uint32_t MODEL_OPSET_IMPORT   = 8;
//  OperatorSetIdProto
constexpr uint32_t OPSET_DOMAIN         = 1;
constexpr uint32_t OPSET_VERSION        = 2;
//  GraphProto
constexpr uint32_t GRAPH_NODE           = 1;
constexpr uint32_t GRAPH_INITIALIZER    = 5;
constexpr uint32_t GRAPH_INPUT          = 11;
constexpr uint32_t GRAPH_OUTPUT         = 12;
//  NodeProto
constexpr uint32_t NODE_INPUT           = 1;
constexpr uint32_t NODE_OUTPUT          = 2;
constexpr uint32_t NODE_NAME            = 3;
constexpr uint32_t NODE_OP_TYPE         = 4;
constexpr uint32_t NODE_ATTRIBUTE       = 5;
constexpr uint32_t NODE_DOMAIN          = 7;
//  AttributeProto
constexpr uint32_t ATTRIBUTE_NAME       = 1;
constexpr uint32_t ATTRIBUTE_FLOAT      = 2;
//  ValueInfoProto
constexpr uint32_t VALUE_INFO_NAME      = 1;
constexpr uint32_t VALUE_INFO_TYPE      = 2;
//  TypeProto
constexpr uint32_t TYPE_TENSOR          = 1;
//  TypeProto.Tensor
constexpr uint32_t TENSOR_TYPE_SHAPE    = 2;
//  TensorShapeProto
constexpr uint32_t SHAPE_DIM            = 1;
//  TensorShapeProto.Dimension
constexpr uint32_t DIM_VALUE            = 1;
constexpr uint32_t DIM_PARAM            = 2;
//  TensorProto
constexpr uint32_t TENSOR_DATA_TYPE     = 2;
constexpr uint32_t TENSOR_NAME          = 8;
constexpr uint32_t TENSOR_RAW_DATA      = 9;
//  TensorProto.DataType
constexpr uint64_t DATA_TYPE_FLOAT      = 1;


}
}
#endif
