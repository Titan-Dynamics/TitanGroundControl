#include "FlightTracker.h"

#include <algorithm>
#include <cmath>

#include <QtPositioning/QGeoCoordinate>

#include "BatteryFactGroupListModel.h"
#include "FactMetaData.h"
#include "FirmwarePlugin.h"
#include "FlightSummary.h"
#include "FlyViewSettings.h"
#include "JoystickManager.h"
#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "MissionManager.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "RallyPointManager.h"
#include "SettingsManager.h"
#include "TitanAnalytics.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"
#include "VehicleLinkManager.h"
#include "VehicleVibrationFactGroup.h"

QGC_LOGGING_CATEGORY(FlightTrackerLog, "TitanAnalytics.FlightTracker")

namespace {

// The flights are sampled this often for their extremes
constexpr int kSampleIntervalMs = 200;

// Mission Planner's link quality: both counts are cut by a fifth this often
constexpr qint64 kLinkQualityDecayMs = 5000;
constexpr double kLinkQualityDecay = 0.8;

double factValue(Fact* fact)
{
    return fact ? fact->rawValue().toDouble() : qQNaN();
}

}  // namespace

FlightTracker::FlightTracker(QObject* parent)
    : QObject(parent)
{
    _clock.start();

    _sampleTimer.setInterval(kSampleIntervalMs);
    (void) connect(&_sampleTimer, &QTimer::timeout, this, &FlightTracker::_sampleAll);

    MultiVehicleManager* const manager = MultiVehicleManager::instance();
    (void) connect(manager, &MultiVehicleManager::vehicleAdded, this, &FlightTracker::_vehicleAdded);
    (void) connect(manager, &MultiVehicleManager::vehicleRemoved, this, &FlightTracker::_vehicleRemoved);

    const QmlObjectListModel* const vehicles = manager->vehicles();
    for (int i = 0; i < vehicles->count(); ++i) {
        _vehicleAdded(vehicles->value<Vehicle*>(i));
    }
}

FlightTracker::~FlightTracker() = default;

void FlightTracker::endAll(const QString& reason)
{
    for (auto& [vehicle, tracked] : _tracked) {
        Q_UNUSED(vehicle)
        _end(tracked, reason);
    }
}

void FlightTracker::_vehicleAdded(Vehicle* vehicle)
{
    if (!vehicle || _tracked.contains(vehicle)) {
        return;
    }

    Tracked& tracked = _tracked[vehicle];
    tracked.vehicle = vehicle;
    tracked.lastReceived = vehicle->messagesReceived();
    tracked.lastLost = vehicle->messagesLost();
    tracked.lastDecayMs = _clock.elapsed();

    (void) connect(vehicle, &Vehicle::armedChanged, this,
                   [this, vehicle](bool armed) { _armedChanged(vehicle, armed); });
    (void) connect(vehicle, &Vehicle::mavlinkMessageReceived, this,
                   [this, vehicle](const mavlink_message_t& message) { _messageReceived(vehicle, message); });
    (void) connect(
        vehicle, &Vehicle::textMessageReceived, this,
        [this, vehicle](int sysid, int componentId, int severity, const QString& text, const QString& description) {
            Q_UNUSED(sysid)
            Q_UNUSED(description)
            _textReceived(vehicle, componentId, severity, text);
        });
    // A vehicle gone without vehicleRemoved can't be read any more: its flight is dropped
    (void) connect(vehicle, &QObject::destroyed, this, [this, vehicle]() { (void) _tracked.erase(vehicle); });

    if (!_sampleTimer.isActive()) {
        _sampleTimer.start();
    }

    // Armed before it was heard: its arming wasn't seen
    if (vehicle->armed()) {
        _start(tracked, true);
    }
}

