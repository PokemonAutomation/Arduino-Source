/*  Video Source RHI Display
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "VideoSourceRhiDisplay.h"

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)

namespace PokemonAutomation{


VideoSourceRhiDisplay::~VideoSourceRhiDisplay(){
    m_source.remove_source_frame_listener(*this);
}
VideoSourceRhiDisplay::VideoSourceRhiDisplay(
    QWidget* parent,
    VideoSource& source,
    std::function<void()> report_rendered
)
    : VideoFrameRhiWidget(parent)
    , m_source(source)
    , m_report_rendered(std::move(report_rendered))
{
    source.add_source_frame_listener(*this);
}
void VideoSourceRhiDisplay::on_frame(std::shared_ptr<const VideoFrame> frame){
    this->set_frame(std::move(frame));
}
void VideoSourceRhiDisplay::on_frame_rendered(){
    m_report_rendered();
}


}
#endif
