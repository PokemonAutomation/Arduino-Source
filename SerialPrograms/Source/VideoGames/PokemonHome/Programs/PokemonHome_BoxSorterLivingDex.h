/*  Home Box Sorter Living Dex
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonHome_BoxSorterLivingDex_H
#define PokemonAutomation_PokemonHome_BoxSorterLivingDex_H

#include <optional>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/PathOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_CollectedPokemonInfo.h"
#include "Pokemon/Pokemon_Types.h"
#include "Pokemon/Pokemon_BoxCursor.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{
using namespace Pokemon;

//  Throws ParseException with the file and entry location if the template is invalid.
void validate_living_dex_template(const JsonValue& json, const std::string& path);

struct LivingDexEntry{
    std::string species_slug;
    std::string form_slug;
    uint16_t nat_id;
    PokemonType primary_type;
    PokemonType secondary_type;
    std::string slug;
    bool has_gender_difference;

    //  An empty reason means the candidate fits this slot and all active filters.
    std::string mismatch_reason(
        const CollectedPokemonInfo& pokemon, bool shiny,
        const std::optional<std::string>& normalized_ot_name
    ) const;
};

class BoxSorterLivingDex_Descriptor : public SingleSwitchProgramDescriptor{
public:
    BoxSorterLivingDex_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};

class BoxSorterLivingDex : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = BoxSorterLivingDex_Descriptor;
    ~BoxSorterLivingDex();
    BoxSorterLivingDex();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    enum class LivingDexStyle{
        SORTED_BY_FORMS,
        SORTED_BY_SPECIES,
        AJP_FINAL_FORM,
        AJP_FINAL_FORM_FORM,
        AJP_LIVING,
        AJP_LIVING_FORM,
        AJP_LIVING_FORM_LITE,
        POKEPC_FULLY_SORTED,
        POKEPC_FULLY_SORTED_MINIMAL,
        POKEPC_GROUPED_BALANCED,
        POKEPC_GROUPED_REGION,
        POKEPC_SORTED_SPECIES,
        POKEPC_SORTED_SPECIES_MINIMAL,
        POKEPC_SPECIES_FIRST,
        CUSTOM,
    };

    virtual void on_config_value_changed(void* object) override;

    //  Working boxes
    SimpleIntegerOption<uint16_t> LIVING_DEX_START_BOX;
    SimpleIntegerOption<uint16_t> REJECT_BOX_START;
    SimpleIntegerOption<uint16_t> REJECT_BOX_END;

    //  Living dex style.
    EnumDropdownOption<LivingDexStyle> LIVING_DEX_STYLE;
    PathOption CUSTOM_DEX_FILE;

    //  Dex filters
    BooleanCheckBoxOption SHINY_DEX;
    OCR::LanguageOCROption OT_NAME_LANGUAGE;
    StringOption OT_NAME;

    //  Setup options
    StringOption OUTPUT_FILE;
    BooleanCheckBoxOption DRY_RUN;
    BooleanCheckBoxOption VERIFY_SORT;
    EventNotificationsOption NOTIFICATIONS;
};

}
}
}
#endif //  PokemonAutomation_PokemonHome_BoxSorterLivingDex_H
