#include "FlightSummary.h"

#include <cmath>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonValue>
#include <QtCore/QLocale>
#include <QtCore/QStringList>

namespace {

// The summary shows after a flight at least this long (armed) and this far
constexpr double kMinArmedSeconds = 60;
constexpr double kMinDistanceMeters = 100;

/// A number of the summary's; text, yes or no, and what wasn't measured are not
bool get(const QJsonObject& summary, const char* name, double& value)
{
    const QJsonValue found = summary.value(QLatin1String(name));
    if (!found.isDouble() || !std::isfinite(found.toDouble())) {
        return false;
    }
    value = found.toDouble();
    return true;
}

QStringList strings(const QJsonValue& value)
{
    QStringList list;
    for (const QJsonValue& item : value.toArray()) {
        list.append(item.toString());
    }
    return list;
}

QString number(double value, int digits)
{
    return QLocale().toString(value, 'f', digits);
}

QString unit(double value, int digits, const QString& name)
{
    return (number(value, digits) + QLatin1Char(' ') + name).trimmed();
}

/// A distance in the display's unit, as km or miles from one of them
QString length(double meters, const FlightSummary::Units& units)
{
    const double value = meters * units.distance;
    if ((units.distanceName == QLatin1String("m")) && (value >= 1000)) {
        return number(value / 1000, 2) + QStringLiteral(" km");
    }
    if ((units.distanceName == QLatin1String("ft")) && (value >= 5280)) {
        return number(value / 5280, 2) + QStringLiteral(" mi");
    }
    return unit(value, 0, units.distanceName);
}

}  // namespace

QString FlightSummary::title(VehicleKind kind)
{
    if (FlightInfo::isAircraft(kind)) {
        return tr("Flight Summary");
    }
    return (kind == VehicleKind::Sub) ? tr("Dive Summary") : tr("Drive Summary");
}

bool FlightSummary::worthShowing(const QJsonObject& summary)
{
    double armed = 0;
    double distance = 0;
    return get(summary, "armed_time_s", armed) && (armed >= kMinArmedSeconds) && get(summary, "distance_m", distance) &&
           (distance >= kMinDistanceMeters);
}

QList<FlightSummary::Line> FlightSummary::lines(const QJsonObject& summary, VehicleKind kind, const Units& units)
{
    QList<Line> lines;
    const bool aircraft = FlightInfo::isAircraft(kind);
    double value = 0;
    double other = 0;

    if (get(summary, "armed_time_s", value)) {
        lines.append({tr("Time armed"), FlightInfo::duration(value)});
    }
    if (get(summary, aircraft ? "time_in_air_s" : "time_moving_s", value)) {
        lines.append({aircraft ? tr("Time in the air") : tr("Time under way"), FlightInfo::duration(value)});
    }
    if (get(summary, "distance_m", value)) {
        lines.append({tr("Distance"), length(value, units)});
    }
    if (get(summary, "max_distance_from_home_m", value)) {
        lines.append({tr("Farthest from home"), length(value, units)});
    }
    if (get(summary, "max_altitude_m", value)) {
        lines.append({tr("Highest"), tr("%1 above home").arg(unit(value * units.altitude, 0, units.altitudeName))});
    }
    if (get(summary, "max_depth_m", value)) {
        lines.append({tr("Deepest"), unit(value * units.altitude, 1, units.altitudeName)});
    }

    if (get(summary, "max_ground_speed_mps", value)) {
        QString speed = unit(value * units.speed, 1, units.speedName);
        if (get(summary, "avg_ground_speed_mps", other)) {
            speed = tr("%1, average %2").arg(speed, unit(other * units.speed, 1, units.speedName));
        }
        lines.append({tr("Top speed"), speed});
    }

    QStringList used;
    if (get(summary, "battery_used_mah", value)) {
        used.append(number(value, 0) + QStringLiteral(" mAh"));
    }
    if (get(summary, "battery_used_pct", value)) {
        used.append(number(value, 0) + QLatin1Char('%'));
    }
    if (get(summary, "energy_used_wh", value)) {
        used.append(number(value, 1) + QStringLiteral(" Wh"));
    }
    if (!used.isEmpty()) {
        lines.append({tr("Battery used"), used.join(QStringLiteral(", "))});
    }

    if (get(summary, "battery_start_v", value) && get(summary, "battery_end_v", other)) {
        QString battery = tr("%1 V to %2 V").arg(number(value, 2), number(other, 2));
        if (get(summary, "battery_min_v", value)) {
            battery = tr("%1, lowest %2 V").arg(battery, number(value, 2));
        }
        lines.append({tr("Battery"), battery});
    }

    if (get(summary, "mah_per_km", value)) {
        lines.append({tr("Efficiency"), number(value, 0) + QStringLiteral(" mAh/km")});
    } else if (get(summary, "wh_per_km", value)) {
        lines.append({tr("Efficiency"), number(value, 1) + QStringLiteral(" Wh/km")});
    }

    const QStringList modes = strings(summary.value(QStringLiteral("flight_modes")));
    if (!modes.isEmpty()) {
        lines.append({tr("Modes"), modes.join(QStringLiteral(", "))});
    }

    QStringList alerts;
    for (const QString& alert : strings(summary.value(QStringLiteral("alerts")))) {
        alerts.append(alertName(alert));
    }
    if (alerts.isEmpty() && summary.value(QStringLiteral("failsafe")).toBool()) {
        alerts.append(alertName(QStringLiteral("failsafe")));
    }
    if (!alerts.isEmpty()) {
        lines.append({tr("Alerts"), alerts.join(QStringLiteral(", "))});
    }

    if (summary.value(QStringLiteral("mission_complete")).toBool()) {
        lines.append({tr("Mission"), tr("Completed")});
    }

    return lines;
}

QString FlightSummary::alertName(const QString& alert)
{
    QStringList words = alert.split(QLatin1Char('_'));
    for (QString& word : words) {
        if ((word == QLatin1String("gps")) || (word == QLatin1String("ekf")) || (word == QLatin1String("gcs"))) {
            word = word.toUpper();
        }
    }
    return words.join(QLatin1Char(' '));
}
