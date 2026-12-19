#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtQmlIntegration/QtQmlIntegration>

class Fact;
class FlightTracker;
class QJSEngine;
class QNetworkAccessManager;
class QNetworkReply;
class QQmlEngine;

/// Anonymous usage statistics, sent to Titan Dynamics' PostHog project (US cloud) as TitanPlanner sends them: the
/// screens opened, firmware uploads, timings, errors and each vehicle's flights (FlightTracker), under the install's
/// random id and without a person profile. Events wait in a queue and go in batches; a failed batch is dropped.
/// Nothing is sent while App Settings' sendUsageStatistics is off, and nothing is ever sent from the unit tests or the
/// simple boot test, which never call start().
class TitanAnalytics : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    /// An event waiting to go
    struct Event
    {
        QString name;
        QString timestamp;  ///< ISO 8601, UTC
        QJsonObject properties;
    };

    ~TitanAnalytics() override;

    static TitanAnalytics* instance();
    static TitanAnalytics* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);

    /// Starts the statistics on a normal boot: the setting, the install's id, the error hook and the flight tracker
    void start();
    /// At exit: the batch on its way and the events still queued get up to msecs to go, and are left there
    void flush(int msecs);

    /// The screen shown: a QML page's source, whose file name names the screen, and the view it is in. A screen is
    /// reported once it has been shown for half a second, so the steps of opening a drawer count as one.
    Q_INVOKABLE void screen(const QString& page, const QString& view);
    /// The app is closing: the flights going on end as app_closed
    Q_INVOKABLE void appClosing();

    /// An event by its name with its properties: numbers, text, yes or no, and lists of them. Nothing in them may say
    /// who or where the user is.
    void capture(const QString& name, const QJsonObject& properties = QJsonObject());
    void timing(const QString& category, const QString& variable, qint64 msecs, const QString& label = QString());
    void firmwareUpload(const QString& firmware, const QString& board);

    /// "LogDownloadPage" from "qrc:/qml/QGroundControl/AnalyzeView/LogDownloadPage.qml"
    static QString screenName(const QString& source);
    /// A message without the file paths, IP addresses and user name it may hold; the app's own resource URLs stay
    static QString scrub(const QString& text, const QString& userName);
    /// A random UUID version 7 (its first 48 bits the time in milliseconds), the form PostHog's sessions take
    static QString sessionId(qint64 msecsSinceEpoch);
    /// PostHog's $exception properties: the error's type, and as its value the message
    static QJsonObject exceptionProperties(const QString& type, const QString& value);
    /// PostHog's batch request: each event with the install's id, its time, and person-less properties
    static QByteArray batchBody(const QList<Event>& batch, const QString& distinctId, const QJsonObject& common,
                                const QDateTime& sentAt);

signals:
    /// A flight's summary to show the user as it disarms (FlightTracker::summaryReady), whether or not the statistics
    /// are sent: its title and lines, each a map of its label and value
    void flightSummary(const QString& title, const QVariantList& lines);

private:
    /// Private, so that QML takes the app's instance from create() rather than constructing one of its own
    explicit TitanAnalytics(QObject* parent);

    bool _enabled() const;
    void _settingChanged();
    void _reportScreen();
    void _sendNext();
    QNetworkReply* _post(const QList<Event>& batch);
    void _captureError(const QString& type, const QString& value);
    static QJsonObject _commonProperties();
    static void _messageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message);
    static void _removeMessageHandler();

    bool _started = false;
    Fact* _setting = nullptr;
    FlightTracker* _flights = nullptr;
    QNetworkAccessManager* _network = nullptr;
    QPointer<QNetworkReply> _reply;
    QTimer _batchTimer;
    QTimer _screenTimer;
    QList<Event> _queue;
    QJsonObject _common;
    QString _installId;
    QString _userName;
    QString _sessionId;
    qint64 _sessionStartMs = 0;
    qint64 _lastEventMs = 0;
    QString _screen;
    QString _pendingScreen;
    QString _pendingView;
};
