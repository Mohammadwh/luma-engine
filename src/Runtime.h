#pragma once

#include <QFutureWatcher>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

// Widgets consume this small contract, never compositor objects or keybindings.
class Runtime final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap data READ data NOTIFY changed)
  public:
    explicit Runtime(QObject *parent = nullptr);
    QVariantMap data() const { return state; }
    static QVariantMap snapshot();
    Q_INVOKABLE void refresh();

  signals:
    void changed();
    void windowsChanged();

  private:
    void connectEvents();
    void consumeEvents();

    QVariantMap state;
    QTimer debounce, reconnect;
    QFutureWatcher<QVariantMap> job;
    bool busy = false;
    bool pending = false;
    QByteArray eventName;
    bool skipPayload = false;
    QLocalSocket events;
};
