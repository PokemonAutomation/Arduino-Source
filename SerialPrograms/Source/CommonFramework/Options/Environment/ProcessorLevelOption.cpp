/*  Processor Level Option
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <string>
#include <unordered_map>
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/CpuId/CpuId.h"
#include "Common/Cpp/Hardware/Hardware.h"
#include "CommonFramework/Logging/Logger.h"
#include "ProcessorLevelOption.h"

namespace PokemonAutomation{



size_t get_default_ProcessorLevel_index(){
    const std::vector<CpuCapabilityOption>& LEVELS = AVAILABLE_CAPABILITIES();
    size_t best = 0;
    for (size_t c = 0; c < LEVELS.size(); c++){
        if (LEVELS[c].available){
            best = c;
        }
    }
    return best;
}

std::string convert_legacy_slug(const std::string& saved_slug){
    static const std::unordered_map<std::string, std::string> LEGACY_SLUG_TO_CURRENT_SLUG{
        {"m1-neon", "arm64-neon"},
    };
    auto iter = LEGACY_SLUG_TO_CURRENT_SLUG.find(saved_slug);
    return iter == LEGACY_SLUG_TO_CURRENT_SLUG.end() ? saved_slug : iter->second;
}



ProcessorLevelOption::ProcessorLevelOption()
    : IntegerEnumDropdownOption(
        "<b>Processor Specific Optimization:</b><br>"
        "Note that this only applies to this binary. External dependencies may ignore this and use higher instructions anyway.",
        CAPABILITIES_DATABASE(),
        LockMode::LOCK_WHILE_RUNNING,
        get_default_ProcessorLevel_index()
    )
{
    set_global();
}
bool ProcessorLevelOption::set_value(size_t value){
    if (!IntegerEnumDropdownOption::set_value(value)){
        return false;
    }
    set_global(value);
    return true;
}
JsonValue ProcessorLevelOption::to_json() const{
    JsonObject obj;
    obj["Level"] = IntegerEnumDropdownOption::to_json();
    obj["ProcessorString"] = get_processor_name();
    return obj;
}
void ProcessorLevelOption::load_json(const JsonValue& json){
    const JsonObject* obj = json.to_object();
    if (obj == nullptr){
        return;
    }
    std::string processor_string = get_processor_name();
    global_logger_tagged().log("Processor String: " + processor_string);

    const std::string* saved_string = obj->get_string("ProcessorString");
    if (saved_string == nullptr){
        global_logger_tagged().log("No processor string saved.", COLOR_RED);
        return;
    }

    if (processor_string == *saved_string){
        global_logger_tagged().log("Processor string matches. Using stored processor level.", COLOR_BLUE);
        const JsonValue* value = obj->get_value("Level");
        const std::string* saved_slug = (value == nullptr ? nullptr : value->to_string());
        if (saved_slug != nullptr){
            IntegerEnumDropdownOption::load_json(convert_legacy_slug(*saved_slug));
        }
        set_global();
    }else{
        global_logger_tagged().log("Mismatched processor string. Will not load saved processor level.", COLOR_RED);
    }
}
void ProcessorLevelOption::set_global(){
    set_global(current_value());
}
void ProcessorLevelOption::set_global(size_t index){
    const auto& LIST = AVAILABLE_CAPABILITIES();
    if ((size_t)index >= LIST.size()){
        return;
    }
    CPU_CAPABILITY_CURRENT = LIST[index].features;
    global_logger_tagged().log(std::string("Processor capability set to: ") + LIST[index].display, COLOR_BLUE);
}






}
