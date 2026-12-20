#pragma once

#include "QuickWifi.h"
#include "QuickBluetooth.h"
#include "QuickAudio.h"
#include "QuickPower.h"
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <functional>

class Notifications;
class Controls final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QuickWifi *wireless READ wireless CONSTANT)
    Q_PROPERTY(QuickBluetooth *blue READ blue CONSTANT)
    Q_PROPERTY(QuickAudio *audio READ audio CONSTANT)
    Q_PROPERTY(QuickPower *energy READ energy CONSTANT)
    Q_PROPERTY(bool wired READ wired NOTIFY changed)
    Q_PROPERTY(bool wifi READ wifi NOTIFY changed)
    Q_PROPERTY(bool wifiAvailable READ wifiAvailable NOTIFY changed)
    Q_PROPERTY(QString ssid READ ssid NOTIFY changed)
    Q_PROPERTY(QVariantList networks READ networks NOTIFY changed)
    Q_PROPERTY(bool bluetooth READ bluetooth NOTIFY changed)
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY changed)
    Q_PROPERTY(bool focus READ focus NOTIFY changed)
    Q_PROPERTY(bool focusAvailable READ focusAvailable NOTIFY changed)
    Q_PROPERTY(bool airplane READ airplane NOTIFY changed)
    Q_PROPERTY(bool airplaneAvailable READ airplaneAvailable NOTIFY changed)
    Q_PROPERTY(QString appScheme MEMBER m_scheme NOTIFY changed)
    Q_PROPERTY(int volume READ volume NOTIFY changed)
    Q_PROPERTY(bool muted READ muted NOTIFY changed)
    Q_PROPERTY(int brightness READ brightness NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap systemInfo READ systemInfo CONSTANT)
  public:
    explicit Controls(QObject *parent = nullptr);
    QuickWifi *wireless() const { return m_wireless; }
    QuickBluetooth *blue() const { return m_blue; }
    QuickAudio *audio() const { return m_audio; }
    QuickPower *energy() const { return m_energy; }
    bool wired() const { return m_wireless->wired(); }
    bool wifi() const { return m_wireless->enabled(); }
    bool wifiAvailable() const { return m_wireless->available(); }
    QString ssid() const { return m_wireless->ssid(); }
    QVariantList networks() const { return m_wireless->networks(); }
    bool bluetooth() const { return m_blue->enabled(); }
    bool bluetoothAvailable() const { return m_blue->available(); }
    void useNotifications(Notifications *service);
    bool focus() const { return m_focus; }
    bool focusAvailable() const { return !m_focusTool.isEmpty(); }
    bool airplane() const { return m_airplane; }
    bool airplaneAvailable() const { return m_hasAirplane; }
    int volume() const { return m_volume; }
    bool muted() const { return m_muted; }
    int brightness() const { return m_energy->brightness(); }
    bool busy() const { return m_pending.contains("action"); }
    QString message() const { return m_message; }
    QVariantMap systemInfo() const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void toggle(const QString &control);
    Q_INVOKABLE void setLevel(const QString &control, int value);
    Q_INVOKABLE void loadEffect(const QString &preset);
    Q_INVOKABLE void readScheme();
    Q_INVOKABLE bool hasTool(const QString &tool) const;
    Q_INVOKABLE void openTool(const QString &tool);

  signals:
    void changed();

  private:
    using Reply = std::function<void(bool, const QString &)>;
    void request(const QString &key, const QString &program, const QStringList &args, Reply callback);
    void apply(const QString &program, const QStringList &args);
    void notify(const QString &text);
    QSet<QString> m_pending;
    Notifications *m_notifications = nullptr;
    QuickWifi *m_wireless = new QuickWifi(this);
    QuickBluetooth *m_blue = new QuickBluetooth(this);
    QuickPower *m_energy = new QuickPower(this);
    QuickAudio *m_audio = new QuickAudio(this);
    QString m_scheme;
    QString m_message, m_focusTool, m_beforeSaver;
    QTimer m_clear;
    bool m_focus = false, m_airplane = false;
    bool m_hasAirplane = false;
    void writeVolume(int value);
    int m_nextVolume = -1;
    quint64 m_volumeRevision = 0;
    int m_volume = -1;
    bool m_muted = false;
    const bool m_private;
};