void FlightTracker::_vehicleRemoved(Vehicle* vehicle)
{
    const auto it = _tracked.find(vehicle);
    if (it == _tracked.end()) {
        return;
    }

    _end(it->second, QStringLiteral("disconnected"));
    (void) disconnect(vehicle, nullptr, this, nullptr);
    (void) _tracked.erase(it);

    if (_tracked.empty()) {
        _sampleTimer.stop();
    }
}

void FlightTracker::_armedChanged(Vehicle* vehicle, bool armed)
{
    const auto it = _tracked.find(vehicle);
    if (it == _tracked.end()) {
        return;
    }

    Tracked& tracked = it->second;
    if (armed && !tracked.flight) {
        // Armed in the first heartbeat heard (Vehicle reads it before passing it on)
        _start(tracked, !tracked.heartbeatSeen);
    } else if (!armed && tracked.flight) {
        _end(tracked, QStringLiteral("disarmed"));
    }
}

void FlightTracker::_messageReceived(Vehicle* vehicle, const mavlink_message_t& message)
{
    const auto it = _tracked.find(vehicle);
    if ((it == _tracked.end()) || (message.sysid != vehicle->id()) ||
        (message.compid != vehicle->defaultComponentId())) {
        return;
    }

    Tracked& tracked = it->second;
    switch (message.msgid) {
        case MAVLINK_MSG_ID_HEARTBEAT: {
            mavlink_heartbeat_t heartbeat{};
            mavlink_msg_heartbeat_decode(&message, &heartbeat);
            tracked.heartbeatSeen = true;
            tracked.failsafe =
                (heartbeat.system_status == MAV_STATE_CRITICAL) || (heartbeat.system_status == MAV_STATE_EMERGENCY);
            break;
        }
        case MAVLINK_MSG_ID_BATTERY_STATUS: {
            mavlink_battery_status_t battery{};
            mavlink_msg_battery_status_decode(&message, &battery);
            if (battery.id != 0) {
                break;
            }
            // hJ, -1 for unknown
            tracked.energyWh = (battery.energy_consumed >= 0) ? (battery.energy_consumed / 36.0) : qQNaN();

            // The cells, where the monitor reports them: one without sends the battery's voltage in the first
            QList<double> cells;
            for (int i = 0; i < 10; ++i) {
                const uint16_t millivolts = battery.voltages[i];
                if ((millivolts != UINT16_MAX) && (millivolts > 0)) {
                    cells.append(millivolts / 1000.0);
                }
            }
            for (int i = 0; i < 4; ++i) {
                const uint16_t millivolts = battery.voltages_ext[i];
                if ((millivolts != UINT16_MAX) && (millivolts > 0)) {
                    cells.append(millivolts / 1000.0);
                }
            }
            const bool cellVoltages =
                std::all_of(cells.cbegin(), cells.cend(), [](double volts) { return (volts >= 2) && (volts <= 5); });
            if ((cells.size() >= 2) && cellVoltages) {
                tracked.cells = static_cast<int>(cells.size());
                tracked.minCell = *std::min_element(cells.cbegin(), cells.cend());
            } else {
                tracked.cells = 0;
                tracked.minCell = 0;
            }
            break;
        }
        case MAVLINK_MSG_ID_AUTOPILOT_VERSION: {
            mavlink_autopilot_version_t version{};
            mavlink_msg_autopilot_version_decode(&message, &version);
            QByteArray uid2;
            for (int i = 0; i < 18; ++i) {
                uid2.append(static_cast<char>(version.uid2[i]));
            }
            tracked.uid2 = QString::fromLatin1(uid2.toHex());
            break;
        }
#ifdef MAVLINK_MSG_ID_EKF_STATUS_REPORT
        case MAVLINK_MSG_ID_EKF_STATUS_REPORT: {
            mavlink_ekf_status_report_t ekf{};
            mavlink_msg_ekf_status_report_decode(&message, &ekf);
            // Mission Planner's EKF status: the worst variance, 1 when the estimator has no attitude or position
            double worst =
                std::max({static_cast<double>(ekf.velocity_variance), static_cast<double>(ekf.pos_horiz_variance),
                          static_cast<double>(ekf.pos_vert_variance), static_cast<double>(ekf.compass_variance),
                          static_cast<double>(ekf.terrain_alt_variance)});
            const uint16_t required = EKF_ATTITUDE | EKF_VELOCITY_HORIZ | EKF_POS_HORIZ_REL;
            if ((ekf.flags & required) != required) {
                worst = 1.0;
            }
            tracked.ekf = std::min(worst, 1.0);
            break;
        }
#endif
        default:
            break;
    }
}

