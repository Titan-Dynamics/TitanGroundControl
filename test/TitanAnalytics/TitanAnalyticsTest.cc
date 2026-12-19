#include "TitanAnalyticsTest.h"

#include <algorithm>
#include <cmath>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QLocale>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QTimeZone>

#include "FlightInfo.h"
#include "FlightRecord.h"
#include "FlightSummary.h"
#include "TitanAnalytics.h"

namespace {

// A copter at Apollo XI Field, on the ground with a full 4S battery
FlightSample ground(double seconds)
{
    FlightSample sample;
    sample.timeMs = std::llround(seconds * 1000);
    sample.linkOk = true;
    sample.mode = QStringLiteral("Loiter");
    sample.altitude = 0;
    sample.groundSpeed = 0;
    sample.airSpeed = 0;
    sample.climbRate = 0;
    sample.throttle = 0;
    sample.hasPosition = true;
    sample.lat = 34.2;
    sample.lon = -118.5;
    sample.roll = 0;
    sample.pitch = 0;
    sample.voltage = 16.8;
    sample.current = 1;
    sample.remaining = 100;
    sample.usedMah = 50;
    sample.usedWh = 0.5;
    sample.cells = 4;
    sample.minCell = 4.2;
    sample.gpsFix = 6;
    sample.satellites = 22;
    sample.hdop = 0.6;
    sample.ekf = 0.05;
    sample.vibration = 3;
    sample.clipping = 0;
    sample.linkQuality = 100;
    return sample;
}

// Flying north at 5 m/s, 20 m up, drawing 20 A at 16 V, `seconds` after taking off
FlightSample flying(double seconds)
{
    FlightSample sample = ground(seconds);
    sample.altitude = 20;
    sample.groundSpeed = 5;
    sample.throttle = 50;
    sample.lat = 34.2 + (5 * seconds / 111319.5);
    sample.voltage = 16;
    sample.current = 20;
    sample.remaining = 100 - static_cast<int>(seconds / 6);
    sample.usedMah = 50 + (20000.0 / 3600 * seconds);
    sample.usedWh = 0.5 + (320.0 / 3600 * seconds);
    sample.minCell = 3.9;
    return sample;
}

FlightSample linkLost(double seconds)
{
    FlightSample sample;
    sample.timeMs = std::llround(seconds * 1000);
    sample.linkOk = false;
    return sample;
}

/// Five samples a second for `seconds`
FlightRecord fly(VehicleKind kind, int seconds)
{
    FlightRecord record(kind, ground(0), false);
    for (int i = 1; i <= seconds * 5; ++i) {
        record.add(flying(i * 0.2));
    }
    return record;
}

bool near(const QJsonObject& properties, const char* name, double expected, double tolerance = 0)
{
    const QJsonValue value = properties.value(QLatin1String(name));
    return value.isDouble() && (std::abs(value.toDouble() - expected) <= tolerance);
}

/// The summary's lines as TitanPlanner's text has them, "Distance: 3.77 km"
QStringList summaryText(const FlightRecord& record, VehicleKind kind, const FlightSummary::Units& units)
{
    QStringList text;
    for (const FlightSummary::Line& line :
         FlightSummary::lines(record.summary(QStringLiteral("disarmed")), kind, units)) {
        text.append(line.label + QStringLiteral(": ") + line.value);
    }
    return text;
}

QStringList strings(const QJsonValue& value)
{
    QStringList list;
    for (const QJsonValue& item : value.toArray()) {
        list.append(item.toString());
    }
    return list;
}

}  // namespace

