#pragma once
#include "Appearance.h"
#include "Desk.h"
#include <LayerShellQt/Window>
#include <QEvent>
#include <QQuickView>
#include <QQuickItem>
#include <memory>
#include <QScreen>
#include <QTimer>
#include <QSignalBlocker>
#include <QVariantAnimation>

void commitBarGeometry(QQuickView *view);

// A controller belongs to one output. A revealed auto-hidden panel is an
// overlay, so crossing its edge never resizes a maximized application.
class BarLayer final : public QObject {
    Q_OBJECT
    using Layer = LayerShellQt::Window;
    std::unique_ptr<QQuickView> hint;
    QQuickView *view;
    Layer *layer;
    Appearance &appearance;
    Desk &desk;
    QTimer delay;
    QVariantAnimation slide;
    bool inside = false;
    bool floating = false;
    bool hideTarget = false;
    int edge = -1;
    int thickness = 0;
    int mode = -1;
    QSize geometry;
    qreal progress = 0;

    bool eventFilter(QObject *object,QEvent *event) override {
        if (object == view) {
            switch (event->type()) {
            case QEvent::DragEnter:
            case QEvent::DragMove:
            case QEvent::Enter:
            case QEvent::MouseMove:
                if (!inside) { inside = true; schedule(); }
                break;
            case QEvent::DragLeave:
            case QEvent::Drop:
            case QEvent::Leave:
                hint.reset();
                inside = false;
                schedule();
                break;
            case QEvent::MouseButtonPress:
                if (progress > .5) {
                    inside = true;
                    schedule(true);
                    return true;
                }
                break;
            default: break;
            }
        }
        return false;
    }

    void position(qreal amount) {
        progress = amount;
        // Keep two logical rows on-screen for Enter without reserving them.
        const int offset = -qRound((thickness - 2) * amount);
        const QMargins margins(edge == 2 ? offset : 0, edge == 1 ? offset : 0,
                               edge == 3 ? offset : 0, edge == 0 ? offset : 0);
        if (layer->margins() == margins) return;
        layer->setMargins(margins);
        commitBarGeometry(view);
    }

    void animate() {
        slide.stop();
        const qreal end = hideTarget ? 1. : 0.;
        const auto options = appearance.options();
        if (end == progress || !options.value("animations",true).toBool()) {
            position(end);
            return;
        }
        // Reversing a slide must not emit the previous animation's end.
        {
            const QSignalBlocker blocked(&slide);
            slide.setStartValue(progress);
            slide.setEndValue(end);
        }
        slide.setDuration(qMax(35, int(15800 * qAbs(progress - end) /
                                       qBound(40,options.value("motionSpeed",100).toInt(),220))));
        slide.setEasingCurve(hideTarget ? QEasingCurve::InCubic : QEasingCurve::OutCubic);
        slide.start();
    }

    void schedule(bool immediate = false) {
        const bool next = floating && !inside && desk.popup().isEmpty();
        if (next == hideTarget && !immediate) return;
        delay.stop();
        hideTarget = next;
        const auto options = appearance.options();
        const int ms = hideTarget ? options.value("barHideDelay",460).toInt()
                                  : options.value("barRevealDelay",100).toInt();
        if (immediate || ms == 0 || !desk.popup().isEmpty()) animate();
        else delay.start(ms);
    }

    template<typename L> static void desired(L *window,const QSize &size) {
        if constexpr (requires {window->setDesiredSize(size);})
            window->setDesiredSize(size);
    }

