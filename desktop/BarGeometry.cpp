#include <QQuickView>
#if __has_include(<qpa/qplatformwindow_p.h>)
#include <qpa/qplatformwindow_p.h>
#if QT_CONFIG(wayland)
#include <wayland-client.h>
#define LUMA_NATIVE_BAR_SURFACE
#endif
#endif

// LayerShellQt sends the new margins and exclusive zone as pending state.
// Qt Quick can skip buffer swaps for a static scene, leaving even an entire
// slide pending until the next clock tick. Commit just the layer state on
// the current surface. Let Qt own initial configuration and buffer swaps.
void commitBarGeometry(QQuickView *view) {
#ifdef LUMA_NATIVE_BAR_SURFACE
    // Qt can keep an auto-hidden layer unexposed after fullscreen.
    // It still has a mapped surface and receives pointer events.
    if (view->isVisible()) {
        if (auto *window = view->nativeInterface<QNativeInterface::Private::QWaylandWindow>()) {
            if (auto *surface = window->surface()) {
                wl_surface_commit(surface);
                return;
            }
        }
    }
#endif
    view->update();
}
