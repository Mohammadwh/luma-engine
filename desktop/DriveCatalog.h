#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSet>
#include <QStorageInfo>
#include <QVariantList>
#include <algorithm>
#include <utility>

// Files displays user-visible filesystems, not every kernel mount. Use the
// filesystem identity to coalesce Btrfs subvolumes and repeated bind mounts.
namespace DriveCatalog {
inline QString sizeText(qint64 bytes) {
    return QLocale(QLocale::English).formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}
inline QString deviceName(const QString &device) {
    if (!device.startsWith("/dev/")) return device;
    const auto path = device.section('[',0,0);
    const auto real = QFileInfo(path).canonicalFilePath();
    return real.isEmpty() ? path : real;
}
inline QVariantList mounted() {
    QVariantList list;
    for (const auto &volume : QStorageInfo::mountedVolumes()) {
        const auto dir = volume.rootPath();
        if (!volume.isValid() || !volume.isReady() || volume.bytesTotal() <= 0 ||
            volume.bytesAvailable() < 0 || !dir.startsWith('/')) continue;
        const auto device = deviceName(QFile::decodeName(volume.device()));
        if (dir != "/" && dir != "/home" && !dir.startsWith("/run/media/") &&
            !dir.startsWith("/media/") && !dir.startsWith("/mnt/") && !device.startsWith("/dev/")) continue;
        const auto first = dir.section('/',1,1);
        static const QSet<QString> hidden{"boot","efi","usr","var","snap","tmp","etc","opt","sys",
                                          "proc","dev","root",".snapshots","nix"};
        if (hidden.contains(first) || device.startsWith("/dev/loop") ||
            (first == "run" && !dir.startsWith("/run/media/"))) continue;
        list.append(QVariantMap{{"path",dir},{"device",device},{"label",volume.name()},
                    {"format",QString::fromLatin1(volume.fileSystemType())},
                    {"readOnly",volume.isReadOnly()},{"total",volume.bytesTotal()},
                    {"free",volume.bytesAvailable()}});
    }
    return list;
}

// lsblk supplements the mounted list with identified user filesystems. It is
// optional. Never offer a mount action for boot, recovery, swap or raw devices.
inline QVariantList merge(QVariantList volumes, const QByteArray &json, bool hasUdisks) {
    QVariantList rows;
    QSet<QString> seen;
    auto rank = [](const QVariant &row) {
        const auto path = row.toMap().value("path").toString();
        return path == "/" ? 0 : path == "/home" ? 1 : 2;
    };
    std::stable_sort(volumes.begin(),volumes.end(),[&](const auto &a, const auto &b){return rank(a)<rank(b);});
    for (const auto &value : std::as_const(volumes)) {
        auto row = value.toMap();
        const auto path = row.value("path").toString();
        const auto device = row.value("device").toString();
        const auto key = device.startsWith("/dev/") ? device : path;
        const auto total = row.value("total").toLongLong(), free = row.value("free").toLongLong();
        if (total <= 0 || free < 0 || path.isEmpty() || seen.contains(key)) continue;
        seen.insert(key);
        if (path == "/") row["label"] = "System  (/)";
        else if (row.value("label").toString().isEmpty()) row["label"] = QFileInfo(path).fileName();
        row["space"] = sizeText(free) + " free of " + sizeText(total);
        row["ratio"] = std::clamp(1.0 - double(free) / double(total), 0.0, 1.0);
        row["mounted"] = true;
        row["canMount"] = false;
        rows << row;
    }
    static const QSet<QString> devices{"disk","part","crypt","lvm","raid0","raid1","raid5","raid6","raid10","md"};
    static const QSet<QString> formats{"ntfs","ntfs3","exfat","vfat","ext2","ext3","ext4","xfs",
                                      "btrfs","f2fs","udf","iso9660","hfsplus"};
    static const QSet<QString> reserved{"c12a7328-f81f-11d2-ba4b-00a0c93ec93b",
                                        "de94bba4-06d1-4d40-a16a-bfd50179d6ac","0xef","0x27"};
    const auto disks = QJsonDocument::fromJson(json).object().value("blockdevices").toArray();
    for (const auto value : disks) {
        const auto disk = value.toObject();
        const auto block = disk.value("path").toString();
        const auto device = deviceName(block);
        const auto format = disk.value("fstype").toString().toLower();
        const auto size = disk.value("size").toVariant().toLongLong();
        const auto name = disk.value("label").toString();
        if (!block.startsWith("/dev/") || !device.startsWith("/dev/") || device.contains(QChar::Null) ||
            device != QDir::cleanPath(device) || seen.contains(device) || size <= 0 ||
            !devices.contains(disk.value("type").toString()) || !formats.contains(format) ||
            reserved.contains(disk.value("parttype").toString().toLower()) ||
            !disk.value("mountpoints").isArray()) continue;
        const auto points = disk.value("mountpoints").toArray();
        if (std::any_of(points.begin(),points.end(),[](auto p){return !p.isNull();})) continue;
        seen.insert(device);
        rows << QVariantMap{{"label",name.isEmpty() ? sizeText(size)+" volume" : name},
                            {"path",QString()},{"device",device},{"format",format},{"total",size},
                            {"space",sizeText(size)+"  ·  Not mounted"},{"mounted",false},
                            {"canMount",hasUdisks},{"readOnly",disk.value("ro").toBool()}};
    }
    return rows;
}
} // namespace DriveCatalog
