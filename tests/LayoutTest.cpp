#include "Layout.h"
#include <QRect>
#include <QDebug>
int main() {
    Layout layout;
    for (QString mode : {"tiling", "floating", "classic"})
        for (int gap : {0, 12, 32})
            for (bool panel : {false, true})
                for (bool dock : {false, true})
                    for (QSize sz :
                         {QSize(480, 320), QSize(1081, 721), QSize(1920, 1080), QSize(3439, 1441)}) {
                        QVariantMap v{{"gap", gap}, {"panel", panel}, {"dock", dock}, {"layout", mode}};
                        auto map = layout.plan(v, sz.width(), sz.height());
                        auto r = [&](const char *key) {
                            auto b = map.value(key).toMap();
                            return QRect(b["x"].toInt(), b["y"].toInt(), b["w"].toInt(), b["h"].toInt());
                        };
                        QRect bounds(QPoint(), sz), f = r("files"), s = r("settings"), n = r("network");
                        for (auto rect : {f, s, n}) {
                            if (!rect.isValid() || !bounds.contains(rect) ||
                                !r("usable").contains(rect) || rect.intersects(r("dock")) ||
                                rect.intersects(r("panel"))) {
                                qCritical() << mode << gap << panel << dock << sz << rect << map;
                                return 1;
                            }
                        }
                        if (mode == "tiling" &&
                            (s.left() - f.right() != gap + 1 || n.top() - s.bottom() != gap + 1 ||
                             f.bottom() != n.bottom() || n.right() != s.right() || s.top() != f.top()))
                            return 2;
                    }
    return 0;
}
