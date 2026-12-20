#pragma once
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QVariantList>
#include <QtEndian>

namespace CursorThemes {
inline QStringList roots() {
    auto paths=qEnvironmentVariable("XCURSOR_PATH").split(':',Qt::SkipEmptyParts);
    if (paths.isEmpty()) {
        paths << QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+"/icons"
              << QDir::homePath()+"/.icons";
        for (const auto &path : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
            paths << path+"/icons";
        paths << "/usr/local/share/icons" << "/usr/share/icons";
    }
    for (auto &path : paths)
        if (path.startsWith("~/")) path.replace(0,1,QDir::homePath());
    paths.removeDuplicates();
    return paths;
}
inline bool valid(const QString &name) {
    static const QRegularExpression allowed("^[A-Za-z0-9_+-][A-Za-z0-9_. +\\-]{0,99}\\z");
    return allowed.match(name).hasMatch();
}
inline QString file(const QString &name) {
    if (!valid(name)) return {};
    for (const auto &root : roots())
        for (auto icon : {"left_ptr","default","arrow"}) {
            QFileInfo path(root+"/"+name+"/cursors/"+icon);
            if (path.isFile() && path.isReadable()) return path.absoluteFilePath();
        }
    return {};
}

// Xcursor stores little-endian premultiplied ARGB images. Decode only the
// closest nominal size and the first frame of an animated pointer.
inline QString preview(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size()<16 || f.size()>8*1024*1024) return {};
    const auto bytes=f.readAll();
    const auto n=quint64(bytes.size());
    if (n<16 || !bytes.startsWith("Xcur")) return {};
    auto u=[&](quint64 at){ return qFromLittleEndian<quint32>(bytes.constData()+at); };
    const quint64 toc=u(4), count=u(12);
    if (toc<16 || count>8192 || toc+12*count>n) return {};
    quint64 pos=0;
    int score=10000;
    for (quint64 i=0;i<count;++i) {
        const auto row=toc+12*i;
        if (u(row)!=0xfffd0002 || u(row+4)>1024) continue;
        const int distance=qAbs(int(u(row+4))-48);
        if (distance<score) { score=distance; pos=u(row+8); }
    }
    if (!pos || pos+36>n || u(pos+4)!=0xfffd0002 || u(pos)<36) return {};
    const quint64 pixels=pos+u(pos), w=u(pos+16), h=u(pos+20);
    if (!w || !h || w>512 || h>512 || pixels+4*w*h>n) return {};
    QImage img(int(w),int(h),QImage::Format_ARGB32_Premultiplied);
    for (quint64 i=0;i<w*h;++i) reinterpret_cast<QRgb *>(img.bits())[i]=u(pixels+i*4);
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    if (!img.save(&buf,"PNG")) return {};
    return "data:image/png;base64,"+QString::fromLatin1(png.toBase64());
}
inline QVariantList list() {
    QStringList names;
    for (const auto &root : roots()) {
        const QDir d(root);
        for (const auto &name : d.entryList(QDir::Dirs|QDir::NoDotAndDotDot))
            if (valid(name) && d.exists(name+"/cursors")) names << name;
    }
    names.removeDuplicates();
    names.sort(Qt::CaseInsensitive);
    QVariantList items;
    for (const auto &name : names) {
        const auto icon=preview(file(name));
        if (!icon.isEmpty()) items << QVariantMap{{"name",name},{"icon",icon}};
    }
    return items;
}
}
