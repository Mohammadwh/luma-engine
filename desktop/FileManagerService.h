#pragma once
#include <QDBusConnection>
#include <QDBusContext>
#include <QStringList>
#include <functional>

// org.freedesktop.FileManager1 is owned by the shell, not by transient windows.
class FileManagerService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")
  public:
    using Launcher = std::function<bool(const QStringList &)>;
    explicit FileManagerService(QDBusConnection connection, Launcher launch = launchWindow);
    ~FileManagerService() override;
    bool publish();

    // Group files by containing directory. Each argument vector starts with a
    // fixed mode followed by absolute paths, never a shell command.
    static QList<QStringList> requests(const QString &mode, const QStringList &targets, bool urlsOnly);
    static bool launchWindow(const QStringList &arguments);

  public slots:
    void ShowFolders(const QStringList &uris, const QString &startupId);
    void ShowItems(const QStringList &uris, const QString &startupId);
    void ShowItemProperties(const QStringList &uris, const QString &startupId);

  private:
    void open(const QString &mode, const QStringList &uris);
    QDBusConnection bus;
    Launcher launcher;
    bool registered = false;
};
