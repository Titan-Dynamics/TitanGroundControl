#include "FlightRecord.h"

#include <cmath>
#include <numbers>

#include <QtCore/QJsonArray>

namespace {

// In the air (or under way) while the throttle is over this, or the ground speed over this, as Mission Planner counts
constexpr double kInAirThrottle = 12;
constexpr double kInAirSpeed = 3;

// Slower than this is standing still, as ArduPilot's OSD counts the distance traveled
constexpr double kStandingStillSpeed = 0.178;

// A longer gap in the telemetry is not taken as flown at the speed after it
constexpr double kLongestGapSeconds = 10;

// The cost per km over at least this far
constexpr double kMinDistanceForRate = 100;

// A position this far from the start is a glitch
constexpr double kMaxHomeDistance = 500000;

bool known(double value)
{
    return std::isfinite(value);
}

/// A number rounded, left out if it isn't one
void put(QJsonObject& properties, const QString& name, double value, int digits)
{
    if (!known(value)) {
        return;
    }
    if (digits == 0) {
        properties[name] = static_cast<qint64>(std::llround(value));
    } else {
        const double scale = std::pow(10.0, digits);
        properties[name] = std::round(value * scale) / scale;
    }
}

}  // namespace

FlightRecord::FlightRecord(VehicleKind kind, const FlightSample& first, bool armedBeforeConnect)
    : _kind(kind)
    , _first(first)
    , _armedBeforeConnect(armedBeforeConnect)
    , _startMs(first.timeMs)
    , _lastMs(first.timeMs)
    , _lastSeenMs(first.timeMs)
{
    add(first);
}

