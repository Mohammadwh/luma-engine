#include "WidgetImages.h"

#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QPromise>
#include <QTemporaryFile>
#include <QThreadPool>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <utility>

namespace {
bool local(const QUrl &url) {
    return url.isLocalFile() && url.authority().isEmpty() && !url.hasQuery() && !url.hasFragment();
}

QString validate(const QFileInfo &file, QImageReader &reader) {
    if (!file.isAbsolute() || file.isSymLink() || !file.isFile() || !file.isReadable() ||
        file.filePath().contains(QChar::Null))
        return "Choose a readable local image file.";
    if (file.size() <= 0 || file.size() > 40 * 1024 * 1024)
        return "Choose a nonempty image up to 40 MB.";
    const auto suffix = file.suffix().toLower();
    if (suffix != "png" && suffix != "jpeg" && suffix != "jpg" && suffix != "webp" && suffix != "bmp")
        return "Choose a PNG, JPEG, WebP or BMP image.";
    reader.setAutoDetectImageFormat(false);
    reader.setFormat(suffix == "jpg" ? QByteArrayLiteral("jpeg") : suffix.toLatin1());
    reader.setAutoTransform(true);
    const auto size = reader.size();
    if (!size.isValid() || size.isEmpty() || !reader.canRead())
        return "This image could not be opened.";
    if (size.width() > 12000 || size.height() > 12000 || qint64(size.width()) * size.height() > 24000000)
        return "Choose an image up to 24 megapixels and 12,000 pixels on each side.";
    return {};
}

struct Result {
    QString output;
    QString error;
};

Result saveCopy(const QString &source, const QByteArray &format, const QUrl &folder) {
    const QFileInfo file(source);
    QImageReader reader(source);
    if (auto reason = validate(file,reader); !reason.isEmpty()) return {{},reason};
    if (!folder.isEmpty() && (!local(folder) || !folder.toLocalFile().startsWith('/')))
        return {{},"Choose a local destination folder."};
    const QDir dir = folder.isEmpty() ? file.absoluteDir() : QDir(folder.toLocalFile());
    auto image = reader.read();
    if (image.isNull()) return {{},"Could not decode this picture."};
    if (format == "jpeg" && image.hasAlphaChannel()) {
        QImage opaque(image.size(), QImage::Format_RGB32);
        if (opaque.isNull()) return {{},"Not enough memory to convert this picture."};
        opaque.fill(Qt::white);
        QPainter painter(&opaque);
        painter.drawImage(0,0,image);
        painter.end();
        image = std::move(opaque);
    }
    QTemporaryFile output(dir.filePath(".luma-picture-XXXXXX"));
    if (!output.open() || output.fileName().isEmpty()) return {{},"Choose a writable output folder."};
    QImageWriter writer(&output,format);
    if (format != "png") writer.setQuality(92);
    if (!writer.write(image) || !output.flush()) return {{},"Could not save this image. Check disk space."};
    output.close();
    const auto temp = QFile::encodeName(output.fileName());
    const QString suffix = format == "jpeg" ? QStringLiteral(".jpg") : "." + QString::fromLatin1(format);
    QString stem = file.completeBaseName();
    if (stem.isEmpty()) stem = "Image";
    for (int i=1;i<=1000;++i) {
        const auto label = i == 1 ? QString() : QStringLiteral(" (%1)").arg(i);
        while ((stem+label+suffix).toUtf8().size() > 255)
            stem.chop(stem.back().isLowSurrogate() ? 2 : 1);
        const auto path = dir.filePath(stem+label+suffix);
        if (::renameat2(AT_FDCWD,temp.constData(),AT_FDCWD,QFile::encodeName(path).constData(),RENAME_NOREPLACE)==0) {
            output.setAutoRemove(false);
            return {path,{}};
        }
        if (errno != EEXIST) break;
    }
    return {{},"Could not create a new copy. Choose another destination."};
}
}

QStringList WidgetImages::formats() const {
    QStringList list{"PNG","JPEG"};
    if (QImageWriter::supportedImageFormats().contains("webp")) list.append("WebP");
    return list;
}

QVariantMap WidgetImages::info(const QString &path) const {
    const QFileInfo file(path);
    QImageReader reader(path);
    if (const auto reason = validate(file,reader); !reason.isEmpty()) return {{"error",reason}};
    return {{"path",file.absoluteFilePath()},{"url",QUrl::fromLocalFile(file.absoluteFilePath())},
            {"name",file.fileName()},{"format",QString::fromLatin1(reader.format()).toUpper()},
            {"width",reader.size().width()},{"height",reader.size().height()}};
}

QVariantMap WidgetImages::selectImage(const QUrl &file) const {
    return info(local(file) ? file.toLocalFile() : QString());
}

void WidgetImages::convert(const QString &path, int variant, const QUrl &folder) {
    if (working) return;
    const auto format = formats().value(variant).toLower().toLatin1();
    if (format.isEmpty()) return emit finished(path,{},"Choose an available output format.");
    working = true;
    emit busyChanged();
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher,&QFutureWatcher<Result>::finished,this,[this,watcher,path]{
        const auto result = watcher->result();
        watcher->deleteLater();
        working = false;
        emit busyChanged();
        emit finished(path,result.output,result.error);
    });
    QPromise<Result> promise;
    promise.start();
    watcher->setFuture(promise.future());
    QThreadPool::globalInstance()->start([path,format,folder,promise=std::move(promise)]() mutable {
        promise.addResult(saveCopy(path,format,folder));
        promise.finish();
    });
}
