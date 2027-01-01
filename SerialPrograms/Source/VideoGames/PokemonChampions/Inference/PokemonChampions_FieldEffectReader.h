/*  Field Effect Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read the line at the top left of the screen while you choose what to do, e.g. "Snow   4/5".
 *  It shows the weather, the terrain, and the effects on the whole field and on your side, one after
 *  the other. Each one stays for about 3 seconds. It starts over when you open another menu.
 *
 */

#ifndef PokemonAutomation_PokemonChampions_FieldEffectReader_H
#define PokemonAutomation_PokemonChampions_FieldEffectReader_H

#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/Language.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"
#include "PokemonChampions_BattleTextParser.h"
#include "PokemonChampions_BattleTextReader.h"

namespace PokemonAutomation{

class Logger;
class ImageViewRGB32;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


struct FieldEffectTurns{
    FieldEffect effect;
    //  How many turns are left, with this one. 0 if the line doesn't say.
    int turns = 0;
    //  How many turns it lasts in total.
    int total_turns = 0;

    bool operator==(const FieldEffectTurns&) const = default;

    //  e.g. "weather snow: 4/5"
    std::string to_str() const;
};

ImageFloatBox field_effect_box();

//  Returns nothing if there is no effect on the screen, or if it is fading in or out.
std::optional<FieldEffectTurns> read_field_effect(
    Logger& logger, Language language, const ImageViewRGB32& screen
);


//  Read each effect when it shows up. This never stops the inference session.
//
//  `on_effect` is called from the thread that runs the inference.
class FieldEffectWatcher : public VisualInferenceCallback{
public:
    using EffectCallback = std::function<void(const FieldEffectTurns& effect, WallClock timestamp)>;

    FieldEffectWatcher(Logger& logger, Language language, EffectCallback on_effect);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

private:
    Logger& m_logger;
    const Language m_language;
    const EffectCallback m_on_effect;

    BattleTextStabilizer m_stabilizer;
};


void add_tests_FieldEffectReader(UnitTestDatabase& database);


}
}
}
#endif
