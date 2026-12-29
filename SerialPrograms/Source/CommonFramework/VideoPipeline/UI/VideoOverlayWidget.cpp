/*  Video Overlay
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <QPainter>
#include <QResizeEvent>
#include "CommonFramework/GlobalServices.h"
#include "VideoOverlayDrawer.h"
#include "VideoOverlayWidget.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{



//const ImageFloatBox ENTIRE_VIDEO(0.0, 0.0, 1.0, 1.0);



void VideoOverlayWidget::detach(){
    m_session.remove_content_listener(*this);
    global_watchdog().remove(*this);
}
VideoOverlayWidget::~VideoOverlayWidget(){
    detach();
}
VideoOverlayWidget::VideoOverlayWidget(QWidget& parent, VideoOverlaySession& session)
    : QWidget(&parent)
    , m_session(session)
    , m_boxes(std::make_shared<std::vector<OverlayBox>>(session.boxes()))
    , m_texts(std::make_shared<std::vector<OverlayText>>(session.texts()))
    , m_images(std::make_shared<std::vector<OverlayImage>>(session.images()))
    , m_log(std::make_shared<std::vector<OverlayLogLine>>(session.log_texts()))
//    , m_stats(nullptr)
    , m_stats_paint(
        "VideoOverlayWidget::paintEvent",
        "ms", 1000,
        std::chrono::seconds(10), 2000
    )
{
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_TransparentForMouseEvents);

//    m_boxes.insert(&ENTIRE_VIDEO);
    try{
        global_watchdog().add(*this, std::chrono::milliseconds(50));
        m_session.add_content_listener(*this);
    }catch (...){
        detach();
        throw;
    }
}

void VideoOverlayWidget::async_update(){
    //  by using QMetaObject::invokeMethod, we can call this->update() on a non-main thread
    //  without trigger Qt crash, as normally this->update() can only be called on the main
    //  thread.
    QMetaObject::invokeMethod(this, [this]{ this->update(); });
}

void VideoOverlayWidget::on_overlay_update_boxes(const std::shared_ptr<const std::vector<OverlayBox>>& boxes){
    WriteSpinLock lg(m_lock, "VideoOverlay::update_boxes()");
    m_boxes = boxes;
}
void VideoOverlayWidget::on_overlay_update_text(const std::shared_ptr<const std::vector<OverlayText>>& texts){
    WriteSpinLock lg(m_lock, "VideoOverlay::update_text()");
    m_texts = texts;
}
void VideoOverlayWidget::on_overlay_update_images(const std::shared_ptr<const std::vector<OverlayImage>>& images){
    WriteSpinLock lg(m_lock, "VideoOverlay::update_images()");
    m_images = images;
}

void VideoOverlayWidget::on_overlay_update_log(const std::shared_ptr<const std::vector<OverlayLogLine>>& logs){
    WriteSpinLock lg(m_lock, "VideoOverlay::update_log_text()");
    m_log = logs;
}
#if 0
void VideoOverlayWidget::update_log_background(const std::shared_ptr<const std::vector<VideoOverlaySession::Box>>& bg_boxes){
    WriteSpinLock lg(m_lock, "VideoOverlay::update_log_background()");
    m_log_text_bg_boxes = bg_boxes;
}
#endif

void VideoOverlayWidget::on_watchdog_timeout(){
    QMetaObject::invokeMethod(this, [this]{ this->update(); });
//    static int c = 0;
//    cout << "VideoOverlayWidget::on_watchdog_timeout(): " << c++ << endl;
}


void VideoOverlayWidget::resizeEvent(QResizeEvent* event){}

void VideoOverlayWidget::paintEvent(QPaintEvent*){
    WallClock time0 = current_time();

    QPainter painter(this);
    {
        WriteSpinLock lg(m_lock, "VideoOverlay::paintEvent()");

        //  The order here is important since the latter ones will go on top
        //  of the earlier ones.
        if (m_session.enabled_images()){
            render_overlay_images(painter, *m_images, this->width(), this->height());
        }
        if (m_session.enabled_boxes()){
            render_overlay_boxes(painter, *m_boxes, this->font(), this->width(), this->height());
        }
        if (m_session.enabled_text()){
            render_overlay_text(painter, *m_texts, this->font(), this->width(), this->height());
        }
        if (m_session.enabled_log()){
            render_overlay_log(painter, *m_log, this->font(), this->width(), this->height());
        }
        if (m_session.enabled_stats()){
            render_overlay_stats(painter, m_session.stats(), this->font(), this->width(), this->height());
        }
    }

    global_watchdog().delay(*this);

    WallClock time1 = current_time();
    uint32_t microseconds = (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(time1 - time0).count();
    m_stats_paint.report_data(m_session.logger(), microseconds);
}





#if 0
void VideoOverlayWidget::mousePressEvent(QMouseEvent* event){
    cout << "VideoOverlayWidget::mousePressEvent()" << endl;
    QWidget::mousePressEvent(event);
    double x = (double)event->pos().x() / this->width();
    double y = (double)event->pos().y() / this->height();
    m_session.on_mouse_press(x, y);
}
void VideoOverlayWidget::mouseReleaseEvent(QMouseEvent* event){
    QWidget::mouseReleaseEvent(event);
    double x = (double)event->pos().x() / this->width();
    double y = (double)event->pos().y() / this->height();
    m_session.on_mouse_release(x, y);
}
void VideoOverlayWidget::mouseMoveEvent(QMouseEvent* event){
    QWidget::mouseMoveEvent(event);
    double x = (double)event->pos().x() / this->width();
    double y = (double)event->pos().y() / this->height();
    m_session.on_mouse_move(x, y);
}
#endif





}
