#include "WallpaperWeb.h"
#include "WebAccess.h"
#include <QQuickWebEngineDownloadRequest>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#include <QMimeDatabase>
#include <QBuffer>
#include <QUuid>

namespace {
class Requests final : public QWebEngineUrlRequestInterceptor {
public:
    Requests(bool online, QObject *owner) : QWebEngineUrlRequestInterceptor(owner), internet(online) {}
    void interceptRequest(QWebEngineUrlRequestInfo &info) override {
        const auto target = info.requestUrl();
        const auto scheme = target.scheme();
        if (scheme == "data" || scheme == "blob" || target == QUrl("about:blank")) return;
        if (!internet) {
            const auto origin = info.initiator();
            info.block(scheme != "luma-wall" || info.requestMethod() != "GET" ||
                (!origin.isEmpty() && origin.scheme() == "luma-wall" && origin.host() != target.host()));
            return;
        }
        const auto host = target.host();
        const bool trusted = host == "steamcommunity.com" || host.endsWith(".steamcommunity.com")
            || host.endsWith(".steamstatic.com") || host.endsWith(".steamusercontent.com")
            || host == "steamuserimages-a.akamaihd.net" || host == "steamcommunity-a.akamaihd.net"
            || host == "api.steampowered.com";
        info.block(scheme != "https" || !target.userInfo().isEmpty() || target.port(443) != 443 || !trusted);
    }
private:
    const bool internet;
};

QQuickWebEngineProfile *makeProfile(QObject *owner, bool online) {
    auto *profile = new QQuickWebEngineProfile(owner);
    profile->setOffTheRecord(true);
    profile->setHttpCacheType(QQuickWebEngineProfile::MemoryHttpCache);
    profile->setUrlRequestInterceptor(new Requests(online, profile));
    QObject::connect(profile, &QQuickWebEngineProfile::downloadRequested, profile,
        [](QQuickWebEngineDownloadRequest *request) { request->cancel(); });
    return profile;
}
}

class WallpaperWeb::Handler final : public QWebEngineUrlSchemeHandler {
public:
    using QWebEngineUrlSchemeHandler::QWebEngineUrlSchemeHandler;
    struct Page { QString root, entry; QByteArray scene; };
    QHash<QString, Page> pages;

    void requestStarted(QWebEngineUrlRequestJob *job) override {
        const QUrl url = job->requestUrl();
        const auto page = pages.value(url.host());
        const auto origin = job->initiator();
        if (!page.scene.isEmpty()) {
            // The project supplies only data and WebGL shaders. The scripts
            // and document are always shipped by Luma, never by the archive.
            if (job->requestMethod() != "GET" || (!origin.isEmpty() && origin.host() != url.host())) {
                job->fail(QWebEngineUrlRequestJob::RequestDenied);
                return;
            }
            QByteArray data, mime;
            const auto file = url.path();
            if (file == "/") {
                mime = "text/html";
                data = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<link rel="stylesheet" href="screen.css"></head><body>
<script src="SceneShaders.js"></script><script src="SceneRenderer.js"></script>
<script src="start.js"></script></body></html>)HTML";
            } else if (file == "/screen.css") {
                mime = "text/css";
                data = "body,canvas{display:block;margin:0;width:100vw;height:100vh;overflow:hidden;background:black}";
            } else if (file == "/scene.json") {
                mime = "application/json";
                data = page.scene;
            } else if (file == "/start.js") {
                mime = "text/javascript";
                data = R"JS((async () => {
                    try {
                        const response = await fetch('scene.json');
                        if (!response.ok) throw Error('Scene data unavailable');
                        await window.lumaScene.start(await response.json());
                    } catch (error) {
                        window.lumaSceneError = String(error.message || error).slice(0, 300);
                    }
                })();)JS";
            } else if (file == "/SceneShaders.js" || file == "/SceneRenderer.js") {
                mime = "text/javascript";
                QFile script(QDir::cleanPath(WebAccess::base()+".."+file));
                if (script.open(QIODevice::ReadOnly)) data = script.readAll();
            }
            if (data.isEmpty()) {
                job->fail(QWebEngineUrlRequestJob::UrlNotFound);
                return;
            }
            auto *buffer = new QBuffer(job);
            buffer->setData(data);
            buffer->open(QIODevice::ReadOnly);
            job->setAdditionalResponseHeaders({
                {"Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; "
                 "connect-src 'self'; img-src data: blob:; base-uri 'none'; form-action 'none'"},
                {"X-Content-Type-Options", "nosniff"}
            });
            job->reply(mime,buffer);
            return;
        }
        const auto path = WebProject::asset(page.root, url.path(QUrl::FullyDecoded).mid(1));
        if (path.isEmpty() || job->requestMethod() != "GET" ||
            (WebProject::isHtml(path) && page.entry != path) ||
            (!origin.isEmpty() && origin.scheme() == "luma-wall" && origin.host() != url.host())) {
            job->fail(QWebEngineUrlRequestJob::RequestDenied);
            return;
        }
        auto *file = new QFile(path, job);
        if (!file->open(QIODevice::ReadOnly)) {
            job->fail(QWebEngineUrlRequestJob::UrlNotFound);
            return;
        }
        const auto mime = QMimeDatabase().mimeTypeForFile(path,QMimeDatabase::MatchExtension).name().toLatin1();
        job->setAdditionalResponseHeaders({
            {"Content-Security-Policy", "default-src 'none'; script-src 'self' 'unsafe-inline' 'wasm-unsafe-eval'; "
                "style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; font-src 'self' data:; "
                "media-src 'self' blob: data:; connect-src 'self'; base-uri 'none'; form-action 'none'; "
                "frame-src 'none'; object-src 'none'; worker-src 'none'"},
            {"X-Content-Type-Options", "nosniff"},
            {"Permissions-Policy", "camera=(), microphone=(), geolocation=(), display-capture=()"}
        });
        job->reply(mime, file);
    }
};

