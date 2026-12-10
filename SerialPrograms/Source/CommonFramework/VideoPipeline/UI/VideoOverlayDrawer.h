/*  Video Overlay Drawer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Renders the current content of a `VideoOverlaySession` into an
 *  `ImageRGB32` instead of painting it onto a widget. The image is fully
 *  transparent wherever the overlay draws nothing, and drawn pixels carry
 *  the overlay's own alpha, so compositing the image directly on top of a
 *  video frame of the same resolution produces the same effect as
 *  `VideoOverlayWidget` drawing on top of the video.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoOverlayDrawer_H
#define PokemonAutomation_VideoPipeline_VideoOverlayDrawer_H

#include <QFont>
#include "Common/Cpp/ImageResolution.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"

namespace PokemonAutomation{

class VideoOverlaySession;

//  Render the overlay content of `session` into a new `ImageRGB32` of
//  `resolution`. The pixel buffer comes from `VideoFrameBufferCache`, so
//  repeatedly rendering the same resolution reuses the same memory instead
//  of allocating a new buffer each time. The returned image owns its buffer
//  and can be kept or destroyed freely.
//
//  The rendering order and style match `VideoOverlayWidget::paintEvent()`:
//  overlay images first, then boxes, then texts, then log lines, then
//  stats, with the later ones on top of the earlier ones.
//
//  `font` is the base font whose point sizes get scaled by the image's
//  pixel height, the same way the widget scales its own widget font. It
//  defaults to a default-constructed `QFont`, which is the font a widget
//  with no font set would use.
ImageRGB32 VideoOverlayDrawer(
    VideoOverlaySession& session,
    Resolution resolution,
    const QFont& font = QFont()
);




}
#endif