/*  Hyperspace Reward Option
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "VideoGames/PokemonLZA/Resources/PokemonLZA_HyperspaceRewardNames.h"
#include "PokemonLZA_HyperspaceRewardOption.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLZA{

StringSelectDatabase make_hyperspace_reward_database(){
    StringSelectDatabase ret;
    for (const auto& slug : HYPERSPACE_REWARD_SLUGS()){
        const HyperspaceRewardNames& data = get_hyperspace_reward_name(slug);
        ret.add_entry(StringSelectEntry(slug, data.display_name()));
    }
    return ret;
}
const std::shared_ptr<const StringSelectDatabase>& HYPERSPACE_REWARD_DATABASE(){
    static const std::shared_ptr<const StringSelectDatabase> database =
        std::make_shared<StringSelectDatabase>(make_hyperspace_reward_database());
    return database;
}


HyperspaceRewardCell::HyperspaceRewardCell(
    const std::string& default_slug
)
    : StringSelectCell(
        HYPERSPACE_REWARD_DATABASE(),
        LockMode::LOCK_WHILE_RUNNING,
        default_slug
    )
{}


}
}
}
