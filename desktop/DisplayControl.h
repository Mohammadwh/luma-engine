#pragma once
#include <QObject>
#include <QTimer>
#include <QVariantList>

// Only the native session publishes a display service. All changes are
// explicitly previewed and remain temporary until KEEP is acknowledged.
class DisplayControl final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY outputsChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool previewing READ previewing NOTIFY changed)

  public:
    explicit DisplayControl(QObject *parent = nullptr);
    ~DisplayControl() override;
    QVariantList outputs() const { return m_outputs; }
    QString message() const { return m_message; }
    bool busy() const { return m_timeout.isActive(); }
    bool previewing() const { return m_previewing; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void preview(const QString &output, const QString &mode, int scale);
    Q_INVOKABLE void decide(bool keep);

  signals:
    void outputsChanged();
    void changed();

  private:
    friend class DisplayControlTest;
    void attach(int fd);
    void sendCommand(const QByteArray &command);
    void receive(const QByteArray &message);
    int m_socket = -1;
    QByteArray m_local;
    QString m_message, m_pendingOutput;
    QVariantList m_outputs;
    QTimer m_timeout;
    bool m_previewing = false;
};