void FlightTracker::_textReceived(Vehicle* vehicle, int componentId, int severity, const QString& text)
{
    const auto it = _tracked.find(vehicle);
    if ((it == _tracked.end()) || (componentId != vehicle->defaultComponentId())) {
        return;
    }

    Tracked& tracked = it->second;
    if (FlightInfo::isBanner(text)) {
        tracked.banner = text;
    }
    const QString board = FlightInfo::boardName(text);
    if (!board.isEmpty()) {
        tracked.board = board;
    }
    const QString frame = FlightInfo::frameName(text);
    if (!frame.isEmpty()) {
        tracked.frame = frame;
    }

    if (tracked.flight) {
        tracked.flight->addMessage(severity, text);
    }
}

void FlightTracker::_sampleAll()
{
    const qint64 nowMs = _clock.elapsed();
    for (auto& [vehicle, tracked] : _tracked) {
        if (!tracked.vehicle) {
            continue;
        }
        _updateLinkQuality(tracked, nowMs);
        if (tracked.flight) {
            tracked.flight->add(_sample(tracked, !vehicle->vehicleLinkManager()->communicationLost()));
        }
    }
}

void FlightTracker::_updateLinkQuality(Tracked& tracked, qint64 nowMs)
{
    const uint received = tracked.vehicle->messagesReceived();
    const uint lost = tracked.vehicle->messagesLost();
    if (received >= tracked.lastReceived) {
        tracked.received += received - tracked.lastReceived;
    }
    if (lost >= tracked.lastLost) {
        tracked.lost += lost - tracked.lastLost;
    }
    tracked.lastReceived = received;
    tracked.lastLost = lost;

    if ((nowMs - tracked.lastDecayMs) >= kLinkQualityDecayMs) {
        tracked.lastDecayMs = nowMs;
        tracked.received *= kLinkQualityDecay;
        tracked.lost *= kLinkQualityDecay;
    }

    const double total = tracked.received + tracked.lost;
    tracked.linkQuality =
        (total > 0) ? qBound(0, static_cast<int>(std::lround(100.0 * tracked.received / total)), 100) : 0;
}

void FlightTracker::_start(Tracked& tracked, bool armedBeforeConnect)
{
    Vehicle* const vehicle = tracked.vehicle;
    if (!vehicle) {
        return;
    }

    const VehicleKind kind = FlightInfo::classify(vehicle->vehicleType());
    if (kind == VehicleKind::None) {
        return;
    }

    // A log playing is not a flight
    const SharedLinkInterfacePtr link = vehicle->vehicleLinkManager()->primaryLink().lock();
    if (link && link->isLogReplay()) {
        return;
    }

    tracked.flight = std::make_unique<FlightRecord>(kind, _sample(tracked, true), armedBeforeConnect);
    qCDebug(FlightTrackerLog) << "Flight started, vehicle" << vehicle->id() << "armed before connect"
                              << armedBeforeConnect;

    if (armedBeforeConnect) {
        return;
    }

    QJsonObject properties = _describe(tracked, kind);
    const QJsonObject armed = tracked.flight->armedProperties();
    for (auto it = armed.constBegin(); it != armed.constEnd(); ++it) {
        properties.insert(it.key(), it.value());
    }
    properties[QStringLiteral("flight_id")] = tracked.flight->id();
    TitanAnalytics::instance()->capture(QStringLiteral("vehicle_armed"), properties);
}

