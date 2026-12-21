#include "SceneSurface.h"
#include "SceneProject.h"
#include "SceneGpu.h"
#include "SceneArchive.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QFutureWatcher>
#include <QPainter>
#include <QPromise>
#include <QThreadPool>
#include <algorithm>
#include <cmath>

namespace {
struct PreparedScene {
    SceneLayers flat;
    QByteArray data;
    bool reactive = false;
};

PreparedScene prepare(const QString &path) {
    PreparedScene result;
    SceneArchive archive;
    if (!archive.open(path)) {
        result.flat.error = archive.error();
        return result;
    }
    const auto doc = QJsonDocument::fromJson(archive.read("scene.json", 8*1024*1024)).object();
    const auto scene = SceneGpu::load(archive, doc, &result.flat.skipped, &result.flat.error);
    if (!scene.isEmpty()) {
        result.data = QJsonDocument(scene).toJson(QJsonDocument::Compact);
        result.reactive = scene["reactive"].toBool();
    } else if (result.flat.error.isEmpty()) {
        result.flat = SceneLayers::load(path);
        result.reactive = std::any_of(result.flat.layers.cbegin(), result.flat.layers.cend(),
            [](const SceneLayer &layer){return layer.strength > 0;});
    }
    return result;
}
}

SceneSurface::SceneSurface(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    frames.setInterval(42);
    connect(&frames,&QTimer::timeout,this,&SceneSurface::tick);
    connect(this,&QQuickItem::visibleChanged,this,&SceneSurface::resume);
}

void SceneSurface::setFile(const QUrl &file) {
    if (file == source) return;
    frames.stop();
    source = file;
    const auto serial = ++ticket;
    scene = {};
    payload.clear();
    audio.clear();
    usesAudio = moving = false;
    position = goal = {};
    seconds = 0;
    emit fileChanged();
    emit changed();
    update();
    if (file.isEmpty()) return;
    const auto path = SceneProject::item(file).value("url").toUrl().toLocalFile();
    if (path.isEmpty()) {
        scene.error = "Choose a local Scene project, scene.json or PKG file.";
        emit changed();
        return;
    }

    // Decode on a bounded queue. Closing a preview invalidates the watcher
    // without waiting on disk I/O or touching the next wallpaper.
    static QThreadPool pool;
    pool.setMaxThreadCount(2);
    auto *watcher = new QFutureWatcher<PreparedScene>(this);
    connect(this, &QObject::destroyed, watcher, &QFutureWatcher<PreparedScene>::cancel);
    connect(watcher,&QFutureWatcher<PreparedScene>::finished,this,[this,watcher,serial] {
        watcher->deleteLater();
        if (serial != ticket || watcher->isCanceled()) return;
        const auto result = watcher->result();
        scene = result.flat;
        usesAudio = result.reactive;
        payload = result.data;
        if (gpu()) {
            emit changed();
            return;
        }
        if (scene.error.isEmpty() && (scene.canvas.isEmpty() || scene.layers.isEmpty()))
            scene.error = "No supported 2D layers found in this scene.";
        moving = std::any_of(scene.layers.cbegin(),scene.layers.cend(),[](const auto &layer){return layer.animated();});
        emit changed();
        resume();
        update();
    });
    QPromise<PreparedScene> promise;
    promise.start();
    watcher->setFuture(promise.future());
    pool.start([task = std::move(promise),path]() mutable {
        if (!task.isCanceled()) task.addResult(prepare(path));
        task.finish();
    });
}

void SceneSurface::spectrum(const QVariantList &bins) {
    if (!ready() || !usesAudio || bins == audio) return;
    audio = bins;
    update();
}

void SceneSurface::setFit(int fit) {
    if (sizing == fit) return;
    sizing = fit;
    emit fitChanged();
    update();
}

void SceneSurface::setPaused(bool paused) {
    if (stopped == paused) return;
    stopped = paused;
    emit pausedChanged();
    resume();
}

void SceneSurface::resume() {
    if (stopped || !isVisible() || !ready() || (!moving && goal == position)) {
        frames.stop();
        return;
    }
    if (!frames.isActive()) {
        clock.start();
        frames.start();
    }
}

void SceneSurface::pointer(qreal x, qreal y) {
    if (!ready() || stopped || width() <= 0 || height() <= 0) return;
    goal = {std::clamp(x*2/width()-1,-1.,1.),std::clamp(y*2/height()-1,-1.,1.)};
    resume();
}

void SceneSurface::tick() {
    seconds += std::min(qint64(200),clock.restart()) / 1000.;
    position += (goal-position) * .22;
    if ((goal-position).manhattanLength() < .002) {
        position = goal;
        if (!moving) frames.stop();
    }
    update();
}

void SceneSurface::paint(QPainter *p) {
    if (!ready()) return;
    const auto area = boundingRect();
    const auto size = scene.canvas;
    qreal sx = area.width()/size.width(), sy = area.height()/size.height();
    if (sizing != 2) sx = sy = sizing == 1 ? qMin(sx,sy) : qMax(sx,sy);
    p->fillRect(area, scene.background);
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->translate(area.center());
    p->scale(sx,sy);
    p->translate(-size.width()/2,-size.height()/2);
    p->setClipRect(QRectF({},size));
    for (const auto &base : scene.layers) {
        const auto layer = base.animated() ? base.at(seconds) : base;
        if (layer.opacity <= 0 || layer.image.isNull()) continue;
        p->save();
        p->setOpacity(std::clamp(layer.opacity, 0., 1.));
        if (layer.blend == "additive") p->setCompositionMode(QPainter::CompositionMode_Plus);
        if (layer.blend == "multiply") p->setCompositionMode(QPainter::CompositionMode_Multiply);
        if (layer.blend == "screen") p->setCompositionMode(QPainter::CompositionMode_Screen);
        p->translate(layer.center + QPointF(position.x()*layer.parallax.x(),position.y()*layer.parallax.y()));
        if (layer.rotation) p->rotate(layer.rotation);
        const auto zoom = layer.audioScale(audio);
        if (zoom != 1) p->scale(zoom, zoom);
        p->drawImage(QRectF(-layer.size.width()/2,-layer.size.height()/2,
                            layer.size.width(),layer.size.height()),layer.image);
        p->restore();
    }
}
