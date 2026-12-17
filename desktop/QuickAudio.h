#pragma once

#include <QObject>
#include <QVariantList>
#include <functional>

class QuickAudio final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY changed)
    Q_PROPERTY(QVariantList inputs READ inputs NOTIFY changed)
    Q_PROPERTY(int inputVolume READ inputVolume NOTIFY changed)
    Q_PROPERTY(QVariantList streams READ streams NOTIFY changed)
    Q_PROPERTY(QString outputName READ outputName NOTIFY changed)
    Q_PROPERTY(bool micAvailable READ micAvailable NOTIFY changed)
    Q_PROPERTY(bool micMuted READ micMuted NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
  public:
    explicit QuickAudio(QObject *parent = nullptr);
    QVariantList outputs() const { return m_outputs; }
    QVariantList inputs() const { return m_microphones; }
    int inputVolume() const { return m_inputVolume; }
    QVariantList streams() const { return m_streams; }
    QString outputName() const { return m_outputName; }
    bool micAvailable() const { return m_micAvailable; }
    bool micMuted() const { return m_micMuted; }
    bool busy() const { return m_busy; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void selectOutput(const QString &id);
    Q_INVOKABLE void toggleMic();
    Q_INVOKABLE void selectInput(const QString &id);
    Q_INVOKABLE void setInputVolume(int volume);
    Q_INVOKABLE void setStreamVolume(const QString &id, int volume);
    Q_INVOKABLE void toggleStreamMute(const QString &id);

  signals:
    void changed();
    void notice(const QString &message);
    void outputSelected();

  private:
    using Reply = std::function<void(bool, const QByteArray &)>;
    void run(const QString &tool, const QStringList &arguments, Reply reply);
    void apply(const QString &tool, const QStringList &arguments);
    void update();
    QVariantList m_outputs, m_streams, m_microphones;
    int m_inputVolume = -1;
    QString m_outputName;
    bool m_micAvailable = false, m_micMuted = false, m_usePactlMic = false, m_busy = false;
    const bool m_private;
    unsigned m_generation = 0;
    int m_pending = 0;
    QByteArray m_sinks, m_inputs, m_sources, m_default, m_mic, m_source;
};