void FlightTracker::_end(Tracked& tracked, const QString& reason)
{
    const std::unique_ptr<FlightRecord> flight = std::move(tracked.flight);
    if (!flight || !tracked.vehicle) {
        return;
    }

    // The state it disarmed in; a link closing or the app leaves the last one
    if (reason == QLatin1String("disarmed")) {
        flight->add(_sample(tracked, true));
    }
    qCDebug(FlightTrackerLog) << "Flight ended, vehicle" << tracked.vehicle->id() << reason;

    QJsonObject properties = _describe(tracked, flight->kind());
    const QJsonObject summary = flight->summary(reason);
    for (auto it = summary.constBegin(); it != summary.constEnd(); ++it) {
        properties.insert(it.key(), it.value());
    }
    properties[QStringLiteral("flight_id")] = flight->id();
    TitanAnalytics::instance()->capture(QStringLiteral("vehicle_disarmed"), properties);

    if ((reason == QLatin1String("disarmed")) && FlightSummary::worthShowing(summary)) {
        _showSummary(tracked, flight->kind(), summary);
    }
}

void FlightTracker::_showSummary(const Tracked& tracked, VehicleKind kind, const QJsonObject& summary)
{
    Fact* const show = SettingsManager::instance()->flyViewSettings()->showFlightSummary();
    if (!show || !show->rawValue().toBool()) {
        return;
    }

    // In the display's units
    FlightSummary::Units units;
    units.distance = FactMetaData::metersToAppSettingsHorizontalDistanceUnits(1.0).toDouble();
    units.altitude = FactMetaData::metersToAppSettingsVerticalDistanceUnits(1.0).toDouble();
    units.speed = FactMetaData::metersSecondToAppSettingsSpeedUnits(1.0).toDouble();
    units.distanceName = FactMetaData::appSettingsHorizontalDistanceUnitsString();
    units.altitudeName = FactMetaData::appSettingsVerticalDistanceUnitsString();
    units.speedName = FactMetaData::appSettingsSpeedUnitsString();

    QVariantList lines;
    for (const FlightSummary::Line& line : FlightSummary::lines(summary, kind, units)) {
        lines.append(QVariantMap{{QStringLiteral("label"), line.label}, {QStringLiteral("value"), line.value}});
    }

    QString title = FlightSummary::title(kind);
    if (_vehiclesConnected() > 1) {
        title = tr("%1 (Vehicle %2)").arg(title).arg(tracked.vehicle->id());
    }
    emit summaryReady(title, lines);
}