void TitanAnalyticsTest::_aFlightIsCountedAndItsExtremesFound()
{
    const QJsonObject summary = fly(VehicleKind::Copter, 60).summary(QStringLiteral("disarmed"));

    QCOMPARE(summary.value(QStringLiteral("end_reason")).toString(), QStringLiteral("disarmed"));
    QCOMPARE(summary.value(QStringLiteral("armed_before_connect")).toBool(true), false);
    QVERIFY(near(summary, "armed_time_s", 60, 0.5));
    QVERIFY(near(summary, "time_in_air_s", 60, 0.5));
    QCOMPARE(summary.value(QStringLiteral("time_in_air")).toString(), QStringLiteral("1 min"));
    QVERIFY(near(summary, "distance_m", 300, 1));
    QVERIFY(near(summary, "max_distance_from_home_m", 300, 1));
    QVERIFY(near(summary, "max_altitude_m", 20, 0.01));
    QVERIFY(near(summary, "max_ground_speed_mps", 5, 0.01));
    QVERIFY(near(summary, "avg_ground_speed_mps", 5, 0.1));

    QVERIFY(near(summary, "battery_start_v", 16.8, 0.001));
    QVERIFY(near(summary, "battery_end_v", 16, 0.001));
    QVERIFY(near(summary, "battery_min_v", 16, 0.001));
    QVERIFY(near(summary, "battery_start_pct", 100));
    QVERIFY(near(summary, "battery_end_pct", 90));
    QVERIFY(near(summary, "battery_used_pct", 10));
    QVERIFY(near(summary, "battery_used_mah", 333, 1));
    QVERIFY(near(summary, "energy_used_wh", 320.0 * 60 / 3600, 0.05));
    QVERIFY(near(summary, "max_current_a", 20, 0.01));
    QVERIFY(near(summary, "avg_current_a", 20, 0.1));
    QVERIFY(near(summary, "max_power_w", 320, 1));
    QVERIFY(near(summary, "wh_per_km", 5.33 / 0.3, 0.2));
    QVERIFY(near(summary, "mah_per_km", 1111, 2));
    QVERIFY(near(summary, "battery_cells", 4));
    QVERIFY(near(summary, "battery_min_cell_v", 3.9, 0.001));
}

void TitanAnalyticsTest::_nothingSaysWhereTheVehicleIs()
{
    const FlightRecord record = fly(VehicleKind::Copter, 10);
    QJsonObject all = record.summary(QStringLiteral("disarmed"));
    const QJsonObject armed = record.armedProperties();
    for (auto it = armed.constBegin(); it != armed.constEnd(); ++it) {
        all.insert(it.key(), it.value());
    }

    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
        const QString name = it.key().toLower();
        QVERIFY2(!name.contains(QLatin1String("lat")) && !name.contains(QLatin1String("lng")) &&
                     !name.contains(QLatin1String("lon")) && !name.contains(QLatin1String("position")) &&
                     !name.contains(QLatin1String("asl")),
                 qPrintable(it.key()));
        if (it.value().isDouble()) {
            const double number = it.value().toDouble();
            QVERIFY2((std::abs(number - 34.2) >= 0.01) && (std::abs(number + 118.5) >= 0.01), qPrintable(it.key()));
        }
    }
}

void TitanAnalyticsTest::_aLinkLostIsCounted()
{
    FlightRecord record(VehicleKind::Copter, ground(0), false);
    for (int t = 1; t <= 10; ++t) {
        record.add(flying(t));
    }
    for (int t = 11; t <= 30; ++t) {
        record.add(linkLost(t));
    }
    for (int t = 31; t <= 40; ++t) {
        record.add(flying(t));
    }

    const QJsonObject summary = record.summary(QStringLiteral("disarmed"));
    QVERIFY(near(summary, "link_lost_count", 1));
    QVERIFY(near(summary, "link_lost_s", 20, 1));
    QCOMPARE(summary.value(QStringLiteral("link_lost_time")).toString(), QStringLiteral("20 sec"));
    QVERIFY(near(summary, "time_in_air_s", 20, 0.5));
    QVERIFY(near(summary, "distance_m", 100, 0.5));
    QVERIFY(near(summary, "armed_time_s", 40, 0.5));
}

void TitanAnalyticsTest::_aFlightEndsWhereTheVehicleWasLastHeard()
{
    FlightRecord record(VehicleKind::Copter, ground(0), false);
    for (int t = 1; t <= 10; ++t) {
        record.add(flying(t));
    }
    for (int t = 11; t <= 600; ++t) {
        record.add(linkLost(t));
    }

    const QJsonObject summary = record.summary(QStringLiteral("app_closed"));
    QCOMPARE(summary.value(QStringLiteral("end_reason")).toString(), QStringLiteral("app_closed"));
    QVERIFY(near(summary, "armed_time_s", 10, 0.5));
}

void TitanAnalyticsTest::_aGroundVehicleIsUnderWayRatherThanInTheAir()
{
    const QJsonObject summary = fly(VehicleKind::Rover, 30).summary(QStringLiteral("disarmed"));

    QVERIFY(near(summary, "time_moving_s", 30, 0.5));
    QVERIFY(!summary.contains(QStringLiteral("time_in_air_s")));
    QVERIFY(!summary.contains(QStringLiteral("max_altitude_m")));
    QVERIFY(!summary.contains(QStringLiteral("max_climb_rate_mps")));
    QVERIFY(!summary.contains(QStringLiteral("max_tilt_deg")));
}