void FlightRecord::add(const FlightSample& sample)
{
    const double dt = qMax<qint64>(0, sample.timeMs - _lastMs) / 1000.0;

    if (!sample.linkOk) {
        if (_lastOk) {
            _linkLostCount++;
        }
        _linkLostSeconds += dt;
        _lastOk = false;
        _lastMs = sample.timeMs;
        return;
    }

    const double counted = qMin(dt, kLongestGapSeconds);
    _lastOk = true;
    _lastMs = sample.timeMs;
    _lastSeenMs = sample.timeMs;

    if ((known(sample.throttle) && (sample.throttle > kInAirThrottle)) ||
        (known(sample.groundSpeed) && (sample.groundSpeed > kInAirSpeed))) {
        _timeInAir += counted;
    }
    if (known(sample.groundSpeed) && (sample.groundSpeed >= kStandingStillSpeed)) {
        _distanceTraveled += sample.groundSpeed * counted;
    }

    if (sample.hasPosition && !((sample.lat == 0) && (sample.lon == 0))) {
        if (!_hasOrigin) {
            _hasOrigin = true;
            _originLat = sample.lat;
            _originLon = sample.lon;
        } else {
            const double away = _distance(_originLat, _originLon, sample.lat, sample.lon);
            if (away < kMaxHomeDistance) {
                _maxHomeDistance = qMax(_maxHomeDistance, away);
            }
        }
    }

    if (known(sample.altitude)) {
        _maxAltitude = known(_maxAltitude) ? qMax(_maxAltitude, sample.altitude) : sample.altitude;
        _minAltitude = known(_minAltitude) ? qMin(_minAltitude, sample.altitude) : sample.altitude;
    }
    if (known(sample.groundSpeed)) {
        _maxGroundSpeed = qMax(_maxGroundSpeed, sample.groundSpeed);
    }
    if (known(sample.airSpeed)) {
        _maxAirSpeed = qMax(_maxAirSpeed, sample.airSpeed);
    }
    if (known(sample.climbRate)) {
        _maxClimb = qMax(_maxClimb, sample.climbRate);
        _maxDescent = qMax(_maxDescent, -sample.climbRate);
    }
    if (known(sample.roll) && known(sample.pitch)) {
        _maxTilt = qMax(_maxTilt, qMax(std::abs(sample.roll), std::abs(sample.pitch)));
    }

    if (known(sample.voltage) && (sample.voltage > 0)) {
        if (!known(_startVoltage)) {
            _startVoltage = sample.voltage;
        }
        _endVoltage = sample.voltage;
        _minVoltage = known(_minVoltage) ? qMin(_minVoltage, sample.voltage) : sample.voltage;
    }

    if (known(sample.remaining) && (sample.remaining > 0)) {
        if (!known(_startRemaining)) {
            _startRemaining = sample.remaining;
        }
        _endRemaining = sample.remaining;
    }

    // A new connection reads 0 until the battery's next report
    if (known(sample.usedMah) && (sample.usedMah > 0)) {
        if (!known(_startUsedMah)) {
            _startUsedMah = sample.usedMah;
        }
        _endUsedMah = sample.usedMah;
    }

    if (known(sample.usedWh) && (sample.usedWh > 0)) {
        if (!known(_startUsedWh)) {
            _startUsedWh = sample.usedWh;
        }
        _endUsedWh = sample.usedWh;
    }

    if (known(sample.current) && (sample.current > 0)) {
        _maxCurrent = qMax(_maxCurrent, sample.current);
        if (known(sample.voltage) && (sample.voltage > 0)) {
            _maxPower = qMax(_maxPower, sample.voltage * sample.current);
        }
    }

    if ((sample.cells >= 2) && (sample.minCell > 0)) {
        _cells = sample.cells;
        _minCell = known(_minCell) ? qMin(_minCell, sample.minCell) : sample.minCell;
    }

    if (sample.gpsFix >= 1) {
        _minSatellites = _gpsSeen ? qMin(_minSatellites, sample.satellites) : sample.satellites;
        _worstFix = _gpsSeen ? qMin(_worstFix, sample.gpsFix) : sample.gpsFix;
        _gpsSeen = true;
        if (sample.gpsFix >= 3) {
            _hadFix = true;
            if (known(sample.hdop) && (sample.hdop > 0) && (sample.hdop < 50)) {
                _maxHdop = qMax(_maxHdop, sample.hdop);
            }
        } else if (_hadFix) {
            _fixLost = true;
        }
    }

    if (known(sample.ekf)) {
        _maxEkf = qMax(_maxEkf, sample.ekf);
    }
    if (known(sample.vibration)) {
        _maxVibration = qMax(_maxVibration, sample.vibration);
    }
    if (sample.clipping >= 0) {
        if (_startClipping < 0) {
            _startClipping = sample.clipping;
        }
        _endClipping = sample.clipping;
    }

    if (sample.linkQuality > 0) {
        _minLinkQuality = (_minLinkQuality > 0) ? qMin(_minLinkQuality, sample.linkQuality) : sample.linkQuality;
    }

    if (!sample.mode.isEmpty() && (sample.mode != QLatin1String("Unknown"))) {
        if (!_mode.isEmpty() && (sample.mode != _mode)) {
            _modeChanges++;
        }
        _mode = sample.mode;
        if (!_modes.contains(_mode)) {
            _modes.append(_mode);
        }
    }

    _failsafe |= sample.failsafe;
}

void FlightRecord::addMessage(int severity, const QString& text)
{
    if (severity <= MAV_SEVERITY_ERROR) {
        _errorMessages++;
    }

    const QString found = FlightInfo::alert(text);
    if (!found.isEmpty() && !_alerts.contains(found)) {
        _alerts.append(found);
    }

    _missionComplete |= FlightInfo::isMissionComplete(text);
}

