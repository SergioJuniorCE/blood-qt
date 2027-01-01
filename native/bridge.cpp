#include "bridge.h"
#ifdef BQT_FONTS
#include <QFontDatabase>
#include <private/qfontdatabase_p.h>
#endif
#ifdef BQT_SHARED_GRAPHICS
#include <QQuickGraphicsDevice>
#include <private/qquickwindow_p.h>
#include <rhi/qrhi.h>
#endif
#include <QLocale>
#include <QAbstractNativeEventFilter>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlPropertyMap>
#include <QQueue>
#include <QQuickWindow>
#include <QResource>
#include <QSet>
#include <QTimer>
#include <QWindow>
#include <cstring>
#include <memory>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
QString utf8(const char *p, size_t n) {
    return n ? QString::fromUtf8(p, qsizetype(n)) : QStringLiteral("");
}

#ifdef BQT_SHARED_GRAPHICS
// Qt Quick opens the graphics card anew for each window, and a driver may take tens of megabytes and a dozen threads
// each time. Here all windows share one opening, which Qt allows when one thread draws them all. A hidden window also
// gives back the images it is drawn to, and gets new ones when it shows.
class Graphics final : public QObject {
public:
    Graphics(QObject *app, std::unique_ptr<QRhi> &card) : rhi(card) {
        if (qgetenv("QSG_RENDER_LOOP") == "basic" && qgetenv("QT_QUICK_BACKEND") != "software") app->installEventFilter(this);
    }

    bool eventFilter(QObject *object, QEvent *event) override {
        if (event->type() != QEvent::Show && event->type() != QEvent::Hide) return false;
        auto *window = qobject_cast<QQuickWindow *>(object);
        if (!window) return false;
        if (event->type() == QEvent::Show) share(window);
        // Not inside the frame that hid it
        else QTimer::singleShot(0, window, [window] { release(window); });
        return false;
    }

    static void release(QQuickWindow *window) {
        auto *d = QQuickWindowPrivate::get(window);
        if (window->isVisible() || !d->swapchain || !d->rhi || d->rhi->isRecordingFrame()) return;
        // As Qt does it when a native window goes
        delete d->rpDescForSwapchain;
        d->rpDescForSwapchain = nullptr;
        delete d->swapchain;
        d->swapchain = nullptr;
        delete d->depthStencilForSwapchain;
        d->depthStencilForSwapchain = nullptr;
        d->hasActiveSwapchain = d->hasRenderableSwapchain = d->swapchainJustBecameRenderable = false;
    }

private:
    static std::unique_ptr<QRhi> create() {
        QRhi::Flags flags = QRhi::SuppressSmokeTestWarnings;
        if (qEnvironmentVariableIntValue("QSG_RHI_PREFER_SOFTWARE_RENDERER")) flags |= QRhi::PreferSoftwareRenderer;
        const auto api = QQuickWindow::graphicsApi();
#ifdef Q_OS_WIN
        if (api == QSGRendererInterface::Direct3D11) {
            QRhiD3D11InitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::D3D11, &params, flags));
        }
#endif
        if (api == QSGRendererInterface::Null) {
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params, flags));
        }
        return nullptr;
    }

    void share(QQuickWindow *window) {
        if (known.contains(window) || QQuickWindowPrivate::get(window)->rhi) return;
        if (!tried) {
            tried = true;
            rhi = create();
        }
        // Without one, Qt opens the card for the window by itself
        if (!rhi) return;
        known.insert(window);
        connect(window, &QObject::destroyed, this, [this, window] { known.remove(window); });
        connect(window, &QQuickWindow::sceneGraphInvalidated, this, &Graphics::renew, Qt::DirectConnection);
        window->setGraphicsDevice(QQuickGraphicsDevice::fromRhi(rhi.get()));
    }

    // A driver update or crash ends every use of the card. Qt has each window let go of it and ask again.
    void renew() {
        if (!rhi || !rhi->isDeviceLost()) return;
        // The other windows still have to let go of the old one
        QTimer::singleShot(0, this, [old = std::shared_ptr<QRhi>(rhi.release())] {});
        rhi = create();
        for (auto *window : std::as_const(known))
            window->setGraphicsDevice(rhi ? QQuickGraphicsDevice::fromRhi(rhi.get()) : QQuickGraphicsDevice());
    }

    std::unique_ptr<QRhi> &rhi;
    QSet<QQuickWindow *> known;
    bool tried = false;
};
#endif

