#include "WorkspaceProfiles.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <utility>

namespace {
constexpr int maxProfiles = 24;
constexpr int maxWindows = 64;
constexpr int maxBytes = 2 * 1024 * 1024;
QByteArray number(quint32 n) {
    QByteArray out(4, Qt::Uninitialized);
    qToBigEndian(n, out.data());
    return out;
}
}

WorkspaceProfiles::WorkspaceProfiles(const QString &file, Send writePacket, Start start, QObject *parent)
    : QObject(parent), path(file), send(std::move(writePacket)), launch(std::move(start)) {
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this, [this] {
        done("The desktop did not respond in time. Try again.");
    });
    if (!load()) status = "Could not read workspace profiles.";
}

bool WorkspaceProfiles::validFrame(const QByteArray &frame) {
    return frame.size() >= 10 && frame.size() <= 138 && frame.at(0) >= 1 && frame.at(0) <= 9
        && quint8(frame.at(1)) <= 3 && qFromBigEndian<quint16>(frame.constData()+6)
        && qFromBigEndian<quint16>(frame.constData()+8);
}

bool WorkspaceProfiles::validName(const QString &name) {
    return !name.isEmpty() && name.size() <= 48 && name == name.simplified()
        && std::all_of(name.cbegin(), name.cend(), [](QChar c) { return c.isPrint() || c.unicode() == 0x200c; });
}

bool WorkspaceProfiles::validApp(const QByteArray &app) {
    return !app.isEmpty() && app.size() <= 192 && app.isValidUtf8() && !app.contains('/')
        && std::none_of(app.cbegin(), app.cend(), [](char c) { return quint8(c) < 32 || c == 127; });
}

bool WorkspaceProfiles::load() {
    if (!QFileInfo::exists(path)) { profiles.clear(); return true; }
    QFile file(path);
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > maxBytes) return false;
    const auto json = QJsonDocument::fromJson(file.read(maxBytes + 1)).object();
    if (json.value("version").toInt() != 1 || !json.value("profiles").isArray()) return false;
    const auto array = json.value("profiles").toArray();
    if (array.size() > maxProfiles) return false;
    QList<Profile> next;
    QSet<QString> names;
    for (const auto &item : array) {
        const auto record = item.toObject();
        Profile profile;
        profile.name = record.value("name").toString();
        const auto desk = record.value("desk").toInt();
        const auto windows = record.value("windows").toArray();
        if (!validName(profile.name) || names.contains(profile.name) || desk < 1 || desk > 9 ||
            windows.isEmpty() || windows.size() > maxWindows) return false;
        names.insert(profile.name);
        profile.desk = quint8(desk);
        for (const auto &value : windows) {
            const auto window = value.toObject();
            const auto app = window.value("app").toString().toUtf8();
            const auto frame = QByteArray::fromBase64(window.value("placement").toString().toLatin1(),
                                                       QByteArray::AbortOnBase64DecodingErrors);
            if (!validFrame(frame) || !validApp(app)) return false;
            profile.windows.append(Slot{app, frame});
        }
        next.append(profile);
    }
    profiles = next;
    return true;
}

