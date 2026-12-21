#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <memory>

// Only stream metadata and active graph edges. Never open a capture device
// or request an audio/video buffer.
namespace CaptureUse {
struct Node {
    QString mediaClass, app, role, api;
    uint client = ~0u;
    bool running = false;
    bool monitor = false;
};
struct Link { uint output, input; };
struct Graph {
    QHash<uint,Node> nodes;
    QHash<uint,Link> links;
    QHash<uint,QString> clients;
    QStringList users(bool video) const;
};
}

class PrivacyMonitor final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList microphones READ microphones NOTIFY changed)
    Q_PROPERTY(QStringList cameras READ cameras NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
  public:
    explicit PrivacyMonitor(QObject *parent = nullptr);
    ~PrivacyMonitor() override;
    QStringList microphones() const { return audio; }
    QStringList cameras() const { return video; }
    bool connected() const { return online; }
    Q_INVOKABLE void start();
  signals:
    void changed();
  private:
    class Watch;
    std::unique_ptr<Watch> watch;
    QStringList audio, video;
    bool online = false;
};