QJsonObject FlightRecord::armedProperties() const
{
    QJsonObject properties;

    if (!_first.mode.isEmpty()) {
        properties[QStringLiteral("flight_mode")] = _first.mode;
    }

    if (known(_first.voltage) && (_first.voltage > 0)) {
        put(properties, QStringLiteral("battery_voltage_v"), _first.voltage, 2);
    }
    if (known(_first.remaining) && (_first.remaining > 0)) {
        put(properties, QStringLiteral("battery_remaining_pct"), _first.remaining, 0);
    }
    if ((_first.cells >= 2) && (_first.minCell > 0)) {
        properties[QStringLiteral("battery_cells")] = _first.cells;
        put(properties, QStringLiteral("battery_min_cell_v"), _first.minCell, 3);
    }

    const QString fix = FlightInfo::gpsFixName(_first.gpsFix);
    if (!fix.isEmpty()) {
        properties[QStringLiteral("gps_fix")] = fix;
    }
    if (_first.gpsFix >= 1) {
        properties[QStringLiteral("gps_satellites")] = _first.satellites;
    }
    if ((_first.gpsFix >= 3) && known(_first.hdop) && (_first.hdop > 0) && (_first.hdop < 50)) {
        put(properties, QStringLiteral("gps_hdop"), _first.hdop, 2);
    }

    put(properties, QStringLiteral("ekf_variance"), _first.ekf, 3);
    put(properties, QStringLiteral("vibration_ms2"), _first.vibration, 1);
    if (_first.linkQuality > 0) {
        properties[QStringLiteral("link_quality_pct")] = _first.linkQuality;
    }

    return properties;
}

