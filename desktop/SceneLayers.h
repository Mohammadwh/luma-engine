#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QVariantList>
#include <memory>

struct ScenePose;

struct SceneLayer {
    QImage image;
    QPointF center;
    QSizeF size;
    qreal rotation = 0;
    qreal opacity = 1;
    QPointF parallax;
    QString blend;
    // Spectrum ranges refer to the 64 bins of each output channel.
    int bandFrom = 0, bandTo = 64;
    qreal strength = 0;
    qreal audioScale(const QVariantList &spectrum) const;

    // Timelines hold only numeric keys and static transforms, never scripts.
    std::shared_ptr<const ScenePose> timeline;
    bool animated() const { return bool(timeline); }
    SceneLayer at(qreal seconds) const;
};

struct SceneLayers {
    QSizeF canvas;
    QColor background;
    QList<SceneLayer> layers;
    int skipped = 0;
    QString error;
    static SceneLayers load(const QString &absolutePath);
};
