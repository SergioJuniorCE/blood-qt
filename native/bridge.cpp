#include "bridge.h"
#include <QDir>
#include <QEventLoop>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlPropertyMap>
#include <QQueue>
#include <QTimer>
#include <QWindow>
#include <cstring>
#include <memory>

namespace {
QString utf8(const char *p, size_t n) {
    return n ? QString::fromUtf8(p, qsizetype(n)) : QStringLiteral("");
}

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

    void quit() {
        running = false;
        loop.quit();
    }

    QQmlPropertyMap fields;
    QQueue<QByteArray> messages;
    QEventLoop loop;
    bool running = true;
};

// Destruction order matters. QML bindings may still use the channel during shutdown.
struct Runtime {
    int argc = 1;
    char name[9] = "blood-qt";
    char *argv[2] = {name, nullptr};
    QGuiApplication app{argc, argv};
    Channel channel;
    QQmlApplicationEngine engine;

    Runtime() {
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

int32_t bqt_load(const char *p, size_t n) {
    if (!runtime) return 0;
    auto &engine = runtime->engine;
    const auto before = engine.rootObjects().size();
    engine.load(QUrl::fromLocalFile(QFileInfo(utf8(p, n)).absoluteFilePath()));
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
    auto doc = QJsonDocument::fromJson(QByteArray::fromRawData(v, qsizetype(len)));
    if (doc.isNull()) return 0;
    runtime->channel.fields.insert(utf8(key, n), doc.toVariant());
    return 1;
}

int32_t bqt_wait(int32_t ms) {
    if (!runtime) return 0;
    auto &c = runtime->channel;
    if (c.running && c.messages.isEmpty() && ms > 0) {
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &c.loop, &QEventLoop::quit);
        timer.start(ms);
        c.loop.exec();
    } else {
        QCoreApplication::processEvents();
    }
    return c.running;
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
