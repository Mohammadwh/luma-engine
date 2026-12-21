#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <functional>

// The shell owns this controller. The compositor only ever accepts a live
// window ID and placement, never a launcher, file or command.
class WorkspaceProfiles final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    using Send = std::function<bool(const QByteArray &)>;
    using Start = std::function<bool(const QString &)>;
    WorkspaceProfiles(const QString &path, Send send, Start start, QObject *parent = nullptr);
    QVariantList entries() const;
    QString message() const { return status; }
    bool busy() const { return mode != Idle; }
    Q_INVOKABLE void save(const QString &name);
    Q_INVOKABLE void restore(const QString &name);
    Q_INVOKABLE void remove(const QString &name);
    void receive(const QByteArray &packet);
signals:
    void changed();
private:
    struct Slot {
        QByteArray app, frame; // desk, flags, four 16-bit fractions, output
        quint32 id = 0;         // never stored on disk
    };
    struct Profile {
        QString name;
        quint8 desk = 1;
        QList<Slot> windows;
    };
    enum Mode { Idle, Saving, Matching, Placing, Selecting };
    static bool validFrame(const QByteArray &frame);
    static bool validApp(const QByteArray &app);
    static bool validName(const QString &name);
    static bool decode(const QByteArray &packet, Profile &profile);
    bool load();
    bool write(const QList<Profile> &next);
    void sendRequest(char operation, const QByteArray &payload = {});
    void match(const Profile &live);
    void placeNext();
    void done(const QString &text);
    int find(const QString &name) const;
    QString path, status;
    Send send;
    Start launch;
    Mode mode = Idle;
    QTimer timeout;
    QElapsedTimer elapsed;
    quint32 serial = 0;
    QByteArray request;
    QList<Profile> profiles;
    Profile pending;
    int index = 0, restored = 0;
    bool launched = false;
};