void TitanAnalyticsTest::_aSubReportsItsDepth()
{
    FlightRecord record(VehicleKind::Sub, ground(0), false);
    for (int t = 1; t <= 20; ++t) {
        FlightSample sample = ground(t);
        sample.altitude = -t * 0.5;
        sample.climbRate = -0.5;
        sample.throttle = 30;
        record.add(sample);
    }

    const QJsonObject summary = record.summary(QStringLiteral("disarmed"));
    QVERIFY(near(summary, "max_depth_m", 10, 0.01));
    QVERIFY(near(summary, "time_moving_s", 20, 0.5));
    QVERIFY(!summary.contains(QStringLiteral("max_altitude_m")));
}

void TitanAnalyticsTest::_modesAreListedInTheOrderFirstFlown()
{
    FlightRecord record(VehicleKind::Copter, ground(0), false);
    const QStringList modes = {QStringLiteral("Loiter"), QStringLiteral("Auto"),    QStringLiteral("Auto"),
                               QStringLiteral("RTL"),    QStringLiteral("Unknown"), QStringLiteral("Loiter"),
                               QStringLiteral("Land")};
    for (int i = 0; i < modes.size(); ++i) {
        FlightSample sample = flying(i + 1);
        sample.mode = modes[i];
        record.add(sample);
    }

    const QJsonObject summary = record.summary(QStringLiteral("disarmed"));
    QCOMPARE(
        strings(summary.value(QStringLiteral("flight_modes"))),
        QStringList({QStringLiteral("Loiter"), QStringLiteral("Auto"), QStringLiteral("RTL"), QStringLiteral("Land")}));
    QVERIFY(near(summary, "mode_changes", 4));
    QCOMPARE(summary.value(QStringLiteral("end_mode")).toString(), QStringLiteral("Land"));
}

void TitanAnalyticsTest::_statusTextsBecomeAlertsWithoutTheirNumbers()
{
    FlightRecord record = fly(VehicleKind::Copter, 5);
    record.addMessage(MAV_SEVERITY_CRITICAL, QStringLiteral("Battery 1 is low 14.10V used 2210 mAh"));
    record.addMessage(MAV_SEVERITY_CRITICAL, QStringLiteral("Battery 1 is critical 13.20V used 2600 mAh"));
    record.addMessage(MAV_SEVERITY_ERROR, QStringLiteral("GPS Glitch or Compass error"));
    record.addMessage(MAV_SEVERITY_INFO, QStringLiteral("Mission complete, changing mode to RTL"));
    record.addMessage(MAV_SEVERITY_INFO, QStringLiteral("EKF3 IMU0 is using GPS"));

    const QJsonObject summary = record.summary(QStringLiteral("disarmed"));
    QCOMPARE(strings(summary.value(QStringLiteral("alerts"))),
             QStringList({QStringLiteral("battery_failsafe"), QStringLiteral("gps_glitch")}));
    QVERIFY(near(summary, "error_messages", 3));
    QCOMPARE(summary.value(QStringLiteral("mission_complete")).toBool(), true);
}

void TitanAnalyticsTest::_theWorstOfGpsEkfVibrationAndLink()
{
    FlightRecord record(VehicleKind::Copter, ground(0), false);
    for (int t = 1; t <= 10; ++t) {
        FlightSample sample = flying(t);
        if (t == 5) {
            sample.gpsFix = 1;
            sample.satellites = 4;
            sample.hdop = 99.99;
            sample.ekf = 0.9;
            sample.vibration = 45;
            sample.linkQuality = 62;
        }
        if (t == 6) {
            sample.hdop = 1.8;
        }
        sample.clipping = (t >= 7) ? 12 : 0;
        record.add(sample);
    }

    const QJsonObject summary = record.summary(QStringLiteral("disarmed"));
    QVERIFY(near(summary, "gps_min_satellites", 4));
    QCOMPARE(summary.value(QStringLiteral("gps_worst_fix")).toString(), QStringLiteral("No Fix"));
    QCOMPARE(summary.value(QStringLiteral("gps_fix_lost")).toBool(), true);
    QVERIFY(near(summary, "gps_max_hdop", 1.8, 0.001));
    QVERIFY(near(summary, "max_ekf_variance", 0.9, 0.001));
    QVERIFY(near(summary, "max_vibration_ms2", 45, 0.01));
    QVERIFY(near(summary, "vibration_clipping", 12));
    QVERIFY(near(summary, "min_link_quality_pct", 62));
}

