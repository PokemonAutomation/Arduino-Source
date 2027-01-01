/*  Video Overlay Drawer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Renders a `VideoOverlaySession` into an `ImageRGB32` with the same look
 *  as `VideoOverlayWidget`, but onto a raw pixel buffer instead of a widget.
 *  It also holds the individual overlay rendering steps, which
 *  `VideoOverlayWidget` calls from its `paintEvent()`.
 *
 */

#include <QPainter>
#include <vector>
#include "Common/Cpp/ImageResolution.h"
#include "CommonFramework/ImageTypes/ImageRGB32_Qt.h"
#include "CommonFramework/VideoPipeline/VideoOverlaySession.h"
#include "CommonFramework/VideoPipeline/VideoOverlayTypes.h"
#include "CommonFramework/VideoPipeline/Backends/VideoFrameBufferCache.h"
#include "VideoOverlayDrawer.h"

namespace PokemonAutomation{



//  Render overlay stats.
constexpr double STATS_ROW_HEIGHT = 0.025;
constexpr double STATS_TEXT_SIZE = 0.018;

QRect overlay_stats_rect(size_t stats, int width, int height){
    int start_x = (int)(width * 0.78);
    return QRect(
        start_x,
        0,
        width - start_x,
        (int)(height * (stats * STATS_ROW_HEIGHT + 0.02))
    );
}

void render_overlay_stats(
    QPainter& painter, const std::vector<OverlayStatSnapshot>& lines,
    const QFont& font, int width, int height
){
    QColor box_color(10, 10, 10, 200);
    painter.setPen(box_color);

    const QRect box = overlay_stats_rect(lines.size(), width, height);
    int start_x = box.x();

    painter.fillRect(box, box_color);

    size_t c = 0;
    for (const auto& stat : lines){
        painter.setPen(QColor((uint32_t)stat.color));

        QFont text_font = font;
        text_font.setPointSizeF(height * STATS_TEXT_SIZE);
        painter.setFont(text_font);

        int x = start_x + width * 0.01;
        int y = height * ((c + 1) * STATS_ROW_HEIGHT + 0.005);

        painter.drawText(QPoint(x, y), QString::fromStdString(stat.text));

        c++;
    }
}

//  Render overlay boxes.
void render_overlay_boxes(
    QPainter& painter, const std::vector<OverlayBox>& boxes,
    const QFont& font, int width, int height
){
    for (const auto& item : boxes){
        QColor color = QColor((uint32_t)item.color);
        painter.setPen(color);

        //  Compute coordinates. Clip so that it stays in-bounds.
        int xmin = std::max((int)(width * item.box.x + 0.5), 1);
        int ymin = std::max((int)(height * item.box.y + 0.5), 1);
        int xmax = std::min(xmin + (int)(width * item.box.width + 0.5), width - 1);
        int ymax = std::min(ymin + (int)(height * item.box.height + 0.5), height - 1);

        painter.drawRect(
            xmin + 1,   //  Qt displays these slightly off-center.
            ymin + 1,   //  Correct for it here.
            xmax - xmin,
            ymax - ymin
        );


        //  Draw the label.

        if (item.label.empty()){
            continue;
        }

        QString text = QString::fromStdString(item.label);

        QFont text_font = font;
        text_font.setPointSizeF((int)(height * 0.015));
        painter.setFont(text_font);

        QRect br = painter.boundingRect(0, 0, width, height, 0, text);

        int padding_width = (int)(width * 0.005);
        int padding_height = (int)(height * 0.004);

        int box_height = 3*padding_height + (int)(height * 0.02);
        int box_width  = 2*padding_width + br.width();

        if (ymin - box_height < 0){
            ymin += box_height;
        }

        painter.fillRect(
            xmin,
            std::max(ymin - box_height, 0),
            box_width,
            box_height,
            color
        );

        uint32_t red = ((uint32_t)item.color >> 16) & 0xff;
        uint32_t green = ((uint32_t)item.color >> 8) & 0xff;
        uint32_t blue = ((uint32_t)item.color >> 0) & 0xff;

        double brightness = 0.299*red + 0.587*green + 0.114*blue;
        if (brightness > 128){
            painter.setPen(QColor(0xff000000));
        }else{
            painter.setPen(QColor(0xffffffff));
        }

        painter.drawText(QPoint(xmin + padding_width, ymin - 2*padding_height), text);
    }
}

//  Render overlay texts.
void render_overlay_text(
    QPainter& painter, const std::vector<OverlayText>& texts,
    const QFont& font, int width, int height
){
    for (const auto& item: texts){
        painter.setPen(QColor((uint32_t)item.color));
        QFont text_font = font;
        text_font.setPointSizeF(item.font_size * height / 100.0);
        painter.setFont(text_font);

        const int xmin = std::max((int)(width * item.x + 0.5), 1);
        const int ymin = std::max((int)(height * item.y + 0.5), 1);

        painter.drawText(QPoint(xmin, ymin), QString::fromStdString(item.message));
    }
}

//  Render overlay images.
void render_overlay_images(
    QPainter& painter, const std::vector<OverlayImage>& images,
    int width, int height
){
    const double dw = static_cast<double>(width);
    const double dh = static_cast<double>(height);

    for (const auto& image_overlay: images){
        QImage q_image = to_QImage_ref(image_overlay.image);
        //  source rect is the entire portion of the q_image, in pixel units
        QRectF source_rect(0.0, 0.0, static_cast<double>(q_image.width()), static_cast<double>(q_image.height()));
        //  build a target_rect. target_rect is what region the overlay image should appear inside the overlay viewport.
        //  target_rect is in pixel units of the viewport
        const double target_start_x = dw * image_overlay.box.x;
        const double target_start_y = dh * image_overlay.box.y;
        const double target_width = dw * image_overlay.box.width;
        const double target_height = dh * image_overlay.box.height;
        QRectF target_rect(target_start_x, target_start_y, target_width, target_height);
        painter.drawImage(target_rect, q_image, source_rect);
    }
}

//  Render overlay log lines.
void render_overlay_log(
    QPainter& painter, const std::vector<OverlayLogLine>& log,
    const QFont& font, int width, int height
){
    if (log.empty()){
        return;
    }

    const double LOG_MIN_X = 0.025;
    const double LOG_WIDTH = 0.35;
    const double LOG_FONT_SIZE = 0.04;
    const double LOG_LINE_SPACING = 0.04;
    const double LOG_BORDER_X = 0.009;
    const double LOG_BORDER_Y = 0.016;
    const double LOG_MAX_Y = 0.95;

    const double log_bg_height = VideoOverlaySession::LOG_MAX_LINES * LOG_LINE_SPACING + 2*LOG_BORDER_Y;

    //  Draw the box.
    {
        //  set a semi-transparent dark color so that user can see the log lines while can also see
        //  vaguely the video stream content behind it
        QColor box_color(10, 10, 10, 200); //  r=g=b=10, alpha=200
        painter.setPen(box_color);
        const int xmin = std::max((int)(width * LOG_MIN_X + 0.5), 1);
        const int ymin = std::max((int)(height * (LOG_MAX_Y - log_bg_height) + 0.5), 1);
        const int box_width = (int)(width * LOG_WIDTH + 0.5);
        const int box_height = (int)(height * log_bg_height + 0.5);
        painter.fillRect(xmin, ymin, box_width, box_height, box_color);
    }

    //  Draw the text lines.
    double x = LOG_MIN_X + LOG_BORDER_X;
    double y = LOG_MAX_Y - LOG_BORDER_Y;
    for (const OverlayLogLine& item: log){
        painter.setPen(QColor((uint32_t)item.color));
        QFont text_font = font;
        text_font.setPointSizeF(height * LOG_FONT_SIZE);
        painter.setFont(text_font);

        const int xmin = std::max((int)(width * x + 0.5), 1);
        const int ymin = std::max((int)(height * y + 0.5), 1);

        painter.drawText(QPoint(xmin, ymin), QString::fromStdString(item.message));

        y -= LOG_LINE_SPACING;
    }
}



ImageRGB32 draw_overlay(
    VideoOverlaySession& session, Resolution resolution, const QFont& font
){
    //  Take the pixel buffer from the frame buffer cache, which reuses a
    //  block of this resolution across calls instead of allocating a new
    //  one each time.
    ImageRGB32 image = VideoFrameBufferCache::instance().make(resolution);
    if (!image){
        return image;
    }

    const int width = (int)image.width();
    const int height = (int)image.height();

    //  Start fully transparent, so that only the pixels the overlay draws
    //  are visible when the image is composited over the video.
    image.fill(0);

    //  Paint onto the image through a non-owning `QImage` that wraps the
    //  image's buffer. The buffer lives on in `image`.
    QImage target(
        (uchar*)image.data(), width, height, (int)image.bytes_per_row(),
        QImage::Format_ARGB32
    );

    {
        QPainter painter(&target);

        //  Take copies of the session content once, so the render below is
        //  consistent even if the session changes while rendering.
        const std::vector<OverlayBox> boxes         = session.boxes();
        const std::vector<OverlayText> texts        = session.texts();
        const std::vector<OverlayImage> images      = session.images();
        const std::vector<OverlayLogLine> log       = session.log_texts();
        const std::vector<OverlayStatSnapshot> stats = session.stats();

        //  The order here is important since the latter ones will go on top
        //  of the earlier ones.
        if (session.enabled_images()){
            render_overlay_images(painter, images, width, height);
        }
        if (session.enabled_boxes()){
            render_overlay_boxes(painter, boxes, font, width, height);
        }
        if (session.enabled_text()){
            render_overlay_text(painter, texts, font, width, height);
        }
        if (session.enabled_log()){
            render_overlay_log(painter, log, font, width, height);
        }
        if (session.enabled_stats()){
            render_overlay_stats(painter, stats, font, width, height);
        }

        painter.end();
    }

    return image;
}




}