FlightSample FlightTracker::_sample(const Tracked& tracked, bool linkOk) const
{
    FlightSample sample;
    sample.timeMs = _clock.elapsed();
    sample.linkOk = linkOk;

    Vehicle* const vehicle = tracked.vehicle;
    if (!linkOk || !vehicle) {
        return sample;
    }

    sample.mode = vehicle->flightMode();
    sample.altitude = factValue(vehicle->altitudeRelative());
    sample.groundSpeed = factValue(vehicle->groundSpeed());
    sample.airSpeed = factValue(vehicle->airSpeed());
    sample.climbRate = factValue(vehicle->climbRate());
    sample.throttle = factValue(vehicle->throttlePct());
    sample.roll = factValue(vehicle->roll());
    sample.pitch = factValue(vehicle->pitch());

    const QGeoCoordinate coordinate = vehicle->coordinate();
    sample.hasPosition = coordinate.isValid();
    if (sample.hasPosition) {
        sample.lat = coordinate.latitude();
        sample.lon = coordinate.longitude();
    }

    const QmlObjectListModel* const batteries = vehicle->batteries();
    if (batteries && (batteries->count() > 0)) {
        if (BatteryFactGroup* const battery = batteries->value<BatteryFactGroup*>(0)) {
            sample.voltage = factValue(battery->voltage());
            sample.current = factValue(battery->current());
            sample.remaining = factValue(battery->percentRemaining());
            sample.usedMah = factValue(battery->mahConsumed());
        }
    }
    sample.usedWh = tracked.energyWh;
    sample.cells = tracked.cells;
    sample.minCell = tracked.minCell;

    VehicleGPSFactGroup* const gps = vehicle->gpsFactGroup();
    if (gps) {
        const double lock = factValue(gps->lock());
        sample.gpsFix = std::isfinite(lock) ? static_cast<int>(lock) : -1;
        const double count = factValue(gps->count());
        sample.satellites = std::isfinite(count) ? static_cast<int>(count) : 0;
        sample.hdop = factValue(gps->hdop());
    }

    sample.ekf = tracked.ekf;

    auto* const vibration = qobject_cast<VehicleVibrationFactGroup*>(vehicle->vibrationFactGroup());
    if (vibration) {
        double worst = 0;
        for (Fact* const axis : {vibration->xAxis(), vibration->yAxis(), vibration->zAxis()}) {
            const double value = factValue(axis);
            if (std::isfinite(value)) {
                worst = qMax(worst, value);
            }
        }
        sample.vibration = worst;

        qint64 clipping = 0;
        bool clippingKnown = false;
        for (Fact* const clipCount : {vibration->clipCount1(), vibration->clipCount2(), vibration->clipCount3()}) {
            const double value = factValue(clipCount);
            if (std::isfinite(value)) {
                clipping += static_cast<qint64>(value);
                clippingKnown = true;
            }
        }
        sample.clipping = clippingKnown ? clipping : -1;
    }

    sample.linkQuality = tracked.linkQuality;
    sample.failsafe = tracked.failsafe;
    return sample;
}