void TitanAnalyticsTest::_theArmedPropertiesAreTheStateAsItArmed()
{
    const QJsonObject properties = FlightRecord(VehicleKind::Copter, ground(0), false).armedProperties();

    QCOMPARE(properties.value(QStringLiteral("flight_mode")).toString(), QStringLiteral("Loiter"));
    QVERIFY(near(properties, "battery_voltage_v", 16.8, 0.001));
    QVERIFY(near(properties, "battery_remaining_pct", 100));
    QVERIFY(near(properties, "battery_cells", 4));
    QCOMPARE(properties.value(QStringLiteral("gps_fix")).toString(), QStringLiteral("RTK Fixed"));
    QVERIFY(near(properties, "gps_satellites", 22));
    QVERIFY(near(properties, "gps_hdop", 0.6, 0.001));
    QVERIFY(near(properties, "link_quality_pct", 100));
}

void TitanAnalyticsTest::_unknownBatteryReadingsAreLeftOut()
{
    FlightSample first = ground(0);
    first.voltage = qQNaN();
    first.current = qQNaN();
    first.remaining = qQNaN();
    first.usedMah = 0;
    first.usedWh = qQNaN();
    first.cells = 0;
    FlightRecord record(VehicleKind::Copter, first, true);
    FlightSample later = first;
    later.timeMs = 5000;
    record.add(later);

    const QJsonObject summary = record.summary(QStringLiteral("app_closed"));
    QCOMPARE(summary.value(QStringLiteral("armed_before_connect")).toBool(), true);
    for (const QString& name : summary.keys()) {
        QVERIFY2(!name.startsWith(QLatin1String("battery_")) && !name.startsWith(QLatin1String("energy")) &&
                     !name.contains(QLatin1String("current")) && !name.contains(QLatin1String("power")) &&
                     !name.contains(QLatin1String("per_km")),
                 qPrintable(name));
    }
    for (const QString& name : record.armedProperties().keys()) {
        QVERIFY2(!name.startsWith(QLatin1String("battery_")), qPrintable(name));
    }
}

void TitanAnalyticsTest::_vehiclesAreClassifiedByTheirMavType()
{
    QVERIFY(FlightInfo::classify(MAV_TYPE_QUADROTOR) == VehicleKind::Copter);
    QVERIFY(FlightInfo::classify(MAV_TYPE_OCTOROTOR) == VehicleKind::Copter);
    QVERIFY(FlightInfo::classify(MAV_TYPE_HELICOPTER) == VehicleKind::Helicopter);
    QVERIFY(FlightInfo::classify(MAV_TYPE_FIXED_WING) == VehicleKind::Plane);
    QVERIFY(FlightInfo::classify(MAV_TYPE_VTOL_TILTROTOR) == VehicleKind::VTOL);
    QVERIFY(FlightInfo::classify(MAV_TYPE_VTOL_TAILSITTER_QUADROTOR) == VehicleKind::VTOL);
    QVERIFY(FlightInfo::classify(MAV_TYPE_GROUND_ROVER) == VehicleKind::Rover);
    QVERIFY(FlightInfo::classify(MAV_TYPE_SURFACE_BOAT) == VehicleKind::Boat);
    QVERIFY(FlightInfo::classify(MAV_TYPE_SUBMARINE) == VehicleKind::Sub);
    QVERIFY(FlightInfo::classify(MAV_TYPE_AIRSHIP) == VehicleKind::Blimp);

    for (const MAV_TYPE notVehicle : {MAV_TYPE_GCS, MAV_TYPE_GIMBAL, MAV_TYPE_CAMERA, MAV_TYPE_ANTENNA_TRACKER,
                                      MAV_TYPE_ONBOARD_CONTROLLER, MAV_TYPE_ADSB, MAV_TYPE_GENERIC}) {
        QVERIFY(FlightInfo::classify(notVehicle) == VehicleKind::None);
    }

    QVERIFY(FlightInfo::isAircraft(VehicleKind::VTOL));
    QVERIFY(!FlightInfo::isAircraft(VehicleKind::Boat));
}

