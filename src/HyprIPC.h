#pragma once
#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QString>

namespace HyprIPC {
QString socketDirectory();
QByteArray requestBytes(const QString &dir, const QByteArray &request, QDeadlineTimer deadline);
inline QJsonDocument query(const QString &dir, const QByteArray &request, QDeadlineTimer deadline) {
    return QJsonDocument::fromJson(requestBytes(dir, request, deadline));
}
} // namespace HyprIPC
