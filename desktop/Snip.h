#pragma once

#include <QStringList>

class QGuiApplication;
class QUrl;

// The compositor sends one RGBA frame over stdin. Return "x y width height" for
// a screenshot, prefixed with "video " only after explicit confirmation to record.
// Lens returns "text " and the edited UTF-8 selection after an explicit copy.
// Empty output means cancel and must preserve the clipboard.
int runSnip(QGuiApplication &app, const QStringList &args, const QUrl &qml);