void TitanAnalyticsTest::_namesReadAsWords()
{
    QCOMPARE(FlightInfo::vehicleTypeName(MAV_TYPE_QUADROTOR), QStringLiteral("Quadrotor"));
    QCOMPARE(FlightInfo::vehicleTypeName(MAV_TYPE_FIXED_WING), QStringLiteral("Fixed Wing"));
    QCOMPARE(FlightInfo::vehicleTypeName(MAV_TYPE_VTOL_TILTROTOR), QStringLiteral("VTOL Tiltrotor"));
    QCOMPARE(FlightInfo::vehicleTypeName(MAV_TYPE_GENERIC_MULTIROTOR), QStringLiteral("Generic Multirotor"));
    QCOMPARE(FlightInfo::autopilotName(MAV_AUTOPILOT_ARDUPILOTMEGA), QStringLiteral("ArduPilot"));
    QCOMPARE(FlightInfo::autopilotName(MAV_AUTOPILOT_PX4), QStringLiteral("PX4"));
    QCOMPARE(FlightInfo::autopilotName(MAV_AUTOPILOT_GENERIC), QStringLiteral("Generic"));

    QCOMPARE(FlightInfo::firmwareName(MAV_AUTOPILOT_ARDUPILOTMEGA, VehicleKind::Helicopter),
             QStringLiteral("ArduCopter"));
    QCOMPARE(FlightInfo::firmwareName(MAV_AUTOPILOT_ARDUPILOTMEGA, VehicleKind::VTOL), QStringLiteral("ArduPlane"));
    QCOMPARE(FlightInfo::firmwareName(MAV_AUTOPILOT_ARDUPILOTMEGA, VehicleKind::Boat), QStringLiteral("ArduRover"));
    QCOMPARE(FlightInfo::firmwareName(MAV_AUTOPILOT_ARDUPILOTMEGA, VehicleKind::Sub), QStringLiteral("ArduSub"));
    QCOMPARE(FlightInfo::firmwareName(MAV_AUTOPILOT_PX4, VehicleKind::Copter), QStringLiteral("PX4"));

    QCOMPARE(FlightInfo::gpsFixName(6), QStringLiteral("RTK Fixed"));
    QCOMPARE(FlightInfo::gpsFixName(3), QStringLiteral("3D"));
    QCOMPARE(FlightInfo::kindName(VehicleKind::Copter), QStringLiteral("Copter"));
}

void TitanAnalyticsTest::_theFirmwareVersionAndRelease()
{
    QCOMPARE(FlightInfo::firmwareVersion(4, 5, 7, QString()), QStringLiteral("4.5.7"));
    QCOMPARE(FlightInfo::firmwareRelease(FIRMWARE_VERSION_TYPE_OFFICIAL), QStringLiteral("official"));
    QCOMPARE(FlightInfo::firmwareRelease(FIRMWARE_VERSION_TYPE_BETA), QStringLiteral("beta"));
    QCOMPARE(FlightInfo::firmwareRelease(FIRMWARE_VERSION_TYPE_DEV), QStringLiteral("dev"));

    // Before AUTOPILOT_VERSION, the banner's
    QCOMPARE(FlightInfo::firmwareVersion(-1, -1, -1, QStringLiteral("ArduCopter V4.5.7 (2a3dc4b7)")),
             QStringLiteral("4.5.7"));
    QVERIFY(FlightInfo::firmwareVersion(-1, -1, -1, QString()).isEmpty());

    QVERIFY(FlightInfo::isBanner(QStringLiteral("ArduCopter V4.5.7 (2a3dc4b7)")));
    QVERIFY(FlightInfo::isBanner(QStringLiteral("ArduPlane V4.6.0-beta3 (b2fe0b54)")));
    QVERIFY(!FlightInfo::isBanner(QStringLiteral("ChibiOS: 6d40c5e1")));
}

void TitanAnalyticsTest::_theBoardIsNamedWithoutItsSerialNumber()
{
    QCOMPARE(FlightInfo::boardName(QStringLiteral("CubeOrange 003F0036 3133510D 36383430")),
             QStringLiteral("CubeOrange"));
    QCOMPARE(FlightInfo::boardName(QStringLiteral("MatekH743 00260035 3330510E 36383534")),
             QStringLiteral("MatekH743"));
    QCOMPARE(FlightInfo::boardName(QStringLiteral("fmuv3 0029002F 3136510F 36363734")), QStringLiteral("fmuv3"));

    // A serial number alone, or one whose first group could be read as a name
    QVERIFY(FlightInfo::boardName(QStringLiteral("003F0036 3133510D 36383430")).isEmpty());
    QVERIFY(FlightInfo::boardName(QStringLiteral("E0360021 3133510D 36383430")).isEmpty());
    QVERIFY(FlightInfo::boardName(QStringLiteral("ChibiOS: 6d40c5e1")).isEmpty());
    QVERIFY(FlightInfo::boardName(QString()).isEmpty());

    QCOMPARE(FlightInfo::frameName(QStringLiteral("Frame: QUAD/X")), QStringLiteral("QUAD/X"));
    QCOMPARE(FlightInfo::frameName(QStringLiteral("Frame: HEXA/PLUS ")), QStringLiteral("HEXA/PLUS"));
    QVERIFY(FlightInfo::frameName(QStringLiteral("ArduCopter V4.5.7")).isEmpty());
}

