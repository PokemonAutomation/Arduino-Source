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

#include <QPainter>
#include <QFont>
#include <vector>
#include "Common/Cpp/ImageResolution.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayTypes.h"

namespace PokemonAutomation{

class VideoOverlaySession;

//  Render the overlay content of `session` into a new `ImageRGB32` of
//  `resolution`. The pixel buffer comes from `VideoFrameBufferCache`, so
//  repeatedly rendering the same resolution reuses the same memory instead
//  of allocating a new buffer each time. The returned image owns its buffer
//  and can be kept or destroyed freely.
//
//  Intended for a fixed resolution, such as the video's. `VideoFrameBufferCache`
//  keeps one pool of buffers per resolution and holds freed blocks for a minute
//  or more, so calling this at many varying resolutions, like the window size
//  during a resize drag, would park a pool of full-size buffers per resolution.
//
//  Safe to call off the GUI thread: painting onto a `QImage` needs no GUI, and
//  the session getters and the buffer cache lock internally.
//
//  The rendering order and style match `VideoOverlayWidget::paintEvent()`:
//  overlay images first, then boxes, then texts, then log lines, then
//  stats, with the later ones on top of the earlier ones.
//
//  `font` is the base font whose point sizes get scaled by the image's
//  pixel height, the same way the widget scales its own widget font. It
//  defaults to a default-constructed `QFont`, which is the font a widget
//  with no font set would use.
ImageRGB32 draw_overlay(
    VideoOverlaySession& session,
    Resolution resolution,
    const QFont& font = QFont()
);



//  The individual overlay rendering steps, shared by `draw_overlay()` and
//  `VideoOverlayWidget`. `draw_overlay()` calls them in the order below, and
//  each one draws its part of the overlay onto `painter`, which must target
//  the overlay's full `width` x `height` area.

//  Render the overlay images, scaled to their relative boxes.
void render_overlay_images(
    QPainter& painter, const std::vector<OverlayImage>& images,
    int width, int height
);
//  Render the overlay boxes and their labels.
void render_overlay_boxes(
    QPainter& painter, const std::vector<OverlayBox>& boxes,
    const QFont& font, int width, int height
);
//  Render the overlay texts.
void render_overlay_text(
    QPainter& painter, const std::vector<OverlayText>& texts,
    const QFont& font, int width, int height
);
//  Render the overlay log lines and their background.
void render_overlay_log(
    QPainter& painter, const std::vector<OverlayLogLine>& log,
    const QFont& font, int width, int height
);
//  The part of an overlay of this size that "render_overlay_stats()" draws on
//  for this many stats.
QRect overlay_stats_rect(size_t stats, int width, int height);
//  Render the overlay stats.
void render_overlay_stats(
    QPainter& painter, const std::vector<OverlayStatSnapshot>& stats,
    const QFont& font, int width, int height
);




}
#endif