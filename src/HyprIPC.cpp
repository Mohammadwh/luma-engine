#include "HyprIPC.h"
#include <QLocalSocket>
#include <QRegularExpression>

namespace HyprIPC {
QString socketDirectory() {
    const auto root = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const auto signature = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    static const QRegularExpression safe(QStringLiteral("^[a-zA-Z0-9_-][a-zA-Z0-9_.-]*\\z"));
    if (!root.startsWith('/') || !safe.match(signature).hasMatch())
        return {};
    return root + "/hypr/" + signature;
}

// The command socket returns one reply per connection, delimited by EOF.
// Both requests share a deadline. Neither the app nor the CLI calls a shell.
QByteArray requestBytes(const QString &dir, const QByteArray &request, QDeadlineTimer deadline) {
    QLocalSocket socket;
    constexpr int maxReply = 1024 * 1024;
    socket.setReadBufferSize(maxReply + 1);
    socket.connectToServer(dir + "/.socket.sock");
    if (deadline.hasExpired() || !socket.waitForConnected(int(deadline.remainingTime())))
        return {};
    if (socket.write(request) != request.size())
        return {};
    socket.flush();
    QByteArray reply;
    while (!deadline.hasExpired()) {
        reply += socket.readAll();
        if (reply.size() > maxReply)
            return {};
        if (socket.state() == QLocalSocket::UnconnectedState)
            return reply;
        if (!socket.waitForReadyRead(int(deadline.remainingTime())) &&
            socket.state() != QLocalSocket::UnconnectedState)
            return {};
    }
    return {};
}

} // namespace HyprIPC