bool WorkspaceProfiles::write(const QList<Profile> &next) {
    if (next.size() > maxProfiles || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QJsonArray array;
    for (const auto &profile : next) {
        QJsonArray windows;
        for (const auto &window : profile.windows)
            windows.append(QJsonObject{{"app", QString::fromUtf8(window.app)},
                                       {"placement", QString::fromLatin1(window.frame.toBase64())}});
        array.append(QJsonObject{{"name", profile.name}, {"desk", int(profile.desk)}, {"windows", windows}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{"version",1}, {"profiles",array}}).toJson(QJsonDocument::Compact);
    QSaveFile out(path);
    if (bytes.size() > maxBytes || !out.open(QIODevice::WriteOnly) ||
        !out.setPermissions(QFile::ReadOwner | QFile::WriteOwner) || out.write(bytes) != bytes.size()
        || !out.commit()) return false;
    profiles = next;
    return true;
}

int WorkspaceProfiles::find(const QString &name) const {
    for (int i = 0; i < profiles.size(); ++i)
        if (name == profiles.at(i).name) return i;
    return -1;
}

QVariantList WorkspaceProfiles::entries() const {
    QVariantList result;
    for (const auto &profile : profiles) {
        QSet<int> desks;
        QSet<QByteArray> outputs;
        for (const auto &window : profile.windows) {
            desks.insert(window.frame.at(0));
            outputs.insert(window.frame.mid(10));
        }
        result.append(QVariantMap{{"name", profile.name}, {"windows", int(profile.windows.size())},
                                  {"desktops", int(desks.size())}, {"displays", int(outputs.size())}});
    }
    return result;
}

void WorkspaceProfiles::done(const QString &text) {
    timeout.stop();
    request.clear();
    status = text;
    mode = Idle;
    emit changed();
}

void WorkspaceProfiles::sendRequest(char operation, const QByteArray &payload) {
    request = QByteArray("~") + operation + number(++serial);
    timeout.start(2400);
    if (!send(request + payload)) done("Could not connect to the Luma session.");
}

void WorkspaceProfiles::save(const QString &input) {
    if (busy()) return;
    const auto name = input.simplified();
    if (!validName(name)) return done("Enter a profile name of up to 48 characters.");
    if (!load()) return done("Cannot read existing workspace profiles.");
    if (find(name) >= 0) return done("That name is in use. Choose another name.");
    if (profiles.size() >= maxProfiles) return done("Remove an unused profile before saving another.");
    mode = Saving;
    pending = Profile{};
    pending.name = name;
    status = "Reading windows…";
    emit changed();
    sendRequest('Q');
}

void WorkspaceProfiles::remove(const QString &name) {
    if (busy()) return;
    if (!load() || find(name) < 0) return done("Profile unavailable.");
    auto next = profiles;
    next.removeAt(find(name));
    done(write(next) ? "Profile removed." : "Could not remove profile.");
}

void WorkspaceProfiles::restore(const QString &name) {
    if (busy()) return;
    if (!load() || find(name) < 0) return done("Profile unavailable.");
    pending = profiles.at(find(name));
    mode = Matching;
    launched = false;
    index = restored = 0;
    elapsed.start();
    status = "Finding open windows…";
    emit changed();
    sendRequest('Q');
}

// Query response contains only bounded IDs and placement data. Reject a
// truncated datagram as a whole instead of restoring an incomplete snapshot.
bool WorkspaceProfiles::decode(const QByteArray &packet, Profile &profile) {
    if (packet.size() < 8 || packet[6] < 1 || packet[6] > 9 || quint8(packet[7]) > maxWindows) return false;
    profile.desk = quint8(packet[6]);
    qsizetype offset = 8;
    for (int i = 0; i < packet.at(7); ++i) {
        if (packet.size() - offset < 16) return false;
        const auto id = qFromBigEndian<quint32>(packet.constData()+offset);
        const int length = quint8(packet.at(offset+14));
        if (packet.size() - offset < 16 + length || !id) return false;
        auto frame = packet.mid(offset+4, 10) + packet.mid(offset+15, length);
        offset += 15 + length;
        const int size = quint8(packet.at(offset++));
        if (packet.size() - offset < size || !validFrame(frame)) return false;
        const auto app = packet.mid(offset, size);
        offset += size;
        if (validApp(app)) profile.windows.append(Slot{app, frame, id});
    }
    return offset == packet.size();
}

void WorkspaceProfiles::match(const Profile &live) {
    QSet<quint32> assigned;
    bool waiting = false;
    for (auto &slot : pending.windows) {
        slot.id = 0;
        for (const auto &window : live.windows) {
            if (window.app != slot.app || assigned.contains(window.id)) continue;
            slot.id = window.id;
            assigned.insert(window.id);
            break;
        }
        if (!slot.id && !launched && launch(QString::fromUtf8(slot.app))) waiting = true;
    }
    if (!launched) {
        launched = true;
        if (!waiting) elapsed.invalidate();
    }
    // Each missing slot gets at most one launch attempt. Single-instance
    // applications may choose to present the existing window instead.
    if (assigned.size() < pending.windows.size() && elapsed.isValid() && elapsed.elapsed() < 12000) {
        status = QString("Opening applications… %1 of %2 windows ready").arg(assigned.size()).arg(pending.windows.size());
        emit changed();
        QTimer::singleShot(300, this, [this] { if (mode == Matching) sendRequest('Q'); });
        return;
    }
    mode = Placing;
    status = "Positioning windows…";
    emit changed();
    placeNext();
}

void WorkspaceProfiles::placeNext() {
    while (index < pending.windows.size()) {
        const auto &slot = pending.windows.at(index++);
        if (slot.id) return sendRequest('P', number(slot.id) + slot.frame);
    }
    if (!restored) return done("No matching windows could be restored.");
    mode = Selecting;
    sendRequest('D', QByteArray(1, char(pending.desk)));
}

void WorkspaceProfiles::receive(const QByteArray &packet) {
    if (!busy() || request.isEmpty() || !packet.startsWith(request)) return;
    request.clear();
    timeout.stop();
    if (mode == Placing || mode == Selecting) {
        if (packet.size() != 7 || quint8(packet[6]) > 1) return done("Invalid placement response.");
        if (mode == Placing) {
            restored += int(packet[6]);
            return placeNext();
        }
        const auto total = pending.windows.size();
        return done(restored == total ? QString("Restored %1 windows.").arg(total)
            : QString("Restored %1 of %2 windows. Some apps may be unavailable or full-screen.").arg(restored).arg(total));
    }
    Profile live;
    if (!decode(packet, live)) return done("Invalid snapshot or more than 64 open windows.");
    if (mode == Matching) return match(live);
    if (live.windows.isEmpty()) return done("Open an app before saving a profile.");
    live.name = pending.name;
    auto next = profiles;
    next.append(live);
    done(write(next) ? "Workspace profile saved." : "Could not save workspace profile.");
}
