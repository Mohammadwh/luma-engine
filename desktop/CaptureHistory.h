#pragma once

#include <QFileSystemWatcher>
#include <QTimer>
#include <QVariantList>

// The store preview is inert. Only a visible, configured card/editor asks
// for metadata, and only the editor can request actions on a listed file.
class CaptureHistory final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
public:
    explicit CaptureHistory(QObject *parent = nullptr);
    QVariantList items() const { return recent; }
    Q_INVOKABLE void watch(bool active);
    Q_INVOKABLE bool act(const QString &name, const QString &action);
signals:
    void changed();
private:
    friend class CaptureHistoryTest;
    void refresh();
    QString folder;
    QVariantList recent;
    QFileSystemWatcher watcher;
    QTimer debounce;
    int users = 0;
    bool running = false, again = false;
};