void TitanAnalyticsTest::_theVehicleIdMatchesTitanPlannersAndHidesTheSerialNumber()
{
    const QString uid2 = QStringLiteral("003f00363133510d363834300000000000");
    const QString id = FlightInfo::vehicleId(0, uid2);

    // TitanPlanner's FlightInfo.VehicleId for the same autopilot, so a vehicle counts as one in both
    QCOMPARE(id, QStringLiteral("836fc78984d71a13"));
    QCOMPARE(FlightInfo::vehicleId(0x1234567890abcdefULL, QString()), QStringLiteral("90896f66476d5ab5"));

    QCOMPARE(FlightInfo::vehicleId(0, uid2.toUpper()), id);
    QVERIFY(FlightInfo::vehicleId(0, QStringLiteral("003f00363133510d363834310000000000")) != id);
    QVERIFY(!uid2.contains(id) && !id.contains(QLatin1String("003f0036")));

    QVERIFY(FlightInfo::vehicleId(0, QStringLiteral("000000000000000000")).isEmpty());
    QVERIFY(FlightInfo::vehicleId(0, QString()).isEmpty());
}

void TitanAnalyticsTest::_alertsFromArduPilotsTexts()
{
    QCOMPARE(FlightInfo::alert(QStringLiteral("Crash: Disarming")), QStringLiteral("crash"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("Radio Failsafe")), QStringLiteral("radio_failsafe"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("Throttle failsafe on")), QStringLiteral("radio_failsafe"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("GCS Failsafe")), QStringLiteral("gcs_failsafe"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("EKF variance")), QStringLiteral("ekf_failsafe"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("Fence Breached")), QStringLiteral("fence_breach"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("Potential Thrust Loss (3)")), QStringLiteral("thrust_loss"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("Vibration compensation ON")), QStringLiteral("vibration_compensation"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("EKF3 lane switch 1")), QStringLiteral("ekf_lane_switch"));
    QCOMPARE(FlightInfo::alert(QStringLiteral("Failsafe. Short event on: type=1/reason=3")),
             QStringLiteral("failsafe"));
    QVERIFY(FlightInfo::alert(QStringLiteral("Arming motors")).isEmpty());
    QVERIFY(FlightInfo::alert(QStringLiteral("Crash dump present")).isEmpty());
    QVERIFY(FlightInfo::alert(QString()).isEmpty());
}

void TitanAnalyticsTest::_timesAreInTheirUnits()
{
    QCOMPARE(FlightInfo::duration(0), QStringLiteral("0 sec"));
    QCOMPARE(FlightInfo::duration(45), QStringLiteral("45 sec"));
    QCOMPARE(FlightInfo::duration(120), QStringLiteral("2 min"));
    QCOMPARE(FlightInfo::duration(140.4), QStringLiteral("2 min 20 sec"));
    QCOMPARE(FlightInfo::duration(3600), QStringLiteral("1 hr"));
    QCOMPARE(FlightInfo::duration(3723), QStringLiteral("1 hr 2 min 3 sec"));
    QCOMPARE(FlightInfo::duration(-5), QStringLiteral("0 sec"));
}

