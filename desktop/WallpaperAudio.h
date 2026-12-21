#pragma once
#include <QObject>
#include <QPointer>
#include <QVariantList>

// Only spectrum levels cross into QML. All active surfaces in this process
// share one playback monitor. An inactive surface always reads silence.
class WallpaperAudio : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool available READ available NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(QVariantList spectrum READ spectrum NOTIFY spectrumChanged)
public:
    explicit WallpaperAudio(QObject *parent = nullptr);
    ~WallpaperAudio() override;
    bool active() const;
    void setActive(bool active);
    bool available() const;
    QString error() const;
    QVariantList spectrum() const;
signals:
    void activeChanged();
    void statusChanged();
    void spectrumChanged();
private:
    class Monitor;
    QPointer<Monitor> monitor;
};
