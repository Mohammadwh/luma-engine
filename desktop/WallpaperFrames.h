#pragma once

#include <QPainter>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QVideoFrame>
#include <QVideoSink>

// Qt Multimedia's VideoOutput is a texture node. Qt Quick's software scene
// graph can decode its video and advance its clock without displaying a pixel.
// Paint frames from the existing sink in that backend only, without a second
// decoder, a polling timer or any copies in the normal accelerated session.
class WallpaperFrames final : public QObject {
    Q_OBJECT
    class Surface final : public QQuickPaintedItem {
    public:
        Surface(QQuickItem *parent, QVideoSink *sink) : QQuickPaintedItem(parent) {
            setObjectName("wallpaper-software-surface");
            const auto sync = [this,parent] { setSize(parent->size()); };
            connect(parent,&QQuickItem::widthChanged,this,sync);
            connect(parent,&QQuickItem::heightChanged,this,sync);
            sync();
            connect(sink,&QVideoSink::videoFrameChanged,this,[this](const QVideoFrame &next) {
                frame = next;
                update();
            });
            frame = sink->videoFrame();
        }
        void paint(QPainter *painter) override {
            if (!frame.isValid()) return;
            QVideoFrame::PaintOptions options;
            const auto aspect = parentItem()->property("softwareFit").toInt();
            options.aspectRatioMode = aspect == 1 ? Qt::KeepAspectRatio
                                    : aspect == 2 ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatioByExpanding;
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            frame.paint(painter, boundingRect(), options);
        }
    private:
        QVideoFrame frame;
    };
public:
    using QObject::QObject;
    Q_INVOKABLE void attach(QQuickItem *output, QVideoSink *sink) {
        if (output && sink && (QQuickWindow::sceneGraphBackend() == "software" ||
            (output->window() && output->window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software)))
            new Surface(output, sink);
    }
};
