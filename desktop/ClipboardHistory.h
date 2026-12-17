#pragma once

#include <QObject>
#include <QThread>
#include <QVariantList>

// Owned by the shell only. Neither payloads nor pins are persisted to disk.
class ClipboardHistory final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)

  public:
    explicit ClipboardHistory(QObject *parent = nullptr);
    ~ClipboardHistory() override;
    QVariantList entries() const;
    bool paused() const { return suspended; }
    bool available() const { return connected; }
    Q_INVOKABLE void setPaused(bool value);
    Q_INVOKABLE bool activate(int id);
    Q_INVOKABLE void togglePin(int id);
    Q_INVOKABLE void remove(int id);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void clearAll();

  signals:
    void changed();
    void activated();

  private:
    friend class ClipboardHistoryTest;
    struct Entry {
        int id = 0;
        bool pinned = false;
        quint64 sequence = 0;
        QString kind, title, thumbnail;
        QByteArray data;
        QList<QByteArray> formats() const;
        QByteArray encode(const QByteArray &mime) const;
    };
    class Monitor;
    static QByteArray chooseFormat(const QList<QByteArray> &formats);
    static Entry decode(const QByteArray &mime, QByteArray data);
    void remember(Entry entry, quint64 generation);
    void cancelPending();
    qsizetype indexOf(int id) const;

    QList<Entry> history;
    quint64 generation = 0;
    int nextId = 1;
    bool suspended = false, connected = false, activating = false;
    QThread thread;
    Monitor *monitor = nullptr;
};
