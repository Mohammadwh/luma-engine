#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QMap>
#include <QStringList>

class QuickPower final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int battery READ battery NOTIFY changed)
    Q_PROPERTY(bool charging READ charging NOTIFY changed)
    Q_PROPERTY(QString profile READ profile NOTIFY changed)
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY changed)
    Q_PROPERTY(int brightness READ brightness NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool readingDisplay READ readingDisplay NOTIFY changed)

  public:
    explicit QuickPower(QObject *parent = nullptr);
    int battery() const { return m_battery; }
    bool charging() const { return m_charging; }
    QString profile() const { return m_profile; }
    QStringList profiles() const { return m_profiles; }
    int brightness() const { return m_target >= 0 ? m_target : m_display.level; }
    bool busy() const { return m_busy; }
    bool readingDisplay() const { return m_reading; }

    Q_INVOKABLE QuickPower *forOutput(const QString &name);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshDisplay();
    Q_INVOKABLE void setBrightness(int value);
    Q_INVOKABLE void setProfile(const QString &id);

  signals:
    void changed();
    void notice(const QString &message);

  private:
    friend class QuickPowerTest;
    struct Display {
        int level = -1;
        int maximum = 100;
        QStringList selector;
        QByteArray connector;
        QString output;
    };
    static Display readDisplay(const QString &root, const QString &outputName);
    static bool writeDisplay(const QString &root, const Display &current, int value);
    const bool m_private;
    QMap<QString, QuickPower *> m_outputs;
    QString m_output;
    QString m_root = "/sys/class";
    int m_battery = -1;
    bool m_charging = false, m_busy = false, m_refreshing = false, m_reading = false;
    QString m_profile;
    QStringList m_profiles;
    int m_target = -1;
    int m_nextBrightness = -1;
    void flushBrightness();
    int m_revision = 0;
    Display m_display;
    QElapsedTimer m_externalRead;
};