QJsonObject FlightTracker::_describe(const Tracked& tracked, VehicleKind kind) const
{
    // What the vehicle is, how it is connected, and what it carries
    Vehicle* const vehicle = tracked.vehicle;
    QJsonObject properties;
    if (!vehicle) {
        return properties;
    }

    const auto put = [&properties](const char* name, const QString& value) {
        if (!value.isEmpty()) {
            properties[QLatin1String(name)] = value;
        }
    };

    ParameterManager* const parameters = vehicle->parameterManager();
    const auto parameter = [parameters](const char* name) -> double {
        const QString parameterName = QString::fromLatin1(name);
        if (!parameters || !parameters->parameterExists(ParameterManager::defaultComponentId, parameterName)) {
            return qQNaN();
        }
        return factValue(parameters->getParameter(ParameterManager::defaultComponentId, parameterName));
    };

    QString linkType;
    bool simulated = std::isfinite(parameter("SIM_RATE_HZ")) || std::isfinite(parameter("SIM_SPEEDUP"));
    const SharedLinkInterfacePtr link = vehicle->vehicleLinkManager()->primaryLink().lock();
    const SharedLinkConfigurationPtr config = link ? link->linkConfiguration() : SharedLinkConfigurationPtr();
    if (config) {
        switch (config->type()) {
#ifndef QGC_NO_SERIAL_LINK
            case LinkConfiguration::TypeSerial:
                linkType = QStringLiteral("Serial");
                break;
#endif
            case LinkConfiguration::TypeUdp:
                linkType = QStringLiteral("UDP");
                break;
            case LinkConfiguration::TypeTcp:
                linkType = QStringLiteral("TCP");
                break;
            case LinkConfiguration::TypeBluetooth:
                linkType = QStringLiteral("Bluetooth");
                break;
#ifdef QT_DEBUG
            case LinkConfiguration::TypeMock:
                linkType = QStringLiteral("Mock");
                simulated = true;
                break;
#endif
            default:
                break;
        }
    }

    properties[QStringLiteral("vehicle_class")] = FlightInfo::kindName(kind);
    properties[QStringLiteral("vehicle_type")] = FlightInfo::vehicleTypeName(vehicle->vehicleType());
    properties[QStringLiteral("autopilot")] = FlightInfo::autopilotName(vehicle->firmwareType());
    properties[QStringLiteral("firmware")] = FlightInfo::firmwareName(vehicle->firmwareType(), kind);
    properties[QStringLiteral("sitl")] = simulated;
    properties[QStringLiteral("vehicles_connected")] = qMax(1, _vehiclesConnected());

    const int majorVersion = vehicle->firmwareMajorVersion();
    put("firmware_version", FlightInfo::firmwareVersion(majorVersion, vehicle->firmwareMinorVersion(),
                                                        vehicle->firmwarePatchVersion(), tracked.banner));
    if (majorVersion >= 0) {
        put("firmware_release",
            FlightInfo::firmwareRelease(static_cast<FIRMWARE_VERSION_TYPE>(vehicle->firmwareVersionType())));
    }
    put("board", tracked.board);
    put("frame", tracked.frame);
    put("vehicle_id", FlightInfo::vehicleId(vehicle->vehicleUID(), tracked.uid2));
    put("link_type", linkType);

    const bool selected = (MultiVehicleManager::instance()->activeVehicle() == vehicle);
    properties[QStringLiteral("joystick")] =
        selected && JoystickManager::instance()->activeJoystickEnabledForActiveVehicle();

    const double capacity = parameter("BATT_CAPACITY");
    if (std::isfinite(capacity) && (capacity > 0)) {
        properties[QStringLiteral("battery_capacity_mah")] = static_cast<qint64>(std::llround(capacity));
    }

    const double fence = parameter("FENCE_ENABLE");
    if (std::isfinite(fence)) {
        properties[QStringLiteral("fence_enabled")] = (fence > 0);
    }

    // The mission's items after home, which the firmware may keep as the first
    if (MissionManager* const missions = vehicle->missionManager()) {
        qsizetype items = missions->missionItems().count();
        if ((items > 0) && vehicle->firmwarePlugin()->sendHomePositionToVehicle()) {
            items--;
        }
        if (items > 0) {
            properties[QStringLiteral("mission_items")] = items;
        }
    }
    if (RallyPointManager* const rally = vehicle->rallyPointManager()) {
        const qsizetype points = rally->points().count();
        if (points > 0) {
            properties[QStringLiteral("rally_points")] = points;
        }
    }

    const int sensors = vehicle->sensorsPresentBits();
    if (sensors != 0) {
        const auto has = [sensors](int bit) { return (sensors & bit) != 0; };
        properties[QStringLiteral("has_gps")] = has(MAV_SYS_STATUS_SENSOR_GPS);
        properties[QStringLiteral("has_compass")] = has(MAV_SYS_STATUS_SENSOR_3D_MAG);
        properties[QStringLiteral("has_airspeed")] = has(MAV_SYS_STATUS_SENSOR_DIFFERENTIAL_PRESSURE);
        properties[QStringLiteral("has_rangefinder")] = has(MAV_SYS_STATUS_SENSOR_LASER_POSITION);
        properties[QStringLiteral("has_optical_flow")] = has(MAV_SYS_STATUS_SENSOR_OPTICAL_FLOW);
        properties[QStringLiteral("has_visual_odometry")] = has(MAV_SYS_STATUS_SENSOR_VISION_POSITION);
        properties[QStringLiteral("has_proximity")] = has(MAV_SYS_STATUS_SENSOR_PROXIMITY);
    }

    return properties;
}

int FlightTracker::_vehiclesConnected() const
{
    int count = 0;
    for (const auto& [vehicle, tracked] : _tracked) {
        Q_UNUSED(vehicle)
        if (tracked.vehicle && (FlightInfo::classify(tracked.vehicle->vehicleType()) != VehicleKind::None)) {
            count++;
        }
    }
    return count;
}
