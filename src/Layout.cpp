#include "Layout.h"
#include <algorithm>
#include <QRect>

namespace {
QVariantMap box(const QRect &r) {
    return {{"x", r.x()}, {"y", r.y()}, {"w", r.width()}, {"h", r.height()}};
}
} // namespace
QVariantMap Layout::plan(const QVariantMap &v, int w, int h) const {
    // All clients (Studio and the CLI) use the same geometry; never send it to the live WM.
    if (w < 480 || h < 320 || w > 32768 || h > 32768)
        return {};
    const auto type = v.value("layout").toString();
    const bool tiles = type == "tiling", classic = type == "classic";
    if (!tiles && !classic && type != "floating")
        return {};
    const int gap = std::clamp(v.value("gap").toInt(), 0, 32);
    const int offset = tiles ? gap : 0;
    const bool panelOn = v.value("panel").toBool();
    const bool dockOn = v.value("dock").toBool();
    const int panelH = panelOn ? (classic ? 54 : 36) : 0;
    const int dockW = std::min(w - 2 * gap, 392);
    const bool taskDock = classic && panelOn;
    const int dockH = dockOn ? (taskDock ? 50 : 64) : 0;
    const int dockBottom = taskDock ? 2 : std::max(gap, 10);
    const int insetTop = gap + (classic ? 0 : panelH + offset);
    const int insetBottom = gap + std::max(classic ? panelH : 0, dockOn ? dockH + dockBottom : 0);
    const QRect usable(gap, insetTop, w - 2 * gap, h - insetTop - insetBottom);
    QVariantMap result{
        {"usable", box(usable)},
        {"panel", box({offset, classic ? h - panelH : offset, panelOn ? w - 2 * offset : 0, panelH})},
        {"dock", box({(w - dockW) / 2, h - dockH - dockBottom, dockOn ? dockW : 0, dockH})}};
    if (tiles) {
        const int left = qRound((usable.width() - gap) * 0.55);
        const int top = (usable.height() - gap) / 2;
        const int x = usable.x() + left + gap, right = usable.width() - left - gap;
        result["files"] = box({usable.x(), usable.y(), left, usable.height()});
        result["settings"] = box({x, usable.y(), right, top});
        result["network"] = box({x, usable.y() + top + gap, right, usable.height() - gap - top});
    } else {
        const auto place = [&](double x, double y, double width, double height) {
            return box({usable.x() + qRound(x * usable.width()),
                        usable.y() + qRound(y * usable.height()), qRound(width * usable.width()),
                        qRound(height * usable.height())});
        };
        result["files"] = classic ? place(.036, .08, .525, .84) : place(.032, .065, .535, .85);
        result["settings"] = classic ? place(.574, .045, .41, .526) : place(.552, .444, .425, .537);
        result["network"] = classic ? place(.685, .595, .299, .383) : place(.68, .021, .294, .388);
    }
    return result;
}
