#include "TitanAnalytics.h"

#include <array>
#include <atomic>

#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QLocale>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QRandomGenerator>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QSettings>
#include <QtCore/QSysInfo>
#include <QtCore/QThread>
#include <QtCore/QUuid>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtQml/QJSEngine>

#include "AppSettings.h"
#include "Fact.h"
#include "FlightTracker.h"
#include "QGCLoggingCategory.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(TitanAnalyticsLog, "TitanAnalytics.TitanAnalytics")

namespace {

// The PostHog project's token: public and write-only, it can only add events
constexpr const char* kApiKey = "phc_ke4XnXFKZorbXK7eMk3DvajAHY6C35C2rE5ox8zdAvae";

// The project is on PostHog's US cloud
constexpr const char* kBatchUrl = "https://us.i.posthog.com/batch/";

constexpr const char* kSettingsGroup = "TitanAnalytics";
constexpr const char* kInstallIdKey = "installId";

// Events gather for this long before they go, and a send gets kSendTimeoutMs
constexpr int kBatchDelayMs = 2000;
constexpr int kSendTimeoutMs = 10000;

// A screen counts once it has been shown this long
constexpr int kScreenSettleMs = 500;

// A session ends after 30 minutes without events, or after a day
constexpr qint64 kSessionIdleMs = 30LL * 60 * 1000;
constexpr qint64 kSessionLimitMs = 24LL * 60 * 60 * 1000;

constexpr qsizetype kMaxQueued = 1000;
constexpr qsizetype kMaxBatch = 100;

// Each different error is sent once a run, and no more than this many of them
constexpr qsizetype kMaxErrors = 50;
constexpr qsizetype kMaxErrorLength = 1000;

// Where the app's errors go, while it sends them; read from any thread
std::atomic<TitanAnalytics*> s_errorTarget{nullptr};
QtMessageHandler s_previousHandler = nullptr;
bool s_handlerInstalled = false;
QMutex s_errorsMutex;
QSet<QString> s_errorsSent;

QString iso8601(const QDateTime& time)
{
    return time.toUTC().toString(Qt::ISODateWithMs);
}

QString osName()
{
#if defined(Q_OS_ANDROID)
    return QStringLiteral("Android");
#elif defined(Q_OS_IOS)
    return QStringLiteral("iOS");
#elif defined(Q_OS_WIN)
    return QStringLiteral("Windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("Mac OS X");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("Linux");
#else
    return QSysInfo::productType();
#endif
}

}  // namespace

TitanAnalytics::TitanAnalytics(QObject* parent)
    : QObject(parent)
{
    _batchTimer.setSingleShot(true);
    _batchTimer.setInterval(kBatchDelayMs);
    (void) connect(&_batchTimer, &QTimer::timeout, this, &TitanAnalytics::_sendNext);

    _screenTimer.setSingleShot(true);
    _screenTimer.setInterval(kScreenSettleMs);
    (void) connect(&_screenTimer, &QTimer::timeout, this, &TitanAnalytics::_reportScreen);
}

TitanAnalytics::~TitanAnalytics()
{
    _removeMessageHandler();
}

TitanAnalytics* TitanAnalytics::instance()
{
    // Destroyed with the application, as a Q_APPLICATION_STATIC would be
    static QPointer<TitanAnalytics> analytics;
    if (!analytics) {
        analytics = new TitanAnalytics(QCoreApplication::instance());
    }
    return analytics;
}

TitanAnalytics* TitanAnalytics::create(QQmlEngine* qmlEngine, QJSEngine* jsEngine)
{
    Q_UNUSED(qmlEngine)
    Q_UNUSED(jsEngine)
    TitanAnalytics* const analytics = instance();
    QJSEngine::setObjectOwnership(analytics, QJSEngine::CppOwnership);
    return analytics;
}

void TitanAnalytics::start()
{
    if (_started) {
        return;
    }
    _started = true;

    _setting = SettingsManager::instance()->appSettings()->sendUsageStatistics();
    (void) connect(_setting, &Fact::rawValueChanged, this, &TitanAnalytics::_settingChanged);

    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroup));
    _installId = settings.value(QLatin1String(kInstallIdKey)).toString();
    if (QUuid::fromString(_installId).isNull()) {
        _installId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue(QLatin1String(kInstallIdKey), _installId);
    }

    _userName = qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME"));
    _common = _commonProperties();
    _network = new QNetworkAccessManager(this);

    s_errorTarget.store(this, std::memory_order_release);
    s_previousHandler = qInstallMessageHandler(&TitanAnalytics::_messageHandler);
    s_handlerInstalled = true;

    _flights = new FlightTracker(this);
    (void) connect(_flights, &FlightTracker::summaryReady, this, &TitanAnalytics::flightSummary);
}

