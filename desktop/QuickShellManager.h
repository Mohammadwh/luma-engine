#pragma once

#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class QuickShellManager final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool preview READ preview CONSTANT)
    Q_PROPERTY(QString running READ running NOTIFY changed)
    Q_PROPERTY(QString directory READ directory CONSTANT)
    Q_PROPERTY(QUrl terminalLogo READ terminalLogo NOTIFY changed)
    Q_PROPERTY(QVariantMap terminalOptions READ terminalOptions NOTIFY changed)
    Q_PROPERTY(QVariantMap artPreviews READ artPreviews NOTIFY artReady)
  public:
    explicit QuickShellManager(QObject *parent = nullptr);
    QVariantList profiles() const { return rows; }
    QString message() const { return status; }
    bool available() const { return !program.isEmpty() && !marker.isEmpty() && !preview(); }
    bool busy() const { return stopping; }
    bool preview() const { return sandbox; }
    QString running() const { return current; }
    QString directory() const { return root; }
    QUrl terminalLogo() const;
    QVariantMap terminalOptions() const;
    QVariantMap artPreviews() const { return art; }
    Q_INVOKABLE void loadTerminalArt();
    Q_INVOKABLE void setTerminalArt(const QString &name, bool small, const QString &tint);
    Q_INVOKABLE void setTerminalLogo(const QUrl &url, int width, bool reset);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void launch(const QString &path);
    Q_INVOKABLE void stop(bool restart = false);
    Q_INVOKABLE void edit(const QString &path);
    Q_INVOKABLE void folder(const QString &path = {});
    Q_INVOKABLE void createClock(int corner, const QString &accent, int size = 1, int format = 0, int finish = 0, int gap = 22, int rounding = 22, bool date = true, const QString &replacePath = {});
  signals:
    void changed();
    void artReady();
  private:
    void saveLogo(const QUrl &url, int width, bool reset, const QVariantMap &artLogo);
    QVariantMap art;
    bool artRequested = false;
    bool known(const QString &path) const;
    void report(const QString &text);
    void waitForStop(const QString &name, int attempts);
    QVariantList rows;
    QString root, status, current, program, marker;
    bool stopping = false, sandbox = false;
};
