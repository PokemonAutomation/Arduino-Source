/*  String Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_StringTools_H
#define PokemonAutomation_StringTools_H

#include <functional>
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

//  Concatenate the items, with the delimiter between them. This is the opposite of split().
//  `to_str` is called once for each item, in order, to turn it into a string.
//  e.g. join(std::vector<int>{1, 2, 3}, ", ", [](int x){ return std::to_string(x); }) -> "1, 2, 3"
template <typename Container, typename ToString>
std::string join(const Container& items, const std::string& delimiter, ToString&& to_str){
    std::string ret;
    bool first = true;
    for (const auto& item : items){
        if (!first){
            ret += delimiter;
        }
        first = false;
        ret += to_str(item);
    }
    return ret;
}
//  Same as above, but the items are already strings.
//  e.g. join(std::vector<std::string>{"a", "b", "c"}, "; ") -> "a; b; c"
template <typename Container>
std::string join(const Container& items, const std::string& delimiter){
    return join(items, delimiter, std::identity());
}

//  Capitalize each word in str. Words are separated by space characters.
std::string capitalize(const std::string& str);
//  Uncapitalize each word in str. Words are separated by space characters.
std::string uncapitalize(const std::string& str);

//  Whether str ends with suffix, case-insensitively.
bool ends_with_ci(const std::string& str, const std::string& suffix);


}
}
#endif