bool TitanAnalytics::_enabled() const
{
    return _started && _setting && _setting->rawValue().toBool();
}

void TitanAnalytics::_settingChanged()
{
    if (!_enabled()) {
        _queue.clear();
        _batchTimer.stop();
    }
}

void TitanAnalytics::screen(const QString& page, const QString& view)
{
    _pendingScreen = screenName(page);
    _pendingView = screenName(view);
    _screenTimer.start();
}

void TitanAnalytics::_reportScreen()
{
    if (_pendingScreen.isEmpty() || (_pendingScreen == _screen)) {
        return;
    }
    _screen = _pendingScreen;

    QJsonObject properties;
    properties[QStringLiteral("$screen_name")] = _screen;
    if (!_pendingView.isEmpty() && (_pendingView != _screen)) {
        properties[QStringLiteral("view")] = _pendingView;
    }
    capture(QStringLiteral("$screen"), properties);
}

void TitanAnalytics::appClosing()
{
    if (_flights) {
        _flights->endAll(QStringLiteral("app_closed"));
    }
}

void TitanAnalytics::capture(const QString& name, const QJsonObject& properties)
{
    if (!_enabled() || name.isEmpty() || (_queue.size() >= kMaxQueued)) {
        return;
    }

    const QDateTime now = QDateTime::currentDateTimeUtc();
    const qint64 nowMs = now.toMSecsSinceEpoch();
    if (_sessionId.isEmpty() || ((nowMs - _lastEventMs) > kSessionIdleMs) ||
        ((nowMs - _sessionStartMs) > kSessionLimitMs)) {
        _sessionId = sessionId(nowMs);
        _sessionStartMs = nowMs;
    }
    _lastEventMs = nowMs;

    Event event{name, iso8601(now), properties};
    // The screen it happened on
    if (!event.properties.contains(QStringLiteral("$screen_name")) && !_screen.isEmpty()) {
        event.properties[QStringLiteral("$screen_name")] = _screen;
    }
    event.properties[QStringLiteral("$session_id")] = _sessionId;
    _queue.append(event);

    if (!_reply && !_batchTimer.isActive()) {
        _batchTimer.start();
    }
}

void TitanAnalytics::timing(const QString& category, const QString& variable, qint64 msecs, const QString& label)
{
    QJsonObject properties;
    properties[QStringLiteral("category")] = category;
    properties[QStringLiteral("variable")] = variable;
    properties[QStringLiteral("duration_ms")] = msecs;
    if (!label.isEmpty()) {
        properties[QStringLiteral("label")] = label;
    }
    capture(QStringLiteral("timing"), properties);
}

void TitanAnalytics::firmwareUpload(const QString& firmware, const QString& board)
{
    QJsonObject properties;
    properties[QStringLiteral("firmware")] = firmware;
    properties[QStringLiteral("board")] = board;
    capture(QStringLiteral("firmware_upload"), properties);
}

