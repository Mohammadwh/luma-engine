#pragma once
#include "SceneLayers.h"
#include <QElapsedTimer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QUrl>

class SceneSurface : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QUrl file READ file WRITE setFile NOTIFY fileChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int skipped READ skipped NOTIFY changed)
    Q_PROPERTY(bool gpu READ gpu NOTIFY changed)
    Q_PROPERTY(bool reactive READ reactive NOTIFY changed)
    Q_PROPERTY(int fit READ fit WRITE setFit NOTIFY fitChanged)
public:
    explicit SceneSurface(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;
    QUrl file() const { return source; }
    bool paused() const { return stopped; }
    int fit() const { return sizing; }
    bool ready() const { return !scene.layers.isEmpty() && error().isEmpty(); }
    QString error() const { return scene.error; }
    int skipped() const { return scene.skipped; }
    bool gpu() const { return !payload.isEmpty(); }
    bool reactive() const { return usesAudio; }
    QByteArray gpuData() const { return payload; }
    Q_INVOKABLE void spectrum(const QVariantList &bins);
    void setFile(const QUrl &file);
    void setPaused(bool paused);
    void setFit(int fit);
    Q_INVOKABLE void pointer(qreal x, qreal y);
signals:
    void changed();
    void fileChanged();
    void pausedChanged();
    void fitChanged();
private:
    void resume();
    void tick();
    SceneLayers scene;
    QVariantList audio;
    QByteArray payload;
    bool usesAudio = false;
    QUrl source;
    QTimer frames;
    QElapsedTimer clock;
    QPointF position, goal;
    qreal seconds = 0;
    int sizing = 0;
    bool stopped = false, moving = false;
    quint64 ticket = 0;
};
