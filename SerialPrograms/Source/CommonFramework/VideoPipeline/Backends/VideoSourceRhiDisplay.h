/*  Video Source RHI Display
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      Draws the frames of a VideoSource on the GPU with QRhi. Needs Qt 6.7.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoSourceRhiDisplay_H
#define PokemonAutomation_VideoPipeline_VideoSourceRhiDisplay_H

#include <QtGlobal>

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)

#include <functional>
#include "CommonFramework/VideoPipeline/VideoSource.h"
#include "VideoFrameRhiWidget.h"

namespace PokemonAutomation{


//  "report_rendered" is called on the GUI thread for each frame drawn. A source
//  passes a function that calls its `report_rendered_frame()`.
//  The source must outlive the display.
class VideoSourceRhiDisplay : public VideoFrameRhiWidget, private VideoFrameListener{
public:
    ~VideoSourceRhiDisplay();
    VideoSourceRhiDisplay(
        QWidget* parent,
        VideoSource& source,
        std::function<void()> report_rendered
    );

private:
    virtual void on_frame(std::shared_ptr<const VideoFrame> frame) override;
    virtual void on_frame_rendered() override;

private:
    VideoSource& m_source;
    std::function<void()> m_report_rendered;
};


}
#endif
#endif