void TitanAnalytics::_sendNext()
{
    if (!_enabled()) {
        _queue.clear();
        return;
    }
    if (_queue.isEmpty() || _reply) {
        return;
    }

    const qsizetype count = qMin(_queue.size(), kMaxBatch);
    const QList<Event> batch = _queue.first(count);
    _queue.remove(0, count);

    QNetworkReply* const reply = _post(batch);
    _reply = reply;
    (void) connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (_reply == reply) {
            _reply = nullptr;
        }
        // What happened meanwhile goes now
        _sendNext();
    });
}

QNetworkReply* TitanAnalytics::_post(const QList<Event>& batch)
{
    QNetworkRequest request{QUrl(QString::fromLatin1(kBatchUrl))};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("%1/%2 (%3 %4)")
                          .arg(QCoreApplication::applicationName(), QCoreApplication::applicationVersion(), osName(),
                               QSysInfo::productVersion()));
    request.setTransferTimeout(kSendTimeoutMs);

    QNetworkReply* const reply =
        _network->post(request, batchBody(batch, _installId, _common, QDateTime::currentDateTimeUtc()));
    (void) connect(reply, &QNetworkReply::finished, reply, [reply]() {
        // Offline, a proxy or TLS: the batch is dropped
        if (reply->error() != QNetworkReply::NoError) {
            qCDebug(TitanAnalyticsLog) << "PostHog batch not sent:" << reply->errorString();
        }
        reply->deleteLater();
    });
    return reply;
}

void TitanAnalytics::flush(int msecs)
{
    _removeMessageHandler();
    _batchTimer.stop();
    _screenTimer.stop();
    if (!_started) {
        return;
    }

    QList<QNetworkReply*> replies;
    if (_reply) {
        replies.append(_reply.data());
    }
    if (_enabled() && !_queue.isEmpty()) {
        replies.append(_post(_queue));
        _queue.clear();
    }
    if (replies.isEmpty()) {
        return;
    }

    QEventLoop loop;
    qsizetype pending = replies.size();
    for (QNetworkReply* const reply : replies) {
        (void) connect(reply, &QNetworkReply::finished, &loop, [&loop, &pending]() {
            if (--pending == 0) {
                loop.quit();
            }
        });
    }
    QTimer::singleShot(msecs, &loop, &QEventLoop::quit);
    (void) loop.exec(QEventLoop::ExcludeUserInputEvents);
}

