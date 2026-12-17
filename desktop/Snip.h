#pragma once

#include <QStringList>

class QGuiApplication;
class QUrl;

// The compositor sends one RGBA frame over stdin. Return "x y width height" for
// a screenshot, prefixed with "video " only after explicit confirmation to record.
// Empty output means cancel and must preserve the clipboard.
int runSnip(QGuiApplication &app, const QStringList &args, const QUrl &qml);
