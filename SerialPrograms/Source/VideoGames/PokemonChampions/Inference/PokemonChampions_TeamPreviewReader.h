/*  Team Preview Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonChampions_TeamPreviewReader_H
#define PokemonAutomation_PokemonChampions_TeamPreviewReader_H

#include <array>
#include <optional>
#include <string>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"
#include "PokemonChampions_BattleFormatReader.h"

namespace PokemonAutomation{

class ImageViewRGB32;
class Logger;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


constexpr size_t TEAM_PREVIEW_SLOTS = 6;


//  The opponent's slot boxes, from top to bottom.
//  Each box is the square the Pokemon's menu sprite is drawn in.
ImageFloatBox opponent_sprite_box(size_t slot);


//  Read the form slug of each of the opponent's Pokemon, using the sprites in
//  PokemonChampions/MenuSprites.png. A slot that can't be read is an empty string.
//  A shiny Pokemon is reported with the slug of its normal form.
std::array<std::string, TEAM_PREVIEW_SLOTS> read_opponent_team(
    Logger& logger,
    const ImageViewRGB32& screen
);

struct TeamPreview{
    BattleFormat format = BattleFormat::UNKNOWN;
    //  See read_opponent_team().
    std::array<std::string, TEAM_PREVIEW_SLOTS> opponent_team;
};

//  Returns nothing if this isn't the team preview screen. The sprites also tell, because other screens can
//  have a "3" or a "4" where read_battle_format() looks for it.
std::optional<TeamPreview> read_team_preview(Logger& logger, const ImageViewRGB32& screen);

//  Display name of a slug returned by read_opponent_team(), e.g. "Wash Rotom" or "Garchomp".
std::string champions_form_display_name(const std::string& slug);


//  Wait for a team preview. This stops the inference session.
//  The sprites slide in, and reading them is slow. So use this with a period of around 500 ms.
class TeamPreviewWatcher : public VisualInferenceCallback{
public:
    TeamPreviewWatcher(Logger& logger);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    //  Only use these when the inference session is over.
    const TeamPreview& preview() const{ return m_preview; }
    const ImageRGB32& screen() const{ return m_screen; }

private:
    Logger& m_logger;
    TeamPreview m_preview;
    ImageRGB32 m_screen;
};



void add_tests_TeamPreviewReader(UnitTestDatabase& database);


}
}
}
#endif