QByteArray TitanAnalytics::batchBody(const QList<Event>& batch, const QString& distinctId, const QJsonObject& common,
                                     const QDateTime& sentAt)
{
    QJsonArray events;
    for (const Event& event : batch) {
        QJsonObject properties = common;
        for (auto it = event.properties.constBegin(); it != event.properties.constEnd(); ++it) {
            properties.insert(it.key(), it.value());
        }
        properties[QStringLiteral("$process_person_profile")] = false;

        QJsonObject item;
        item[QStringLiteral("event")] = event.name;
        item[QStringLiteral("distinct_id")] = distinctId;
        item[QStringLiteral("timestamp")] = event.timestamp;
        item[QStringLiteral("properties")] = properties;
        events.append(item);
    }

    QJsonObject body;
    body[QStringLiteral("api_key")] = QString::fromLatin1(kApiKey);
    body[QStringLiteral("historical_migration")] = false;
    body[QStringLiteral("sent_at")] = iso8601(sentAt);
    body[QStringLiteral("batch")] = events;
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QJsonObject TitanAnalytics::_commonProperties()
{
    // What every event carries: the app, the operating system, the language, the screen and the processors
    QJsonObject properties;
    properties[QStringLiteral("$app_name")] = QCoreApplication::applicationName();
    properties[QStringLiteral("$app_version")] = QCoreApplication::applicationVersion();
    properties[QStringLiteral("$os")] = osName();
    properties[QStringLiteral("$os_version")] = QSysInfo::productVersion();
    properties[QStringLiteral("$locale")] = QLocale().name();

    if (const QScreen* const screen = QGuiApplication::primaryScreen()) {
        const QSize size = screen->size() * screen->devicePixelRatio();
        properties[QStringLiteral("$screen_width")] = size.width();
        properties[QStringLiteral("$screen_height")] = size.height();
        properties[QStringLiteral("screen_color_depth")] = screen->depth();
    }

    properties[QStringLiteral("processor_count")] = QThread::idealThreadCount();
    properties[QStringLiteral("cpu_architecture")] = QSysInfo::currentCpuArchitecture();
    return properties;
}

QString TitanAnalytics::screenName(const QString& source)
{
    QString name = source.trimmed();
    name = name.mid(name.lastIndexOf(QLatin1Char('/')) + 1);
    if (name.endsWith(QLatin1String(".qml"), Qt::CaseInsensitive)) {
        name.chop(4);
    }
    return name;
}

QString TitanAnalytics::scrub(const QString& text, const QString& userName)
{
    if (text.isEmpty()) {
        return QString();
    }

    // The app's own resources (qrc:/qml/...) name its files, not the user's: set aside while the rest is scrubbed
    static const QRegularExpression resource(QStringLiteral(R"(qrc:/[^\s"'<>|:]*)"));
    // A file path (C:\..., \\server\share\..., file:///..., /home/..., ~/...) up to a closing quote or the line's end
    static const QRegularExpression path(QStringLiteral(
        R"((?<!\w)(?:file:/+|[A-Za-z]:[\\/]|\\\\[^\\/\s"'<>|]+[\\/]|(?<![.:/\\~-])~?/[^\s/"'<>|]+/)(?:[^"<>|\r\n']|'(?![\s.,;:)\]]|$))*)"));
    // An IPv4 address; not a version, as in "Version=4.0.0.0"
    static const QRegularExpression ipv4(
        QStringLiteral(R"((?<![\w.=])(?:(?:25[0-5]|2[0-4]\d|1?\d?\d)\.){3}(?:25[0-5]|2[0-4]\d|1?\d?\d)(?!\w|\.\d))"));
    // Hex digits and colons, replaced if they parse as an IPv6 address
    static const QRegularExpression ipv6(
        QStringLiteral(R"((?<![\w:.])[0-9A-Fa-f]{0,4}(?::[0-9A-Fa-f]{0,4}){2,7}(?:%\w+)?(?![\w:]))"));

    const auto placeholder = [](qsizetype index) { return QStringLiteral("\u0001%1\u0002").arg(index); };

    QString result;
    QStringList resources;
    qsizetype last = 0;
    QRegularExpressionMatchIterator matches = resource.globalMatch(text);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        result += text.mid(last, match.capturedStart() - last);
        result += placeholder(resources.size());
        resources.append(match.captured(0));
        last = match.capturedEnd();
    }
    result += text.mid(last);

    result.replace(path, QStringLiteral("<path>"));
    result.replace(ipv4, QStringLiteral("<ip>"));

    QString scrubbed;
    last = 0;
    matches = ipv6.globalMatch(result);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        const QString found = match.captured(0);
        // Parsed without its zone (%12, %eth0)
        const QHostAddress address(found.section(QLatin1Char('%'), 0, 0));
        scrubbed += result.mid(last, match.capturedStart() - last);
        scrubbed += (address.protocol() == QAbstractSocket::IPv6Protocol) ? QStringLiteral("<ip>") : found;
        last = match.capturedEnd();
    }
    scrubbed += result.mid(last);
    result = scrubbed;

    if (userName.size() >= 3) {
        const QRegularExpression user(QStringLiteral(R"((?<!\w)%1(?!\w))").arg(QRegularExpression::escape(userName)),
                                      QRegularExpression::CaseInsensitiveOption);
        result.replace(user, QStringLiteral("<user>"));
    }

    for (qsizetype i = 0; i < resources.size(); ++i) {
        result.replace(placeholder(i), resources[i]);
    }
    return result;
}

QString TitanAnalytics::sessionId(qint64 msecsSinceEpoch)
{
    std::array<quint32, 4> random{};
    QRandomGenerator::global()->fillRange(random.data(), static_cast<qsizetype>(random.size()));
    QByteArray bytes(reinterpret_cast<const char*>(random.data()), static_cast<qsizetype>(sizeof(random)));
    for (int i = 0; i < 6; ++i) {
        bytes[i] = static_cast<char>((msecsSinceEpoch >> (40 - (8 * i))) & 0xFF);
    }
    bytes[6] = static_cast<char>(0x70 | (bytes[6] & 0x0F));
    bytes[8] = static_cast<char>(0x80 | (bytes[8] & 0x3F));

    const QString hex = QString::fromLatin1(bytes.toHex());
    return QStringLiteral("%1-%2-%3-%4-%5")
        .arg(hex.left(8), hex.mid(8, 4), hex.mid(12, 4), hex.mid(16, 4), hex.mid(20, 12));
}

QJsonObject TitanAnalytics::exceptionProperties(const QString& type, const QString& value)
{
    QJsonObject mechanism;
    mechanism[QStringLiteral("type")] = QStringLiteral("generic");
    mechanism[QStringLiteral("handled")] = true;
    mechanism[QStringLiteral("synthetic")] = false;

    QJsonObject exception;
    exception[QStringLiteral("type")] = type;
    exception[QStringLiteral("value")] = value.left(kMaxErrorLength);
    exception[QStringLiteral("mechanism")] = mechanism;

    QJsonObject properties;
    properties[QStringLiteral("$exception_list")] = QJsonArray{exception};
    return properties;
}

void TitanAnalytics::_captureError(const QString& type, const QString& value)
{
    capture(QStringLiteral("$exception"), exceptionProperties(type, scrub(value, _userName)));
}

void TitanAnalytics::_messageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    if (s_previousHandler) {
        s_previousHandler(type, context, message);
    }

    TitanAnalytics* const analytics = s_errorTarget.load(std::memory_order_acquire);
    if (!analytics) {
        return;
    }

    // The app's errors: a critical message is a coding error, and a QML warning naming a JavaScript error
    // ("qrc:/qml/.../FlyView.qml:12: TypeError: ...") is an exception thrown in QML
    static const QRegularExpression qmlError(QStringLiteral(R"(^\S+?:\d+(?::\d+)?: (\w*Error)\b)"));
    QString errorType;
    QString value = message;
    if (type == QtCriticalMsg) {
        const QLatin1String category(context.category ? context.category : "default");
        errorType = (category == QLatin1String("default")) ? QStringLiteral("Critical") : QString(category);
        if (context.file && (context.line > 0)) {
            value += QStringLiteral(" at %1:%2")
                         .arg(QFileInfo(QString::fromUtf8(context.file)).fileName())
                         .arg(context.line);
        }
    } else if (type == QtWarningMsg) {
        const QRegularExpressionMatch match = qmlError.match(message);
        if (!match.hasMatch()) {
            return;
        }
        errorType = match.captured(1);
    } else {
        return;
    }

    {
        // One logged again and again, by a loop say, is sent the first time
        QMutexLocker locker(&s_errorsMutex);
        const QString key = errorType + QLatin1Char('|') + message;
        if ((s_errorsSent.size() >= kMaxErrors) || s_errorsSent.contains(key)) {
            return;
        }
        s_errorsSent.insert(key);
    }

    // Scrubbed and sent on the app's thread, never inside the logging call
    (void) QMetaObject::invokeMethod(
        analytics, [analytics, errorType, value]() { analytics->_captureError(errorType, value); },
        Qt::QueuedConnection);
}

void TitanAnalytics::_removeMessageHandler()
{
    s_errorTarget.store(nullptr, std::memory_order_release);
    if (!s_handlerInstalled) {
        return;
    }
    s_handlerInstalled = false;

    // Put back what was there, unless a handler was installed after this one
    const QtMessageHandler current = qInstallMessageHandler(s_previousHandler);
    if (current != &TitanAnalytics::_messageHandler) {
        (void) qInstallMessageHandler(current);
    }
}