QJsonObject FlightRecord::summary(const QString& endReason) const
{
    QJsonObject properties;
    properties[QStringLiteral("end_reason")] = endReason;
    properties[QStringLiteral("armed_before_connect")] = _armedBeforeConnect;

    const bool aircraft = FlightInfo::isAircraft(_kind);

    const double armedSeconds = (_lastSeenMs - _startMs) / 1000.0;
    put(properties, QStringLiteral("armed_time_s"), armedSeconds, 0);
    put(properties, aircraft ? QStringLiteral("time_in_air_s") : QStringLiteral("time_moving_s"), _timeInAir, 0);

    // Each time in its units too ("2 min 20 sec"), to read; the seconds are for sums and averages
    properties[QStringLiteral("armed_time")] = FlightInfo::duration(armedSeconds);
    properties[aircraft ? QStringLiteral("time_in_air") : QStringLiteral("time_moving")] =
        FlightInfo::duration(_timeInAir);
    put(properties, QStringLiteral("distance_m"), _distanceTraveled, 0);
    if (_hasOrigin) {
        put(properties, QStringLiteral("max_distance_from_home_m"), _maxHomeDistance, 0);
    }

    if (_kind == VehicleKind::Sub) {
        if (known(_minAltitude)) {
            put(properties, QStringLiteral("max_depth_m"), qMax(0.0, -_minAltitude), 1);
        }
    } else if (aircraft && known(_maxAltitude)) {
        put(properties, QStringLiteral("max_altitude_m"), _maxAltitude, 1);
    }

    put(properties, QStringLiteral("max_ground_speed_mps"), _maxGroundSpeed, 1);
    if (_timeInAir > 0) {
        put(properties, QStringLiteral("avg_ground_speed_mps"), _distanceTraveled / _timeInAir, 1);
    }
    if (_maxAirSpeed > 0) {
        put(properties, QStringLiteral("max_airspeed_mps"), _maxAirSpeed, 1);
    }
    if (aircraft || (_kind == VehicleKind::Sub)) {
        put(properties, QStringLiteral("max_climb_rate_mps"), _maxClimb, 1);
        put(properties, QStringLiteral("max_descent_rate_mps"), _maxDescent, 1);
    }

    if (aircraft) {
        put(properties, QStringLiteral("max_tilt_deg"), _maxTilt, 0);
    }

    if (known(_startVoltage)) {
        put(properties, QStringLiteral("battery_start_v"), _startVoltage, 2);
        put(properties, QStringLiteral("battery_end_v"), _endVoltage, 2);
        put(properties, QStringLiteral("battery_min_v"), _minVoltage, 2);
    }

    if (known(_startRemaining)) {
        put(properties, QStringLiteral("battery_start_pct"), _startRemaining, 0);
        put(properties, QStringLiteral("battery_end_pct"), _endRemaining, 0);
        put(properties, QStringLiteral("battery_used_pct"), qMax(0.0, _startRemaining - _endRemaining), 0);
    }

    const double usedMah = known(_startUsedMah) ? (_endUsedMah - _startUsedMah) : 0;
    if (usedMah > 0) {
        put(properties, QStringLiteral("battery_used_mah"), usedMah, 0);
    }

    if (_cells >= 2) {
        properties[QStringLiteral("battery_cells")] = _cells;
        put(properties, QStringLiteral("battery_min_cell_v"), _minCell, 3);
    }

    // mAh over the time armed: 1 mAh is 3.6 A s
    if ((usedMah > 0) && (armedSeconds > 0)) {
        put(properties, QStringLiteral("avg_current_a"), usedMah * 3.6 / armedSeconds, 1);
    }
    if (_maxCurrent > 0) {
        put(properties, QStringLiteral("max_current_a"), _maxCurrent, 1);
    }
    if (_maxPower > 0) {
        put(properties, QStringLiteral("max_power_w"), _maxPower, 0);
    }

    const double energyWh = known(_startUsedWh) ? (_endUsedWh - _startUsedWh) : 0;
    if (energyWh > 0) {
        put(properties, QStringLiteral("energy_used_wh"), energyWh, 1);
    }

    if (_distanceTraveled >= kMinDistanceForRate) {
        const double km = _distanceTraveled / 1000;
        if (energyWh > 0) {
            put(properties, QStringLiteral("wh_per_km"), energyWh / km, 1);
        }
        if (usedMah > 0) {
            put(properties, QStringLiteral("mah_per_km"), usedMah / km, 0);
        }
    }

    if (_gpsSeen) {
        properties[QStringLiteral("gps_min_satellites")] = _minSatellites;
        const QString worst = FlightInfo::gpsFixName(_worstFix);
        properties[QStringLiteral("gps_worst_fix")] = worst.isEmpty() ? QString::number(_worstFix) : worst;
        properties[QStringLiteral("gps_fix_lost")] = _fixLost;
        if (_maxHdop > 0) {
            put(properties, QStringLiteral("gps_max_hdop"), _maxHdop, 2);
        }
    }

    put(properties, QStringLiteral("max_ekf_variance"), _maxEkf, 3);
    put(properties, QStringLiteral("max_vibration_ms2"), _maxVibration, 1);
    if (_startClipping >= 0) {
        properties[QStringLiteral("vibration_clipping")] = qMax<qint64>(0, _endClipping - _startClipping);
    }

    if (_minLinkQuality > 0) {
        properties[QStringLiteral("min_link_quality_pct")] = _minLinkQuality;
    }
    properties[QStringLiteral("link_lost_count")] = _linkLostCount;
    put(properties, QStringLiteral("link_lost_s"), _linkLostSeconds, 0);
    properties[QStringLiteral("link_lost_time")] = FlightInfo::duration(_linkLostSeconds);

    properties[QStringLiteral("flight_modes")] = QJsonArray::fromStringList(_modes);
    properties[QStringLiteral("mode_changes")] = _modeChanges;
    if (!_mode.isEmpty()) {
        properties[QStringLiteral("end_mode")] = _mode;
    }

    properties[QStringLiteral("failsafe")] = _failsafe;
    properties[QStringLiteral("alerts")] = QJsonArray::fromStringList(_alerts);
    properties[QStringLiteral("error_messages")] = _errorMessages;
    properties[QStringLiteral("mission_complete")] = _missionComplete;

    return properties;
}

double FlightRecord::_distance(double lat1, double lon1, double lat2, double lon2)
{
    // Meters between two points, the earth taken as flat between them
    constexpr double kMetersPerDegree = 111319.5;
    const double north = (lat2 - lat1) * kMetersPerDegree;
    const double east = (lon2 - lon1) * kMetersPerDegree * std::cos(lat1 * std::numbers::pi / 180);
    return std::sqrt((north * north) + (east * east));
}
