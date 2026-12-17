#pragma once
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUrl>

// Local faces are never copied into the project or the system installation.
class Fonts final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList families READ families NOTIFY changed)
    Q_PROPERTY(QString uiFamily READ uiFamily NOTIFY changed)
    Q_PROPERTY(QString monoFamily READ monoFamily NOTIFY changed)

  public:
    explicit Fonts(QObject *parent = nullptr) : QObject(parent) { refresh(); }

    QStringList families() const { return QFontDatabase::families(); }
    QString uiFamily() const { return ui; }
    QString monoFamily() const { return mono; }

    Q_INVOKABLE QString importFiles(const QList<QUrl> &urls) {
        if (urls.isEmpty() || urls.size() > 32)
            return tr("Choose between 1 and 32 font files.");
        const QDir dir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                       + QStringLiteral("/fonts/Luma/Imported"));
        if (!dir.mkpath("."))
            return tr("Could not create your fonts folder.");
        int installed = 0, existing = 0;
        for (const QUrl &url : urls) {
            if (!url.isLocalFile() || !url.host().isEmpty())
                continue;
            const QFileInfo info(url.toLocalFile());
            const auto suffix = info.suffix().toLower();
            constexpr qint64 limit = 32 * 1024 * 1024;
            if ((suffix != "ttf" && suffix != "otf") || !info.isFile() ||
                info.size() < 12 || info.size() > limit)
                continue;
            QFile src(info.absoluteFilePath());
            if (!src.open(QIODevice::ReadOnly))
                continue;
            const auto bytes = src.read(limit + 1);
            if (bytes.size() != info.size() || bytes.size() > limit ||
                !(bytes.startsWith(QByteArray::fromHex("00010000")) || bytes.startsWith("OTTO")))
                continue;
            const auto hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
            const QString dest = dir.filePath(QString::fromLatin1(hash) + '.' + suffix);
            if (QFileInfo::exists(dest)) {
                ++existing;
                continue;
            }
            QTemporaryFile temp(dir.filePath(".import-XXXXXX"));
            if (!temp.open() || temp.write(bytes) != bytes.size() || !temp.flush())
                continue;
            const int id = QFontDatabase::addApplicationFontFromData(bytes);
            if (id < 0)
                continue;
            if (QFontDatabase::applicationFontFamilies(id).isEmpty() || !temp.rename(dest)) {
                QFontDatabase::removeApplicationFont(id);
                continue;
            }
            temp.setAutoRemove(false);
            ++installed;
        }
        if (installed)
            refresh();
        return tr("Imported %1 · Already present %2 · Skipped %3. Reopen apps to refresh fonts.")
            .arg(installed).arg(existing).arg(urls.size() - installed - existing);
    }

  signals:
    void changed();

  private:
    QString ui, mono;
    void refresh() {
        const auto families = QFontDatabase::families();
        const auto select = [&](const QStringList &choices, QFontDatabase::SystemFont fallback) {
            for (const QString &name : choices)
                if (families.contains(name, Qt::CaseInsensitive))
                    return name;
            return QFontDatabase::systemFont(fallback).family();
        };
        ui = select({"Segoe UI", "Selawik", "Inter", "Noto Sans"}, QFontDatabase::GeneralFont);
        mono = select({"Cascadia Mono", "Consolas", "Cascadia Code"}, QFontDatabase::FixedFont);
        QFont font;
        font.setFamilies({ui, "Tahoma", "Noto Sans Arabic UI", "Noto Sans Arabic", "Noto Color Emoji"});
        font.setPixelSize(15);
        QGuiApplication::setFont(font);
        emit changed();
    }
};
