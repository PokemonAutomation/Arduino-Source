/*  String Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_StringTools_H
#define PokemonAutomation_StringTools_H

#include <string>
#include <string_view>
#include <vector>

namespace PokemonAutomation{
namespace StringTools{


std::string replace(
    const std::string& str,
    const std::string& desired,
    const std::string& replace_with
);

//  Trim leading and trailing white spaces
std::string strip(const std::string& str);

//  Parse str to size_t. Return SIZE_MAX if parsing fails
size_t to_size_t(const std::string& str);

//  Break a string with a delimiter sub-string.
//  e.g. split("a; b; c", "; ") -> ["a", "b", "c"]
//  Note, if the string ends with a delimiter, the last element in the returned vector is an empty sub-string.
//  e.g. split("a; b; ", "; ") -> ["a", "b", ""]
std::vector<std::string> split(const std::string& str, const std::string& delimiter);
std::vector<std::string_view> split(const std::string_view& str, const std::string& delimiter);

//  Capitalize each word in str. Words are separated by space characters.
std::string capitalize(const std::string& str);
//  Uncapitalize each word in str. Words are separated by space characters.
std::string uncapitalize(const std::string& str);

//  Whether str ends with suffix, case-insensitively.
bool ends_with_ci(const std::string& str, const std::string& suffix);


}
}
#endif