void WallpaperWeb::initialize() {
    QWebEngineUrlScheme scheme("luma-wall");
    scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
    scheme.setFlags(QWebEngineUrlScheme::CorsEnabled | QWebEngineUrlScheme::FetchApiAllowed);
    QWebEngineUrlScheme::registerScheme(scheme);
    QtWebEngineQuick::initialize();
}

QQuickWebEngineProfile *WallpaperWeb::local() {
    if (!offline) {
        offline = makeProfile(this, false);
        handler = new Handler(offline);
        offline->installUrlSchemeHandler("luma-wall", handler);
    }
    return offline;
}

QQuickWebEngineProfile *WallpaperWeb::workshop() {
    if (!online) online = makeProfile(this, true);
    return online;
}

QUrl WallpaperWeb::openScene(SceneSurface *surface) {
    if (!surface || !surface->gpu()) return {};
    local();
    const auto host = QUuid::createUuid().toString(QUuid::Id128);
    handler->pages.insert(host, {{}, {}, surface->gpuData()});
    return QUrl("luma-wall://" + host + "/");
}

QUrl WallpaperWeb::open(const QUrl &file, bool preview) {
    const auto row = WebProject::fromFile(file);
    if (row.isEmpty() || (!preview && !WebAccess::approved(file))) return {};
    local();
    const auto host = QUuid::createUuid().toString(QUuid::Id128);
    const auto root = row["root"].toString();
    const auto path = row["url"].toUrl().toLocalFile();
    handler->pages.insert(host, {root, path, {}});
    QUrl url;
    url.setScheme("luma-wall");
    url.setHost(host);
    url.setPath("/"+QDir(root).relativeFilePath(path));
    return url;
}

void WallpaperWeb::close(const QUrl &document) {
    if (handler) handler->pages.remove(document.host());
}

QVariantMap WallpaperWeb::defaults(const QUrl &document) const {
    if (!handler || !handler->pages.contains(document.host())) return {};
    const auto project = handler->pages.value(document.host());
    const auto path = WebProject::asset(project.root, "project.json");
    QFile file(path);
    if (path.isEmpty() || file.size() > 1024*1024 || !file.open(QIODevice::ReadOnly)) return {};
    const auto json = QJsonDocument::fromJson(file.read(1024*1024)).object();
    const auto properties = json["general"].toObject()["properties"].toObject();
    QVariantMap result;
    for (auto it = properties.begin(); it != properties.end() && result.size() < 128; ++it) {
        const auto property = it.value().toObject();
        const auto value = property["value"];
        static const QSet<QString> types{"bool","checkbox","color","slider","combo","text"};
        if (!types.contains(property["type"].toString()) || it.key().length() > 96 ||
            it.key() == "__proto__" || (!value.isBool() && !value.isDouble() && !value.isString()) ||
            value.toString().size() > 4096) continue;
        result.insert(it.key(),QVariantMap{{"value",value.toVariant()}});
    }
    return result;
}
