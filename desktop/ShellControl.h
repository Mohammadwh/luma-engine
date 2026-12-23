#pragma once
#include <QObject>
#include <QString>

class Desk;

// Only the desktop shell publishes this interface. The Settings process
// cannot quit the compositor and never receives a PID or executable to run.
class ShellHost final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.luma.Shell1")
  public:
    explicit ShellHost(Desk &desk, QObject *parent);
    static int requestFromTerminal();
  public slots:
    Q_SCRIPTABLE QString Status() const;
    Q_SCRIPTABLE QString Restart();
  private:
    Desk &desk;
    bool restarting = false;
};

class ShellControl final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
  public:
    explicit ShellControl(QObject *parent);
    QString status() const { return message; }
    bool ready() const { return available && !waiting; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void restart();
  signals:
    void changed();
  private:
    QString message;
    bool available = false, waiting = false, querying = false;
};