class Channel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QQmlPropertyMap *state READ state CONSTANT)
public:
    QQmlPropertyMap *state() { return &fields; }

    Q_INVOKABLE bool send(const QString &message) {
        if (messages.size() >= 256 || message.size() > 65536)
            return false;
        messages.enqueue(message.toUtf8());
        loop.quit();
        return true;
    }

    // The native handle of a window, such as an HWND, as a decimal string. "0" until the window is first shown.
    Q_INVOKABLE QString windowId(QObject *window) const {
        const auto *w = qobject_cast<QWindow *>(window);
        return QString::number(w && w->handle() ? quint64(w->winId()) : 0);
    }

    // Gives back what a hidden window holds on the graphics card. It is made again when the window shows.
    Q_INVOKABLE bool releaseGraphics(QObject *window) const {
        auto *w = qobject_cast<QQuickWindow *>(window);
        if (!w || w->isVisible()) return false;
        // Qt releases them only for a window that doesn't keep them
        w->setPersistentGraphics(false);
        w->setPersistentSceneGraph(false);
        w->releaseResources();
        w->setPersistentGraphics(true);
        w->setPersistentSceneGraph(true);
        return true;
    }

    void quit() {
        running = false;
        loop.quit();
    }

    QQmlPropertyMap fields;
    QQueue<QByteArray> messages;
    // What each key was last set to, as a hash. A repeat costs no parsing and no bindings.
    QHash<QByteArray, QByteArray> sent;
    QEventLoop loop;
    QTimer timer;
    bool running = true;
};

#ifdef Q_OS_WIN
// Another thread ends the wait early by posting "BloodQtWake" to this one with PostThreadMessage.
struct Waker final : QAbstractNativeEventFilter {
    explicit Waker(Channel &c) : channel(c) {}
    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override {
        const auto *m = static_cast<const MSG *>(message);
        if (m->hwnd || m->message != wake) return false;
        channel.loop.quit();
        return true;
    }
    const UINT wake = RegisterWindowMessageW(L"BloodQtWake");
    Channel &channel;
};
#endif

// Destruction order matters. QML bindings may still use the channel during shutdown.
struct Runtime {
    // Before the app, which reads it
    const bool prepared = prepare();
#ifdef BQT_SHARED_GRAPHICS
    // Outlives the app, which cleans up windows that are left when it ends
    std::unique_ptr<QRhi> card;
#endif
    int argc = 1;
    char name[9] = "blood-qt";
    char *argv[2] = {name, nullptr};
    QGuiApplication app{argc, argv};
    Channel channel;
#ifdef BQT_SHARED_GRAPHICS
    Graphics graphics{&app, card};
#endif
    QQmlApplicationEngine engine;
#ifdef Q_OS_WIN
    Waker waker{channel};
#endif

    static bool prepare() {
#ifdef Q_OS_WIN
        // Direct3D draws every window, so none needs a second surface for GDI, nor a thread to follow the screen's rate
        if (!qEnvironmentVariableIsSet("QT_QPA_DISABLE_REDIRECTION_SURFACE") && qgetenv("QT_QUICK_BACKEND") != "software")
            _putenv_s("QT_QPA_DISABLE_REDIRECTION_SURFACE", "1");
        if (!qEnvironmentVariableIsSet("QT_D3D_NO_VBLANK_THREAD")) _putenv_s("QT_D3D_NO_VBLANK_THREAD", "1");
        // One thread draws all windows, so they can share the graphics card
        if (!qEnvironmentVariableIsSet("QSG_RENDER_LOOP")) _putenv_s("QSG_RENDER_LOOP", "basic");
        // Qt reads the C runtime's copy. Programs started from here get Windows' copy
        SetEnvironmentVariableW(L"QT_QPA_DISABLE_REDIRECTION_SURFACE", nullptr);
        SetEnvironmentVariableW(L"QT_D3D_NO_VBLANK_THREAD", nullptr);
        SetEnvironmentVariableW(L"QSG_RENDER_LOOP", nullptr);
#endif
        return true;
    }

    Runtime() {
#ifdef Q_OS_WIN
        app.installNativeEventFilter(&waker);
#endif
        channel.timer.setSingleShot(true);
        channel.timer.setTimerType(Qt::CoarseTimer);
        QObject::connect(&channel.timer, &QTimer::timeout, &channel.loop, &QEventLoop::quit);
        app.setQuitOnLastWindowClosed(false);
        engine.rootContext()->setContextProperty("Blood", &channel);
        QObject::connect(&app, &QGuiApplication::lastWindowClosed, &channel, &Channel::quit);
        QObject::connect(&engine, &QQmlEngine::quit, &channel, &Channel::quit);
        QObject::connect(&engine, &QQmlEngine::exit, &channel, &Channel::quit);
    }
};
std::unique_ptr<Runtime> runtime;
}

int32_t bqt_open() {
    if (runtime || QCoreApplication::instance()) return 0;
    runtime = std::make_unique<Runtime>();
    return 1;
}

void bqt_close() { runtime.reset(); }

void bqt_import(const char *p, size_t n) {
    if (runtime) runtime->engine.addImportPath(QDir(utf8(p, n)).absolutePath());
}

