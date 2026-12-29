/*  ML ONNX Proto Field
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <bit>
#include <format>
#include "Common/Cpp/Exceptions.h"
#include "ML_ONNXProtoField.h"

namespace PokemonAutomation{
namespace ML{


namespace{

//  Append an unsigned integer as a varint to the end of `out`.
void write_varint(std::string& out, uint64_t value){
    while (value >= 0x80){
        out += (char)((value & 0x7f) | 0x80);
        value >>= 7;
    }
    out += (char)value;
}

//  Append a `ProtoField` tag to the end of `out`.
void write_tag(std::string& out, uint32_t field_number, WireType type){
    write_varint(out, ((uint64_t)field_number << 3) | (uint8_t)type);
}

}   //  anonymous namespace


bool ProtoReader::next(ProtoField& field){
    if (m_pos >= m_data.size()){
        return false;
    }
    const size_t start = m_pos;
    const uint64_t tag = read_varint();
    field.number = (uint32_t)(tag >> 3);
    if (field.number == 0 || (tag >> 3) > UINT32_MAX){
        throw ParseException("Protobuf: invalid field number.");
    }
    field.varint = 0;
    field.payload = {};
    const uint8_t wire_type = uint8_t(tag & 0b111);
    switch (wire_type){
    case (uint8_t)WireType::VARINT:
        field.type = WireType::VARINT;
        field.varint = read_varint();
        break;
    case (uint8_t)WireType::FIXED64:
        field.type = WireType::FIXED64;
        field.payload = read_bytes(8);
        break;
    case (uint8_t)WireType::LENGTH_DELIMITED:
        field.type = WireType::LENGTH_DELIMITED;
        field.payload = read_bytes(read_varint());
        break;
    case (uint8_t)WireType::FIXED32:
        field.type = WireType::FIXED32;
        field.payload = read_bytes(4);
        break;
    default:
        //  3 and 4 are the deprecated "groups", which ONNX does not use.
        throw ParseException("Protobuf: unsupported wire type " +
            std::to_string(wire_type) + ".");
    }
    field.encoded = m_data.substr(start, m_pos - start);
    return true;
}

uint64_t ProtoReader::read_varint(){
    uint64_t value = 0;
    for (int shift = 0; shift < 64; shift += 7){
        if (m_pos >= m_data.size()){
            throw ParseException("Protobuf: data ends inside a varint.");
        }
        const uint8_t byte = (uint8_t)m_data[m_pos++];
        value |= (uint64_t)(byte & 0x7f) << shift;
        if ((byte & 0x80) == 0){
            return value;
        }
    }
    throw ParseException("Protobuf: varint is longer than 10 bytes.");
}

std::string_view ProtoReader::read_bytes(uint64_t bytes){
    if (bytes > m_data.size() - m_pos){
        throw ParseException("Protobuf: field is longer than the data left.");
    }
    std::string_view ret = m_data.substr(m_pos, (size_t)bytes);
    m_pos += (size_t)bytes;
    return ret;
}


void expect_wire_type(const ProtoField& field, WireType type, const char* what){
    if (field.type != type){
        throw ParseException(std::format("ONNX: wrong protobuf wire type for {}.", what));
    }
}

float read_float(const ProtoField& field){
    expect_wire_type(field, WireType::FIXED32, "a float");
    uint32_t bits = 0;
    for (int c = 0; c < 4; c++){
        //  Need to convert char into uint8_t first because char can be
        //  signed. If it's a negative char, when turned into uint32_t
        //  its top bits would all be 1s and become a very large uint32_t
        //  value.
        bits |= (uint32_t)(uint8_t)field.payload[c] << (8 * c);
    }
    return std::bit_cast<float>(bits);
}

void write_varint_field(std::string& out, uint32_t field_number, uint64_t value){
    write_tag(out, field_number, WireType::VARINT);
    write_varint(out, value);
}

void write_bytes_field(std::string& out, uint32_t field_number, std::string_view bytes){
    write_tag(out, field_number, WireType::LENGTH_DELIMITED);
    write_varint(out, bytes.size());
    out += bytes;
}

void write_float_field(std::string& out, uint32_t field_number, float value){
    write_tag(out, field_number, WireType::FIXED32);
    uint32_t bits = std::bit_cast<uint32_t>(value);
    for (int c = 0; c < 4; c++){
        out += (char)(bits & 0xff);
        bits >>= 8;
    }
}


}
}
