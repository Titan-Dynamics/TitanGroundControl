#include "FlightInfo.h"

#include <array>
#include <cmath>

#include <QtCore/QCryptographicHash>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>

namespace {

// The enums' names without their prefix, as TitanPlanner's MAVLink library names them
constexpr std::array<const char*, 50> kMavTypeNames = {
    "GENERIC",
    "FIXED_WING",
    "QUADROTOR",
    "COAXIAL",
    "HELICOPTER",
    "ANTENNA_TRACKER",
    "GCS",
    "AIRSHIP",
    "FREE_BALLOON",
    "ROCKET",
    "GROUND_ROVER",
    "SURFACE_BOAT",
    "SUBMARINE",
    "HEXAROTOR",
    "OCTOROTOR",
    "TRICOPTER",
    "FLAPPING_WING",
    "KITE",
    "ONBOARD_CONTROLLER",
    "VTOL_TAILSITTER_DUOROTOR",
    "VTOL_TAILSITTER_QUADROTOR",
    "VTOL_TILTROTOR",
    "VTOL_FIXEDROTOR",
    "VTOL_TAILSITTER",
    "VTOL_TILTWING",
    "VTOL_RESERVED5",
    "GIMBAL",
    "ADSB",
    "PARAFOIL",
    "DODECAROTOR",
    "CAMERA",
    "CHARGING_STATION",
    "FLARM",
    "SERVO",
    "ODID",
    "DECAROTOR",
    "BATTERY",
    "PARACHUTE",
    "LOG",
    "OSD",
    "IMU",
    "GPS",
    "WINCH",
    "GENERIC_MULTIROTOR",
    "ILLUMINATOR",
    "SPACECRAFT_ORBITER",
    "GROUND_QUADRUPED",
    "VTOL_GYRODYNE",
    "GRIPPER",
    "RADIO",
};

constexpr std::array<const char*, 22> kAutopilotNames = {
    "GENERIC",
    "RESERVED",
    "SLUGS",
    "ARDUPILOTMEGA",
    "OPENPILOT",
    "GENERIC_WAYPOINTS_ONLY",
    "GENERIC_WAYPOINTS_AND_SIMPLE_NAVIGATION_ONLY",
    "GENERIC_MISSION_FULL",
    "INVALID",
    "PPZ",
    "UDB",
    "FP",
    "PX4",
    "SMACCMPILOT",
    "AUTOQUAD",
    "ARMAZILA",
    "AEROB",
    "ASLUAV",
    "SMARTAP",
    "AIRRAILS",
    "REFLEX",
    "FLIX",
};

/// An enum's name as words: "FIXED_WING" is "Fixed Wing", "VTOL_TILTROTOR" "VTOL Tiltrotor"
QString words(const char* name)
{
    static const QStringList acronyms = {QStringLiteral("VTOL"), QStringLiteral("GCS"), QStringLiteral("ADSB"),
                                         QStringLiteral("OSD"),  QStringLiteral("IMU"), QStringLiteral("GPS"),
                                         QStringLiteral("PX4")};

    QStringList parts = QString::fromLatin1(name).split(QLatin1Char('_'), Qt::SkipEmptyParts);
    for (QString& part : parts) {
        if (!acronyms.contains(part)) {
            part = part.left(1).toUpper() + part.mid(1).toLower();
        }
    }
    return parts.join(QLatin1Char(' '));
}

}  // namespace