void TitanAnalyticsTest::_theSummaryReadsInTheDisplaysUnits()
{
    const QLocale previous;
    const auto restore = qScopeGuard([previous]() { QLocale::setDefault(previous); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));

    FlightRecord record = fly(VehicleKind::Copter, 754);
    record.addMessage(MAV_SEVERITY_CRITICAL, QStringLiteral("Battery 1 is low 14.10V used 2210 mAh"));
    QStringList lines = summaryText(record, VehicleKind::Copter, FlightSummary::Units());
    const QString all = lines.join(QLatin1Char('|'));

    QVERIFY2(lines.contains(QStringLiteral("Time armed: 12 min 34 sec")), qPrintable(all));
    QVERIFY2(lines.contains(QStringLiteral("Time in the air: 12 min 34 sec")), qPrintable(all));
    QVERIFY2(lines.contains(QStringLiteral("Distance: 3.77 km")), qPrintable(all));
    QVERIFY2(lines.contains(QStringLiteral("Farthest from home: 3.77 km")), qPrintable(all));
    QVERIFY2(lines.contains(QStringLiteral("Highest: 20 m above home")), qPrintable(all));
    QVERIFY2(lines.contains(QStringLiteral("Top speed: 5.0 m/s, average 5.0 m/s")), qPrintable(all));
    QVERIFY2(lines.contains(QStringLiteral("Battery: 16.80 V to 16.00 V, lowest 16.00 V")), qPrintable(all));
    QVERIFY2(lines.contains(QStringLiteral("Modes: Loiter")), qPrintable(all));
    QVERIFY2(lines.contains(QStringLiteral("Alerts: battery failsafe")), qPrintable(all));
    QVERIFY2(
        std::any_of(lines.cbegin(), lines.cend(),
                    [](const QString& line) { return line.startsWith(QStringLiteral("Battery used: 4,189 mAh, ")); }),
        qPrintable(all));

    FlightSummary::Units imperial;
    imperial.distance = 3.28084;
    imperial.altitude = 3.28084;
    imperial.speed = 2.23694;
    imperial.distanceName = QStringLiteral("ft");
    imperial.altitudeName = QStringLiteral("ft");
    imperial.speedName = QStringLiteral("mph");
    lines = summaryText(record, VehicleKind::Copter, imperial);
    QVERIFY(lines.contains(QStringLiteral("Distance: 2.34 mi")));
    QVERIFY(lines.contains(QStringLiteral("Highest: 66 ft above home")));
    QVERIFY(lines.contains(QStringLiteral("Top speed: 11.2 mph, average 11.2 mph")));

    lines = summaryText(fly(VehicleKind::Rover, 90), VehicleKind::Rover, FlightSummary::Units());
    QVERIFY2(lines.contains(QStringLiteral("Time under way: 1 min 30 sec")), qPrintable(lines.join(QLatin1Char('|'))));

    QCOMPARE(FlightSummary::title(VehicleKind::VTOL), QStringLiteral("Flight Summary"));
    QCOMPARE(FlightSummary::title(VehicleKind::Boat), QStringLiteral("Drive Summary"));
    QCOMPARE(FlightSummary::title(VehicleKind::Sub), QStringLiteral("Dive Summary"));

    QCOMPARE(FlightSummary::alertName(QStringLiteral("gps_glitch")), QStringLiteral("GPS glitch"));
    QCOMPARE(FlightSummary::alertName(QStringLiteral("ekf_lane_switch")), QStringLiteral("EKF lane switch"));
    QCOMPARE(FlightSummary::alertName(QStringLiteral("gcs_failsafe")), QStringLiteral("GCS failsafe"));
}

void TitanAnalyticsTest::_aSummaryAfterAMinuteAnd100Meters()
{
    const auto summary = [](double armedSeconds, double meters) {
        return QJsonObject{{QStringLiteral("armed_time_s"), armedSeconds}, {QStringLiteral("distance_m"), meters}};
    };

    QVERIFY(FlightSummary::worthShowing(summary(60, 100)));
    QVERIFY(FlightSummary::worthShowing(summary(754, 3770)));
    QVERIFY(!FlightSummary::worthShowing(summary(59.9, 3770)));
    QVERIFY(!FlightSummary::worthShowing(summary(754, 99)));
    QVERIFY(!FlightSummary::worthShowing(QJsonObject{{QStringLiteral("armed_time_s"), 754}}));
    QVERIFY(FlightSummary::worthShowing(fly(VehicleKind::Copter, 61).summary(QStringLiteral("disarmed"))));
    QVERIFY(!FlightSummary::worthShowing(fly(VehicleKind::Copter, 30).summary(QStringLiteral("disarmed"))));
}

void TitanAnalyticsTest::_screensAreNamedByTheirFile()
{
    QCOMPARE(TitanAnalytics::screenName(QStringLiteral("qrc:/qml/QGroundControl/AnalyzeView/LogDownloadPage.qml")),
             QStringLiteral("LogDownloadPage"));
    QCOMPARE(TitanAnalytics::screenName(QStringLiteral("qrc:/qml/QGroundControl/Controls/AppSettings.qml")),
             QStringLiteral("AppSettings"));
    QCOMPARE(TitanAnalytics::screenName(QStringLiteral("FlyView")), QStringLiteral("FlyView"));
    QVERIFY(TitanAnalytics::screenName(QString()).isEmpty());
}