int32_t bqt_resources(const char *p, size_t n) {
    return runtime && QResource::registerResource(QFileInfo(utf8(p, n)).absoluteFilePath());
}

int32_t bqt_load(const char *p, size_t n) {
    if (!runtime) return 0;
    auto &engine = runtime->engine;
    const auto before = engine.rootObjects().size();
    const QString path = utf8(p, n);
    engine.load(path.startsWith(u":/") ? QUrl(u"qrc" + path) : QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()));
    return engine.rootObjects().size() > before;
}

void bqt_text(const char *key, size_t n, const char *v, size_t len) {
    if (runtime) runtime->channel.fields.insert(utf8(key, n), utf8(v, len));
}

void bqt_number(const char *key, size_t n, double v) {
    if (runtime) runtime->channel.fields.insert(utf8(key, n), v);
}

void bqt_bool(const char *key, size_t n, int32_t v) {
    if (runtime) runtime->channel.fields.insert(utf8(key, n), v != 0);
}

int32_t bqt_json(const char *key, size_t n, const char *v, size_t len) {
    if (!runtime || !len) return 0;
    const auto text = QByteArray::fromRawData(v, qsizetype(len));
    const auto hash = QCryptographicHash::hash(text, QCryptographicHash::Sha1);
    auto &last = runtime->channel.sent[QByteArray(key, qsizetype(n))];
    if (last == hash) return 1;
    auto doc = QJsonDocument::fromJson(text);
    if (doc.isNull()) return 0;
    last = hash;
    runtime->channel.fields.insert(utf8(key, n), doc.toVariant());
    return 1;
}

int32_t bqt_wait(int32_t ms) {
    if (!runtime) return 0;
    auto &c = runtime->channel;
    if (c.running && c.messages.isEmpty() && ms > 0) {
        c.timer.start(ms);
        c.loop.exec();
        c.timer.stop();
    } else {
        QCoreApplication::processEvents();
    }
    return c.running;
}

void bqt_trim() {
    if (!runtime) return;
    // Not trimComponentCache: Qt 6.10.2 frees scripts with it that are still in use, and then crashes
    runtime->engine.collectGarbage();
}

int32_t bqt_fallbacks(const char *fonts, size_t n, const char *instead, size_t len) {
    if (!runtime) return 0;
#ifdef BQT_FONTS
    const QStringList wanted = utf8(fonts, n).split(u'\n', Qt::SkipEmptyParts), installed = QFontDatabase::families();
    const QString language = QLocale::system().name().section(u'_', 0, 0);
    QStringList found;
    for (QString name : utf8(instead, len).split(u'\n', Qt::SkipEmptyParts)) {
        bool first = false;
        if (const auto colon = name.indexOf(u':'); colon > 0) {
            first = name.left(colon) == language;
            name.remove(0, colon + 1);
        }
        const bool part = name.startsWith(u'*');
        if (part) name.remove(0, 1);
        for (const QString &family : installed) {
            if (part ? !family.contains(name, Qt::CaseInsensitive) : family.compare(name, Qt::CaseInsensitive) != 0) continue;
            if (!found.contains(family)) first ? found.prepend(family) : found.append(family);
            break;
        }
    }
    if (found.isEmpty()) return 1;
    // What Qt would remember after looking through all of them. It forgets when a font comes or goes.
    auto &known = QFontDatabasePrivate::instance()->fallbacksCache;
    known.setMaxCost(std::max<qsizetype>(known.maxCost(), 256 + wanted.size() * 2 * QFontDatabasePrivate::ScriptCount));
    for (const QString &family : wanted) {
        for (const auto style : {QFont::StyleNormal, QFont::StyleItalic}) {
            for (int script = 0; script < QFontDatabasePrivate::ScriptCount; ++script) {
                auto *list = new QStringList(found);
                if (script == QFontDatabasePrivate::Script_Emoji && list->removeOne(QStringLiteral("Segoe UI Emoji"))) list->prepend(QStringLiteral("Segoe UI Emoji"));
                known.insert({family, style, QFont::AnyStyle, script}, list);
            }
        }
    }
    return 1;
#else
    Q_UNUSED(fonts) Q_UNUSED(n) Q_UNUSED(instead) Q_UNUSED(len)
    return 0;
#endif
}

int32_t bqt_size() {
    if (!runtime || runtime->channel.messages.isEmpty()) return -1;
    return int32_t(runtime->channel.messages.head().size());
}

int32_t bqt_read(char *dst, size_t capacity) {
    const int32_t size = bqt_size();
    if (size < 0 || size_t(size) > capacity || (size && !dst)) return -1;
    auto bytes = runtime->channel.messages.dequeue();
    if (size) std::memcpy(dst, bytes.constData(), size_t(size));
    return size;
}

#include "bridge.moc"