    void configure() {
        if (!view->screen()) return;
        const auto options = appearance.options();
        const int nextEdge = options.value("barEdge").toInt();
        const int nextMode = options.value("barAutoHide").toInt();
        const int nextThickness = qBound(44,options.value("barHeight",48).toInt(),84);
        const auto area = view->screen()->size();
        const bool moved = edge != nextEdge || geometry != area || thickness != nextThickness;
        const bool overlay = nextMode == 2 || (nextMode != 0 && desk.barCovered(view->screen()->name()));
        const bool changed = floating != overlay || mode != nextMode;
        if (edge != nextEdge) inside = false;
        mode = nextMode;
        floating = overlay;
        edge = nextEdge;
        thickness = nextThickness;
        geometry = area;
        const bool vertical = edge >= 2;
        if (moved) {
            hint.reset();
            slide.stop();
            layer->setAnchors(vertical
                ? Layer::Anchors(edge == 2 ? Layer::AnchorLeft : Layer::AnchorRight)
                    | Layer::AnchorTop | Layer::AnchorBottom
                : Layer::Anchors(edge == 1 ? Layer::AnchorTop : Layer::AnchorBottom)
                    | Layer::AnchorLeft | Layer::AnchorRight);
            view->resize(vertical ? QSize(thickness,area.height()) : QSize(area.width(),thickness));
            desired(layer,vertical ? QSize(thickness,0) : QSize(0,thickness));
            position(0);
        }
        if (moved || changed) {
            layer->setExclusiveZone(floating ? -1 : thickness);
            if (!floating) {
                delay.stop(); slide.stop(); hideTarget = false; position(0);
            } else {
                hideTarget = false;
                schedule();
            }
            commitBarGeometry(view);
        }
    }

  public:
    // A Qt Quick popup placed inside a thin panel can cover the button
    // that triggered it. Use an input-transparent surface beyond the rail.
    Q_INVOKABLE void showHint(const QString &label, int center) {
        hint.reset();
        if (label.isEmpty() || !view->screen() || !desk.popup().isEmpty() || hideTarget)
            return;
        const bool vertical = edge >= 2;
        const int gap = thickness + 6;
        auto tip = std::make_unique<QQuickView>(view->engine(), nullptr);
        tip->setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
        tip->setScreen(view->screen());
        tip->setColor(Qt::transparent);
        tip->setResizeMode(QQuickView::SizeRootObjectToView);
        auto *overlay = Layer::get(tip.get());
        overlay->setScope("luma-tooltip");
        overlay->setLayer(Layer::LayerOverlay);
        overlay->setExclusiveZone(-1);
        overlay->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        tip->setInitialProperties({{"label",label.left(200)}});
        tip->setSource(view->source().resolved(QUrl("BarHint.qml")));
        auto *root = tip->rootObject();
        if (!root) return;
        const int w = qBound(1, qCeil(root->implicitWidth()), qMax(1,geometry.width()-16-(vertical ? gap : 0)));
        const int h = qBound(1, qCeil(root->implicitHeight()), qMax(1,geometry.height()-16-(vertical ? 0 : gap)));
        const int x = vertical ? gap : qBound(8,center-w/2,qMax(8,geometry.width()-w-8));
        const int y = vertical ? qBound(8,center-h/2,qMax(8,geometry.height()-h-8)) : gap;
        overlay->setAnchors(Layer::Anchors(edge == 0 ? Layer::AnchorBottom : Layer::AnchorTop)
                          | (edge == 3 ? Layer::AnchorRight : Layer::AnchorLeft));
        overlay->setMargins(QMargins(edge == 3 ? 0 : x, edge == 0 ? 0 : y, edge == 3 ? x : 0, edge == 0 ? y : 0));
        desired(overlay,QSize(w,h));
        tip->resize(w,h);
        tip->show();
        hint = std::move(tip);
    }

    BarLayer(QQuickView *v, Layer *shellLayer, Appearance &store, Desk &controller)
        : QObject(v), view(v), layer(shellLayer), appearance(store), desk(controller) {
        v->setInitialProperties({{"hintLayer",QVariant::fromValue(this)}});
        delay.setSingleShot(true);
        connect(&delay,&QTimer::timeout,this,&BarLayer::animate);
        connect(&slide,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){position(v.toReal());});
        connect(&desk,&Desk::barCoverageChanged,this,&BarLayer::configure);
        connect(&desk,&Desk::popupChanged,this,[this]{schedule();});
        connect(&store,&Appearance::changed,this,&BarLayer::configure);
        connect(v->screen(),&QScreen::geometryChanged,this,&BarLayer::configure);
        v->installEventFilter(this);
        configure();
    }
};
