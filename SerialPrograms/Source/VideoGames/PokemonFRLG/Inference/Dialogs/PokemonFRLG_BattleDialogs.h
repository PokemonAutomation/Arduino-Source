/*  Battle Dialog Detectors
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonFRLG_BattleDialogs_H
#define PokemonAutomation_PokemonFRLG_BattleDialogs_H

#include <chrono>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonFramework/Language.h"
#include "CommonTools/VisualDetector.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"

namespace PokemonAutomation{
    class CancellableScope;
    class VideoFeed;
namespace NintendoSwitch{
namespace PokemonFRLG{




//  Battle dialog boxes are teal, similar to r/s/e
class BattleDialogDetector : public StaticScreenDetector{
public:
    BattleDialogDetector(Color color);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    ImageFloatBox m_dialog_top_box;
    ImageFloatBox m_dialog_right_box;

    ImageFloatBox m_dialog_top_jpn_box;
    ImageFloatBox m_dialog_right_jpn_box;
};
class BattleDialogWatcher : public DetectorToFinder<BattleDialogDetector>{
public:
    BattleDialogWatcher(Color color)
        : DetectorToFinder("BattleDialogWatcher", std::chrono::milliseconds(250), color)
    {}
};


//  Battle menu is a white box on the right with FIGHT/POKEMON/BAG/RUN
//  The dialog box with "what will POKEMON do?" is dark teal/navy
class BattleMenuDetector : public StaticScreenDetector{
public:
    BattleMenuDetector(Color color);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    ImageFloatBox m_menu_top_box;
    ImageFloatBox m_menu_right_box;
    ImageFloatBox m_dialog_top_box;
    ImageFloatBox m_dialog_right_box;

    ImageFloatBox m_menu_top_jpn_box;
    ImageFloatBox m_menu_right_jpn_box;
    ImageFloatBox m_dialog_top_jpn_box;
    ImageFloatBox m_dialog_right_jpn_box;
};
class BattleMenuWatcher : public DetectorToFinder<BattleMenuDetector>{
public:
    BattleMenuWatcher(Color color)
        : DetectorToFinder("BattleMenuWatcher", std::chrono::milliseconds(250), color)
    {}
};


//  Detect the red advancement arrow by filtering for red.
//  No red colored text in battle?
//  reuse the battledialog checks for the top and right
class AdvanceBattleDialogDetector : public StaticScreenDetector{
public:
    AdvanceBattleDialogDetector(Color color);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    ImageFloatBox m_dialog_box;
    ImageFloatBox m_dialog_top_box;
    ImageFloatBox m_dialog_right_box;

    ImageFloatBox m_dialog_jpn_box;
    ImageFloatBox m_dialog_top_jpn_box;
    ImageFloatBox m_dialog_right_jpn_box;
};
class AdvanceBattleDialogWatcher : public DetectorToFinder<AdvanceBattleDialogDetector>{
public:
    AdvanceBattleDialogWatcher(Color color)
        : DetectorToFinder("AdvanceBattleDialogWatcher", std::chrono::milliseconds(250), color)
    {}
};


//  Similar to BattleMenuDetector, but looks for the white of the Yes/No box when learning a new move
class BattleLearnDialogDetector : public StaticScreenDetector{
public:
    BattleLearnDialogDetector(Color color);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    ImageFloatBox m_menu_top_box;
    ImageFloatBox m_menu_right_box;
    ImageFloatBox m_dialog_top_box;
    ImageFloatBox m_dialog_right_box;
};
class BattleLearnDialogWatcher : public DetectorToFinder<BattleLearnDialogDetector>{
public:
    BattleLearnDialogWatcher(Color color)
        : DetectorToFinder("BattleLearnDialogWatcher", std::chrono::milliseconds(250), color)
    {}
};

class BattleOutOfPpDetector : public StaticScreenDetector{
public:
    BattleOutOfPpDetector(Color color);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    ImageFloatBox m_box;
    double m_area_ratio_threshold;
};
class BattleOutOfPpWatcher : public DetectorToFinder<BattleOutOfPpDetector>{
public:
    BattleOutOfPpWatcher(Color color)
        : DetectorToFinder("BattleOutOfPpWatcher", std::chrono::milliseconds(250), color)
    {}
};

enum class BattleLevelUpDialog{
    plus,
    stats,
    either
};

class BattleLevelUpDetector : public StaticScreenDetector{
public:
    BattleLevelUpDetector(Color color, BattleLevelUpDialog dialog_type, Language Language);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    BattleLevelUpDialog dialog_type;
    bool jpn;
    ImageFloatBox m_border_top_box;
    ImageFloatBox m_border_right_box;
    ImageFloatBox m_dialog_top_box;
    ImageFloatBox m_dialog_right_box;
    ImageFloatBox m_plus_box;
    ImageFloatBox m_plus_box_jpn;
};
class BattleLevelUpWatcher : public DetectorToFinder<BattleLevelUpDetector>{
public:
    BattleLevelUpWatcher(Color color, BattleLevelUpDialog dialog_type, Language language)
        : DetectorToFinder("BattleLevelUpWatcher", std::chrono::milliseconds(250), color, dialog_type, language)
    {}
};

void add_tests_AdvanceBattleDialogDetector(UnitTestDatabase& database);
void add_tests_BattleMenuDetector(UnitTestDatabase& database);


}
}
}

#endif
