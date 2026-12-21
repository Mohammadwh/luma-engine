#pragma once

#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <utility>

// The picker owns the frozen screen. Only the user's selected crop goes to
// Tesseract, over a private pipe. Neither pixels nor OCR output use temp files.
class SnipLens final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)

  public:
    explicit SnipLens(QImage screen, QString program = QStandardPaths::findExecutable("tesseract"),
                      int timeoutMs = 25000)
        : frame(std::move(screen)), executable(std::move(program)), timeout(timeoutMs) {}
    ~SnipLens() override { stop(); }

    bool busy() const { return worker != nullptr; }
    QString text() const { return result; }
    QString message() const { return notice; }

    Q_INVOKABLE void reset() {
        stop();
        result.clear();
        notice.clear();
        emit changed();
    }

    Q_INVOKABLE void scan(const QRect &region) {
        stop();
        result.clear();
        notice.clear();
        if (region.width() < 4 || region.height() < 4 || !frame.rect().contains(region))
            return fail("Select a larger area around the text.");
        if (executable.isEmpty())
            return fail("Install tesseract, tesseract-data-fas and tesseract-data-eng to use Lens.");

        const auto input = prepare(frame.copy(region));
        if (input.isEmpty())
            return fail("Not enough memory. Try a smaller area.");

        auto *job = new QProcess(this);
        worker = job;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("OMP_THREAD_LIMIT", "2");
        job->setProcessEnvironment(env);
        connect(job, &QProcess::errorOccurred, this, [this, job](QProcess::ProcessError error) {
            if (worker != job) return;
            if (error == QProcess::FailedToStart)
                fail("Could not start Tesseract. Check the local installation.");
            else if (error != QProcess::WriteError)
                fail("Text recognition stopped. Try a smaller selection.");
            // An early exit due to missing models may also close stdin early.
            // Let finished() report the actual missing language in that case.
        });
        connect(job, &QProcess::finished, this, [this, job](int code, QProcess::ExitStatus status) {
            if (worker != job) return;
            const auto errors = job->readAllStandardError();
            const bool missingPersian = errors.contains("fas.traineddata") || errors.contains("Failed loading language 'fas'");
            const bool missingEnglish = errors.contains("eng.traineddata") || errors.contains("Failed loading language 'eng'");
            if (missingPersian && missingEnglish)
                return fail("Install tesseract-data-fas and tesseract-data-eng to recognize text.");
            if (missingPersian)
                notice = "English only. Install tesseract-data-fas for Persian.";
            if (missingEnglish)
                notice = "Persian only. Install tesseract-data-eng for English.";
            if (code || status != QProcess::NormalExit)
                return fail(notice.isEmpty() ? QStringLiteral("Could not read this area. Check the local language data.") : notice);

            const auto bytes = job->readAllStandardOutput();
            if (bytes.size() > 1024 * 1024 || bytes.contains('\0'))
                return fail("Select a smaller block of text.");
            result = QString::fromUtf8(bytes).trimmed();
            if (result.isEmpty()) {
                if (!notice.isEmpty()) notice += ' ';
                notice += "No text found. Select a clearer block of text.";
            }
            worker = nullptr;
            job->deleteLater();
            emit changed();
        });
        QTimer::singleShot(timeout, job, [this, job] {
            if (worker == job) fail("Recognition timed out. Try a smaller area.");
        });
        job->start(executable, {"stdin", "stdout", "-l", "fas+eng", "--psm", "6", "--dpi", "200"});
        if (worker != job) return;
        if (job->write(input) != input.size())
            return fail("Could not send the selected area to Tesseract.");
        job->closeWriteChannel();
        emit changed();
    }

  signals:
    void changed();

  private:
    // Screen text is often tiny or light-on-dark. Normalize contrast polarity,
    // enlarge small crops, and provide a blank margin for tightly cropped lines.
    static QByteArray prepare(QImage crop) {
        crop.convertTo(QImage::Format_Grayscale8);
        if (crop.isNull()) return {};
        int brightness = 0, samples = 0;
        const int dx = qMax(1, crop.width() / 32);
        const int dy = qMax(1, crop.height() / 32);
        for (int y = 0; y < crop.height(); y += dy)
            for (int x = 0; x < crop.width(); x += dx) {
                brightness += crop.constScanLine(y)[x];
                ++samples;
            }
        if (brightness < samples * 128) crop.invertPixels();
        if (crop.width() <= 2048 && crop.height() <= 1024)
            crop = crop.scaled(crop.size() * 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                       .convertToFormat(QImage::Format_Grayscale8);
        if (crop.isNull()) return {};
        constexpr int pad = 12;
        const int w = crop.width() + 2 * pad;
        const int h = crop.height() + 2 * pad;
        QByteArray data = "P5\n" + QByteArray::number(w) + " " + QByteArray::number(h) + "\n255\n";
        const QByteArray margin(pad, char(255));
        const QByteArray edge(w * pad, char(255));
        data.reserve(data.size() + qsizetype(w) * h);
        data.append(edge);
        for (int y = 0; y < crop.height(); ++y) {
            data.append(margin);
            data.append(reinterpret_cast<const char *>(crop.constScanLine(y)), crop.width());
            data.append(margin);
        }
        data.append(edge);
        return data;
    }

    void stop() {
        if (auto *job = std::exchange(worker, nullptr)) {
            job->disconnect(this);
            if (job->state() != QProcess::NotRunning) job->kill();
            job->deleteLater();
        }
    }

    void fail(const QString &error) {
        stop();
        notice = error;
        emit changed();
    }

    const QImage frame;
    const QString executable;
    const int timeout;
    QProcess *worker = nullptr;
    QString result, notice;
};
