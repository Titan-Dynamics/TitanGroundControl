#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QUuid>

#include "FlightInfo.h"

/// A vehicle's state at one moment of a flight, in SI units. The position is only for the distance from where the
/// flight started: FlightRecord keeps it and never reports it. NaN is unknown.
struct FlightSample
{
    qint64 timeMs = 0;    ///< Monotonic
    bool linkOk = false;  ///< Packets are arriving; without them the rest is stale and not read

    QString mode;

    double altitude = qQNaN();  ///< Above home, m (a sub's is below 0)
    double groundSpeed = qQNaN();
    double airSpeed = qQNaN();
    double climbRate = qQNaN();  ///< m/s
    double throttle = qQNaN();   ///< Percent

    bool hasPosition = false;
    double lat = 0;
    double lon = 0;

    double roll = qQNaN();
    double pitch = qQNaN();  ///< Degrees

    double voltage = qQNaN();
    double current = qQNaN();
    double remaining = qQNaN();  ///< Percent
    double usedMah = qQNaN();    ///< The autopilot's count since it started
    double usedWh = qQNaN();

    int cells = 0;  ///< The battery's cells and the lowest one's V, where the battery monitor reports them
    double minCell = 0;

    int gpsFix = -1;
    int satellites = 0;
    double hdop = qQNaN();

    double ekf = 0;         ///< The EKF's largest variance
    double vibration = 0;   ///< The largest vibration, m/s/s
    qint64 clipping = -1;   ///< The accelerometers' clipping count

    int linkQuality = 0;    ///< Percent of packets received, 0 for unknown
    bool failsafe = false;  ///< The vehicle reports itself in a critical state
};

/// One flight (or drive, or dive) from arming to disarming, as TitanPlanner's FlightRecord records it: its properties
/// at arming, and the summary at its end, for the usage statistics. Neither has a location; distances and heights are
/// from home. The time in the air and the distance are counted from the samples as Mission Planner counts them (in the
/// air while the throttle is over 12% or the ground speed over 3 m/s; the ground speed over 0.178 m/s times the time),
/// and the battery used is what the autopilot's counts went up by. The sampling finds the extremes.
class FlightRecord
{
public:
    FlightRecord(VehicleKind kind, const FlightSample& first, bool armedBeforeConnect);

    void add(const FlightSample& sample);
    /// A status text the vehicle sent during the flight
    void addMessage(int severity, const QString& text);

    /// Links the flight's events
    QString id() const { return _id; }

    VehicleKind kind() const { return _kind; }

    /// The vehicle was armed when it was first heard, so its arming wasn't seen
    bool armedBeforeConnect() const { return _armedBeforeConnect; }

    /// The vehicle's state as it armed: its mode, battery, GPS, EKF, vibration and link
    QJsonObject armedProperties() const;

    /// How the flight went, at its end: why it ended (disarmed, disconnected, app_closed), its times, distances,
    /// heights and speeds, the battery's use, GPS, EKF, vibration and link at their worst, the modes flown and the
    /// alerts
    QJsonObject summary(const QString& endReason) const;

private:
    static double _distance(double lat1, double lon1, double lat2, double lon2);

    const QString _id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const VehicleKind _kind;
    const FlightSample _first;
    const bool _armedBeforeConnect;
    const qint64 _startMs;

    qint64 _lastMs = 0;
    bool _lastOk = false;
    qint64 _lastSeenMs = 0;

    double _timeInAir = 0;
    double _distanceTraveled = 0;

    bool _hasOrigin = false;
    double _originLat = 0;
    double _originLon = 0;
    double _maxHomeDistance = 0;

    double _maxAltitude = qQNaN();
    double _minAltitude = qQNaN();
    double _maxGroundSpeed = 0;
    double _maxAirSpeed = 0;
    double _maxClimb = 0;
    double _maxDescent = 0;
    double _maxTilt = 0;

    double _startVoltage = qQNaN();
    double _endVoltage = qQNaN();
    double _minVoltage = qQNaN();
    double _startRemaining = qQNaN();
    double _endRemaining = qQNaN();
    double _startUsedMah = qQNaN();
    double _endUsedMah = qQNaN();
    double _startUsedWh = qQNaN();
    double _endUsedWh = qQNaN();
    double _maxCurrent = 0;
    double _maxPower = 0;
    int _cells = 0;
    double _minCell = qQNaN();

    bool _gpsSeen = false;
    bool _hadFix = false;
    bool _fixLost = false;
    int _minSatellites = 0;
    int _worstFix = 0;
    double _maxHdop = 0;

    double _maxEkf = 0;
    double _maxVibration = 0;
    qint64 _startClipping = -1;
    qint64 _endClipping = -1;

    int _minLinkQuality = 0;
    int _linkLostCount = 0;
    double _linkLostSeconds = 0;

    QStringList _modes;
    QString _mode;
    int _modeChanges = 0;

    bool _failsafe = false;
    bool _missionComplete = false;
    QStringList _alerts;
    int _errorMessages = 0;
};