void TitanAnalyticsTest::_errorsLoseTheirPathsAddressesAndUser()
{
    const QString user = QStringLiteral("jdoe");

    QCOMPARE(TitanAnalytics::scrub(QStringLiteral("Could not open C:\\Users\\jdoe\\Documents\\plan.plan"), user),
             QStringLiteral("Could not open <path>"));
    QCOMPARE(TitanAnalytics::scrub(QStringLiteral("Failed: file:///home/jdoe/x.txt"), user),
             QStringLiteral("Failed: <path>"));
    QCOMPARE(TitanAnalytics::scrub(QStringLiteral("No route to 192.168.1.20 from fe80::1%12"), user),
             QStringLiteral("No route to <ip> from <ip>"));
    QCOMPARE(TitanAnalytics::scrub(QStringLiteral("Version=4.0.0.0 at 12:30:45"), user),
             QStringLiteral("Version=4.0.0.0 at 12:30:45"));
    QCOMPARE(TitanAnalytics::scrub(QStringLiteral("Hello JDoe, bye"), user), QStringLiteral("Hello <user>, bye"));

    // The app's own QML stays, so a QML error says where it happened
    QCOMPARE(
        TitanAnalytics::scrub(
            QStringLiteral("qrc:/qml/QGroundControl/FlyView/FlyViewMap.qml:12: TypeError: Cannot read property"), user),
        QStringLiteral("qrc:/qml/QGroundControl/FlyView/FlyViewMap.qml:12: TypeError: Cannot read property"));

    const QJsonObject exception = TitanAnalytics::exceptionProperties(QStringLiteral("TypeError"), QStringLiteral("x"));
    const QJsonObject first = exception.value(QStringLiteral("$exception_list")).toArray().first().toObject();
    QCOMPARE(first.value(QStringLiteral("type")).toString(), QStringLiteral("TypeError"));
    QCOMPARE(first.value(QStringLiteral("value")).toString(), QStringLiteral("x"));
    QCOMPARE(first.value(QStringLiteral("mechanism")).toObject().value(QStringLiteral("handled")).toBool(), true);
}

void TitanAnalyticsTest::_sessionIdsAreVersion7Uuids()
{
    // 2026-12-19T00:00:00Z
    const qint64 ms = 1797638400000LL;
    const QString id = TitanAnalytics::sessionId(ms);

    static const QRegularExpression uuid(
        QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-7[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$"));
    QVERIFY2(uuid.match(id).hasMatch(), qPrintable(id));

    const QString timeHex = QString(id).remove(QLatin1Char('-')).left(12);
    QCOMPARE(timeHex.toLongLong(nullptr, 16), ms);
    QVERIFY(TitanAnalytics::sessionId(ms) != id);
}

void TitanAnalyticsTest::_batchesArePostHogsFormat()
{
    QJsonObject common;
    common[QStringLiteral("$app_name")] = QStringLiteral("TitanGroundControl");
    common[QStringLiteral("$os")] = QStringLiteral("Windows");

    QJsonObject properties;
    properties[QStringLiteral("$screen_name")] = QStringLiteral("FlyView");
    properties[QStringLiteral("$os")] = QStringLiteral("overridden");

    const QList<TitanAnalytics::Event> batch = {
        {QStringLiteral("$screen"), QStringLiteral("2026-12-19T00:00:00.000Z"), properties}};
    const QByteArray body = TitanAnalytics::batchBody(batch, QStringLiteral("install-id"), common,
                                                      QDateTime::fromMSecsSinceEpoch(1797638400000LL, QTimeZone::UTC));

    const QJsonObject root = QJsonDocument::fromJson(body).object();
    QVERIFY(root.value(QStringLiteral("api_key")).toString().startsWith(QLatin1String("phc_")));
    QCOMPARE(root.value(QStringLiteral("historical_migration")).toBool(true), false);
    QCOMPARE(root.value(QStringLiteral("sent_at")).toString(), QStringLiteral("2026-12-19T00:00:00.000Z"));

    const QJsonArray events = root.value(QStringLiteral("batch")).toArray();
    QCOMPARE(events.size(), 1);
    const QJsonObject event = events.first().toObject();
    QCOMPARE(event.value(QStringLiteral("event")).toString(), QStringLiteral("$screen"));
    QCOMPARE(event.value(QStringLiteral("distinct_id")).toString(), QStringLiteral("install-id"));
    QCOMPARE(event.value(QStringLiteral("timestamp")).toString(), QStringLiteral("2026-12-19T00:00:00.000Z"));

    const QJsonObject sent = event.value(QStringLiteral("properties")).toObject();
    QCOMPARE(sent.value(QStringLiteral("$app_name")).toString(), QStringLiteral("TitanGroundControl"));
    QCOMPARE(sent.value(QStringLiteral("$os")).toString(), QStringLiteral("overridden"));
    QCOMPARE(sent.value(QStringLiteral("$screen_name")).toString(), QStringLiteral("FlyView"));
    QCOMPARE(sent.value(QStringLiteral("$process_person_profile")).toBool(true), false);
}

UT_REGISTER_TEST(TitanAnalyticsTest, TestLabel::Unit)