namespace FlightInfo {

VehicleKind classify(MAV_TYPE type)
{
    switch (type) {
        case MAV_TYPE_QUADROTOR:
        case MAV_TYPE_HEXAROTOR:
        case MAV_TYPE_OCTOROTOR:
        case MAV_TYPE_TRICOPTER:
        case MAV_TYPE_COAXIAL:
        case MAV_TYPE_DECAROTOR:
        case MAV_TYPE_DODECAROTOR:
        case MAV_TYPE_GENERIC_MULTIROTOR:
            return VehicleKind::Copter;
        case MAV_TYPE_HELICOPTER:
            return VehicleKind::Helicopter;
        case MAV_TYPE_FIXED_WING:
            return VehicleKind::Plane;
        case MAV_TYPE_VTOL_TAILSITTER_DUOROTOR:
        case MAV_TYPE_VTOL_TAILSITTER_QUADROTOR:
        case MAV_TYPE_VTOL_TILTROTOR:
        case MAV_TYPE_VTOL_FIXEDROTOR:
        case MAV_TYPE_VTOL_TAILSITTER:
        case MAV_TYPE_VTOL_TILTWING:
        case MAV_TYPE_VTOL_RESERVED5:
        case MAV_TYPE_VTOL_GYRODYNE:
            return VehicleKind::VTOL;
        case MAV_TYPE_AIRSHIP:
        case MAV_TYPE_FREE_BALLOON:
            return VehicleKind::Blimp;
        case MAV_TYPE_GROUND_ROVER:
        case MAV_TYPE_GROUND_QUADRUPED:
            return VehicleKind::Rover;
        case MAV_TYPE_SURFACE_BOAT:
            return VehicleKind::Boat;
        case MAV_TYPE_SUBMARINE:
            return VehicleKind::Sub;
        default:
            return VehicleKind::None;
    }
}

bool isAircraft(VehicleKind kind)
{
    return (kind == VehicleKind::Copter) || (kind == VehicleKind::Helicopter) || (kind == VehicleKind::Plane) ||
           (kind == VehicleKind::VTOL) || (kind == VehicleKind::Blimp);
}

QString kindName(VehicleKind kind)
{
    switch (kind) {
        case VehicleKind::Copter:
            return QStringLiteral("Copter");
        case VehicleKind::Helicopter:
            return QStringLiteral("Helicopter");
        case VehicleKind::Plane:
            return QStringLiteral("Plane");
        case VehicleKind::VTOL:
            return QStringLiteral("VTOL");
        case VehicleKind::Blimp:
            return QStringLiteral("Blimp");
        case VehicleKind::Rover:
            return QStringLiteral("Rover");
        case VehicleKind::Boat:
            return QStringLiteral("Boat");
        case VehicleKind::Sub:
            return QStringLiteral("Sub");
        case VehicleKind::None:
            break;
    }
    return QStringLiteral("None");
}

QString vehicleTypeName(MAV_TYPE type)
{
    const auto index = static_cast<size_t>(type);
    return (index < kMavTypeNames.size()) ? words(kMavTypeNames[index])
                                          : QStringLiteral("Type %1").arg(static_cast<int>(type));
}

QString autopilotName(MAV_AUTOPILOT autopilot)
{
    switch (autopilot) {
        case MAV_AUTOPILOT_ARDUPILOTMEGA:
            return QStringLiteral("ArduPilot");
        case MAV_AUTOPILOT_PX4:
            return QStringLiteral("PX4");
        default:
            break;
    }
    const auto index = static_cast<size_t>(autopilot);
    return (index < kAutopilotNames.size()) ? words(kAutopilotNames[index])
                                            : QStringLiteral("Autopilot %1").arg(static_cast<int>(autopilot));
}

QString firmwareName(MAV_AUTOPILOT autopilot, VehicleKind kind)
{
    if (autopilot != MAV_AUTOPILOT_ARDUPILOTMEGA) {
        return autopilotName(autopilot);
    }

    switch (kind) {
        case VehicleKind::Copter:
        case VehicleKind::Helicopter:
            return QStringLiteral("ArduCopter");
        case VehicleKind::Plane:
        case VehicleKind::VTOL:
            return QStringLiteral("ArduPlane");
        case VehicleKind::Rover:
        case VehicleKind::Boat:
            return QStringLiteral("ArduRover");
        case VehicleKind::Sub:
            return QStringLiteral("ArduSub");
        case VehicleKind::Blimp:
            return QStringLiteral("Blimp");
        case VehicleKind::None:
            break;
    }
    return QStringLiteral("ArduPilot");
}

QString firmwareVersion(int majorVersion, int minorVersion, int patchVersion, const QString& banner)
{
    if ((majorVersion >= 0) && ((majorVersion > 0) || (minorVersion > 0))) {
        return QStringLiteral("%1.%2.%3").arg(majorVersion).arg(qMax(0, minorVersion)).arg(qMax(0, patchVersion));
    }

    static const QRegularExpression version(QStringLiteral("\\bV(\\d+\\.\\d+(?:\\.\\d+)?)"));
    const QRegularExpressionMatch match = version.match(banner);
    return match.hasMatch() ? match.captured(1) : QString();
}

QString firmwareRelease(FIRMWARE_VERSION_TYPE type)
{
    switch (type) {
        case FIRMWARE_VERSION_TYPE_OFFICIAL:
            return QStringLiteral("official");
        case FIRMWARE_VERSION_TYPE_RC:
            return QStringLiteral("rc");
        case FIRMWARE_VERSION_TYPE_BETA:
            return QStringLiteral("beta");
        case FIRMWARE_VERSION_TYPE_ALPHA:
            return QStringLiteral("alpha");
        case FIRMWARE_VERSION_TYPE_DEV:
            return QStringLiteral("dev");
        default:
            return QString();
    }
}

QString boardName(const QString& serialLine)
{
    static const QRegularExpression serial(
        QStringLiteral("^\\s*([A-Za-z][\\w\\-\\.]{0,39})\\s+[0-9A-Fa-f]{4,}(?:\\s+[0-9A-Fa-f]{4,})*\\s*$"));
    static const QRegularExpression hex(QStringLiteral("^[0-9A-Fa-f]+$"));

    const QRegularExpressionMatch match = serial.match(serialLine);
    if (!match.hasMatch()) {
        return QString();
    }
    const QString name = match.captured(1);
    return hex.match(name).hasMatch() ? QString() : name;
}

QString frameName(const QString& frameLine)
{
    static const QRegularExpression frame(QStringLiteral("^\\s*Frame:\\s*(\\S.*?)\\s*$"),
                                          QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = frame.match(frameLine);
    return match.hasMatch() ? match.captured(1).left(40) : QString();
}

bool isBanner(const QString& text)
{
    static const QRegularExpression banner(QStringLiteral("^\\s*(?:Ardu\\w+|Blimp|AntennaTracker)\\s+V\\d+\\.\\d+"));
    return banner.match(text).hasMatch();
}

QString vehicleId(quint64 uid, const QString& uid2Hex)
{
    QString source;
    static const QRegularExpression zeros(QStringLiteral("^0*$"));
    if (!uid2Hex.isEmpty() && !zeros.match(uid2Hex).hasMatch()) {
        source = uid2Hex.toLower();
    } else if (uid != 0) {
        source = QStringLiteral("%1").arg(uid, 16, 16, QLatin1Char('0'));
    }

    if (source.isEmpty()) {
        return QString();
    }

    const QByteArray hash = QCryptographicHash::hash(QStringLiteral("TitanPlanner vehicle %1").arg(source).toUtf8(),
                                                     QCryptographicHash::Sha256);
    return QString::fromLatin1(hash.left(8).toHex());
}

QString gpsFixName(int fix)
{
    switch (fix) {
        case 0:
            return QStringLiteral("No GPS");
        case 1:
            return QStringLiteral("No Fix");
        case 2:
            return QStringLiteral("2D");
        case 3:
            return QStringLiteral("3D");
        case 4:
            return QStringLiteral("DGPS");
        case 5:
            return QStringLiteral("RTK Float");
        case 6:
            return QStringLiteral("RTK Fixed");
        case 7:
            return QStringLiteral("Static");
        case 8:
            return QStringLiteral("PPP");
        default:
            return QString();
    }
}

QString alert(const QString& text)
{
    if (text.isEmpty()) {
        return QString();
    }

    const QString t = text.toLower();
    const auto has = [&t](const char* needle) { return t.contains(QLatin1String(needle)); };

    if (has("crash") && !has("crash dump")) {
        return QStringLiteral("crash");
    }
    if (has("thrust loss")) {
        return QStringLiteral("thrust_loss");
    }
    if (has("yaw imbalance")) {
        return QStringLiteral("yaw_imbalance");
    }
    if (has("parachute") && has("release")) {
        return QStringLiteral("parachute");
    }
    if (has("radio failsafe") || has("rc failsafe") || (has("failsafe") && (has("radio") || has("throttle")))) {
        return QStringLiteral("radio_failsafe");
    }
    if (has("gcs failsafe") || (has("failsafe") && has("gcs"))) {
        return QStringLiteral("gcs_failsafe");
    }
    if (has("ekf failsafe") || has("ekf variance")) {
        return QStringLiteral("ekf_failsafe");
    }
    if (has("battery failsafe") || (t.startsWith(QLatin1String("battery")) && (has(" low") || has("critical")))) {
        return QStringLiteral("battery_failsafe");
    }
    if (has("fence") && has("breach")) {
        return QStringLiteral("fence_breach");
    }
    if (has("terrain") && has("failsafe")) {
        return QStringLiteral("terrain_failsafe");
    }
    if (has("gps glitch")) {
        return QStringLiteral("gps_glitch");
    }
    if (has("vibration compensation")) {
        return QStringLiteral("vibration_compensation");
    }
    if (has("lane switch")) {
        return QStringLiteral("ekf_lane_switch");
    }
    if (has("internal error")) {
        return QStringLiteral("internal_error");
    }
    if (has("failsafe")) {
        return QStringLiteral("failsafe");
    }
    return QString();
}

bool isMissionComplete(const QString& text)
{
    return text.contains(QLatin1String("mission complete"), Qt::CaseInsensitive);
}

QString duration(double seconds)
{
    const qint64 total = std::llround(qMax(0.0, std::isfinite(seconds) ? seconds : 0.0));
    QStringList parts;
    if (total >= 3600) {
        parts.append(QStringLiteral("%1 hr").arg(total / 3600));
    }
    if (total % 3600 >= 60) {
        parts.append(QStringLiteral("%1 min").arg(total % 3600 / 60));
    }
    if ((total % 60 > 0) || parts.isEmpty()) {
        parts.append(QStringLiteral("%1 sec").arg(total % 60));
    }
    return parts.join(QLatin1Char(' '));
}

}  // namespace FlightInfo
