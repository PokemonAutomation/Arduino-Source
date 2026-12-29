/*  ML ONNX Proto Field
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read and write protobuf message fields in their wire format. An ONNX model file is
 *  a protobuf message, so ML_ONNXModelParsing.cpp and ML_ONNXModelEditing.cpp use this
 *  code to parse and edit ONNX models without linking the protobuf library.
 *  https://protobuf.dev/programming-guides/encoding/
 *
 */

#ifndef PokemonAutomation_ML_ONNXProtoField_H
#define PokemonAutomation_ML_ONNXProtoField_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace PokemonAutomation{
namespace ML{


//  Protobuf wire format
//
//  A protobuf message is a list of (potentially nested) fields.
//  Each field starts with a varint "tag": (field number << 3) | wire type.
//  The wire type says how the value is stored:
//    - VARINT: a variable-length integer, 7 bits per byte, low bits first. The top
//      bit of each byte says whether another byte follows. The "tag" itself is a
//      varint.
//    - FIXED64 / FIXED32: 8 / 4 bytes, little-endian (e.g. a float is FIXED32).
//    - LENGTH_DELIMITED: a varint byte count, then that many bytes. Strings, bytes,
//      embedded messages and packed repeated numbers use this.
enum class WireType : uint8_t{
    VARINT = 0,
    FIXED64 = 1,
    LENGTH_DELIMITED = 2,
    FIXED32 = 5,
};

//  One field of a protobuf message, as read by `ProtoReader`.
//  Each field starts with a varint "tag": (field number << 3) | wire type.
//  It is then followed with the real data stored, which can have four types.
//  See comments of `WireType` for details.
struct ProtoField{
    //  The field number, e.g. 7 for the graph field of an ONNX model (`ModelProto`).
    uint32_t number = 0;
    //  How the field value is stored, see `WireType`.
    WireType type = WireType::VARINT;
    //  The value of a `VARINT` field.
    uint64_t varint = 0;
    //  The raw bytes of a `FIXED32` / `FIXED64` field or the content of a
    //  `LENGTH_DELIMITED` field (without its length).
    std::string_view payload;
    //  The whole field as stored, tag included. Append it to an output
    //  message to copy the field unchanged.
    std::string_view encoded;
};

//  Read the fields of one protobuf message in order.
//  It does not copy any data: `ProtoField` points into the data given to the constructor.
class ProtoReader{
public:
    //  Read the fields of the message in `data`. `data` must stay valid while the
    //  fields read from it are used.
    explicit ProtoReader(std::string_view data)
        : m_data(data)
    {}

    //  Read the next field into `field`. Return false at the end of the message.
    //  Throws `ParseException` if the data is cut off or malformed.
    bool next(ProtoField& field);

private:
    //  Read one varint integer, aka a variable-length integer.
    //  It is 7 bits per byte, low bits first. The top bit of each byte says
    //  whether another byte follows.
    uint64_t read_varint();

    //  read the next `bytes` bytes as a `string_view`
    std::string_view read_bytes(uint64_t bytes);

    //  The message bytes given to the constructor.
    std::string_view m_data;
    //  Offset in `m_data` of the next byte to read.
    size_t m_pos = 0;
};

//  Throw `ParseException` if the wire type in `field` does not match `type`.
//  `what` names the field in the error message, e.g. "NodeProto.input".
void expect_wire_type(const ProtoField& field, WireType type, const char* what);

//  Read the float from a `FIXED32` field.
//  Throws `ParseException` if `field` is not a `FIXED32` field.
float read_float(const ProtoField& field);

//  Append a VARINT `ProtoField` to the end of `out`.
void write_varint_field(std::string& out, uint32_t field_number, uint64_t value);

//  Append a LENGTH_DELIMITED `ProtoField` to the end of `out`.
void write_bytes_field(std::string& out, uint32_t field_number, std::string_view bytes);

//  Append a FIXED32 `ProtoField` to the end of `out`.
void write_float_field(std::string& out, uint32_t field_number, float value);


}
}
#endif
