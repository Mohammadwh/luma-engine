#pragma once
#include <QDBusArgument>
#include <QUrl>
#include <QVariantMap>
#include <optional>

// Keep the original wire values for current_filter and choices. Display names
// are not identifiers, and two filters may legitimately have the same label.
namespace Chooser {
using Rule = std::pair<uint, QString>;
using Filter = std::pair<QString, QList<Rule>>;
using Pair = std::pair<QString, QString>;
struct Choice {
    QString id, label;
    QList<Pair> items;
    QString initial;
};
enum class Mode { Open, Save, SaveMany };
void registerTypes();
struct Options {
    Mode mode = Mode::Open;
    bool folders = false, multiple = false;
    QList<Filter> filters;
    QList<Choice> choices;
    QStringList names;
    QVariantMap ui;

    bool parse(Mode action, const QString &appId, const QString &title, const QVariantMap &input);
    std::optional<QVariantMap> result(const QList<QUrl> &selected, int filterIndex,
                                      const QVariantMap &values, bool readOnly) const;
};
}
