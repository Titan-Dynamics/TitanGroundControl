#include "HudItem.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include <QtConcurrent/QtConcurrentRun>
#include <QtCore/QtMath>
#include <QtGui/QPainter>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGSimpleTextureNode>

#include "BatteryFactGroupListModel.h"
#include "Fact.h"
#include "FactGroup.h"
#include "FactMetaData.h"
#include "QmlObjectListModel.h"
#include "VehicleGPSFactGroup.h"
#include "VehicleLinkManager.h"

namespace {
/// At most about 60 frames a second
constexpr int MIN_PAINT_INTERVAL_MS = 16;
constexpr double METERS_PER_DEGREE = 111319.5;

double factValue(Fact* fact)
{
    return fact ? fact->rawValue().toDouble() : qQNaN();
}

double groupValue(FactGroup* group, const char* name)
{
    if (!group) {
        return qQNaN();
    }
    return factValue(group->getFact(QString::fromLatin1(name)));
}

/// What the vehicle has not reported counts as zero, as in Mission Planner
double orZero(double value)
{
    return std::isnan(value) ? 0.0 : value;
}

HudFrame::Battery batteryValues(QmlObjectListModel* batteries, int index)
{
    HudFrame::Battery values;
    if (!batteries || (batteries->count() <= index)) {
        return values;
    }
    auto* const battery = qobject_cast<BatteryFactGroup*>(batteries->get(index));
    if (!battery) {
        return values;
    }
    values.voltage = factValue(battery->voltage());
    values.current = factValue(battery->current());
    values.remaining = factValue(battery->percentRemaining());
    values.chargeState = battery->chargeState()->rawValue().toInt();
    return values;
}
}  // namespace

HudItem::HudItem(QQuickItem* parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    _clock.start();
    _painter.setMaxThreadCount(1);
    _paintInterval.setSingleShot(true);
    _paintInterval.setInterval(MIN_PAINT_INTERVAL_MS);
    (void) connect(&_paintInterval, &QTimer::timeout, this, [this]() {
        if (_paintPending) {
            _requestPaint();
        }
    });
}

HudItem::~HudItem()
{
    // The painting thread uses this item's painter
    _painter.clear();
    _painter.waitForDone();
}

void HudItem::setHudData(HudData* data)
{
    if (_data == data) {
        return;
    }
    if (_data) {
        (void) disconnect(_data, nullptr, this, nullptr);
    }
    _data = data;
    if (_data) {
        (void) connect(_data, &HudData::dataChanged, this, &HudItem::_requestPaint);
        (void) connect(_data, &HudData::vehicleChanged, this,
                       [this]() { _connectVehicle(_data ? _data->vehicle() : nullptr); });
    }
    _connectVehicle(_data ? _data->vehicle() : nullptr);
    emit hudDataChanged();
    _requestPaint();
}

void HudItem::setDrawBackground(bool draw)
{
    if (_drawBackground == draw) {
        return;
    }
    _drawBackground = draw;
    emit drawBackgroundChanged();
    _requestPaint();
}

void HudItem::setSymbolColor(const QColor& color)
{
    if (color == _symbolColor) {
        return;
    }
    _symbolColor = color;
    emit symbolColorChanged();
    _requestPaint();
}

void HudItem::setSymbolScale(qreal scale)
{
    if (qFuzzyCompare(_symbolScale, scale)) {
        return;
    }
    _symbolScale = scale;
    emit symbolScaleChanged();
    _requestPaint();
}

void HudItem::_connectVehicle(Vehicle* vehicle)
{
    if (_connectedVehicle) {
        for (Fact* fact : {_connectedVehicle->roll(), _connectedVehicle->pitch(), _connectedVehicle->heading()}) {
            (void) disconnect(fact, nullptr, this, nullptr);
        }
    }
    _connectedVehicle = vehicle;
    if (_connectedVehicle) {
        // Attitude arrives faster than the data tick; repaint on it so the horizon never lags
        for (Fact* fact : {_connectedVehicle->roll(), _connectedVehicle->pitch(), _connectedVehicle->heading()}) {
            (void) connect(fact, &Fact::rawValueChanged, this, &HudItem::_requestPaint);
        }
    }
    _requestPaint();
}

HudFrame HudItem::_collectFrame() const
{
    HudFrame f;
    f.width = width();
    f.height = height();
    f.drawBackground = _drawBackground;
    f.symbolScale = _symbolScale;
    f.symbolColor = _symbolColor;
    f.clockMs = _clock.elapsed();
    f.speedUnits = FactMetaData::appSettingsSpeedUnitsString();
    f.altitudeUnits = FactMetaData::appSettingsVerticalDistanceUnitsString();
    f.distanceUnits = FactMetaData::appSettingsHorizontalDistanceUnitsString();
    f.speedPerMeter = FactMetaData::metersSecondToAppSettingsSpeedUnits(1.0).toDouble();
    f.altitudePerMeter = FactMetaData::metersToAppSettingsVerticalDistanceUnits(1.0).toDouble();
    f.distancePerMeter = FactMetaData::metersToAppSettingsHorizontalDistanceUnits(1.0).toDouble();

    Vehicle* const vehicle = _data ? _data->vehicle() : nullptr;
    if (!vehicle) {
        return f;
    }

    f.connected = true;
    f.armed = vehicle->armed();
    f.roll = factValue(vehicle->roll());
    f.pitch = factValue(vehicle->pitch());
    f.heading = factValue(vehicle->heading());
    f.groundCourse = groupValue(vehicle->gpsFactGroup(), "courseOverGround");
    f.navBearing = orZero(_data->navBearing());
    f.homeBearing = factValue(vehicle->headingToHome());
    f.distanceToHome = factValue(vehicle->distanceToHome()) * f.distancePerMeter;

    const double airspeed = factValue(vehicle->airSpeed());
    const double groundspeed = factValue(vehicle->groundSpeed());
    f.airspeed = airspeed * f.speedPerMeter;
    f.groundspeed = groundspeed * f.speedPerMeter;
    f.targetSpeed = orZero(_data->targetAirspeed()) * f.speedPerMeter;
    f.airspeedAccel = _data->airspeedAccel() * f.speedPerMeter;
    // The lowest safe airspeed, where the vehicle's parameters say
    if (const std::optional<double> lowest = _data->parameter(QStringLiteral("AIRSPEED_MIN"))) {
        f.lowAirspeed = airspeed < *lowest;
        f.lowGroundspeed = groundspeed < *lowest;
    }

    const double altitude = factValue(vehicle->altitudeRelative());
    f.altitude = altitude * f.altitudePerMeter;
    f.targetAltitude = orZero(_data->targetAltitude()) * f.altitudePerMeter;
    f.homeSet = vehicle->homePosition().isValid();
    // The grid on the ground is laid out from home, so it slides by under the vehicle
    const QGeoCoordinate home = vehicle->homePosition();
    const QGeoCoordinate position = vehicle->coordinate();
    if (home.isValid() && position.isValid()) {
        f.northMeters = (position.latitude() - home.latitude()) * METERS_PER_DEGREE;
        f.eastMeters = (position.longitude() - home.longitude()) * METERS_PER_DEGREE *
                       std::cos(qDegreesToRadians(home.latitude()));
    }
    f.heightMeters = altitude;
    f.climbRate = factValue(vehicle->climbRate());

    f.mode = vehicle->flightMode();
    f.wpNumber = static_cast<int>(orZero(factValue(vehicle->missionItemIndex())));
    f.wpDistance = orZero(_data->wpDistance()) * f.distancePerMeter;
    f.wpBearing = orZero(_data->targetBearing());
    f.atTarget = _data->atTarget();
    f.xtrack = orZero(_data->xtrackError());
    f.aoa = orZero(_data->angleOfAttack());
    f.ssa = orZero(_data->sideslip());

    f.batteries.append(batteryValues(vehicle->batteries(), 0));
    const HudFrame::Battery second = batteryValues(vehicle->batteries(), 1);
    if (second.voltage > 0.0) {
        f.batteries.append(second);
    }

    f.ekfStatus = _data->ekfStatus();
    FactGroup* const vibration = vehicle->vibrationFactGroup();
    f.vibration = std::max({orZero(groupValue(vibration, "xAxis")), orZero(groupValue(vibration, "yAxis")),
                            orZero(groupValue(vibration, "zAxis"))});
    f.load = _data->load();
    // Without packets every mark turns gray and LINK LOST flashes
    f.linkQuality = vehicle->vehicleLinkManager()->communicationLost()
                        ? 0.0
                        : std::clamp(100.0 - vehicle->mavlinkLossPercent(), 0.0, 100.0);
    // Ready, or the autopilot runs no pre-arm checks
    f.prearmOk = !vehicle->readyToFlyAvailable() || vehicle->readyToFly();
    f.safetyActive = _data->safetyActive();
    f.failsafe = _data->failsafe();
    f.message = _data->message();
    f.messageSeverity = _data->messageSeverity();
    return f;
}

void HudItem::_requestPaint()
{
    _paintPending = true;
    if (_painting || _paintInterval.isActive() || !window() || !isVisible() || (width() < 1.0) || (height() < 1.0)) {
        // Picked up when the running frame finishes, the interval ends, or the item is shown or resized
        return;
    }
    _paintPending = false;
    _painting = true;
    _paintInterval.start();

    const HudFrame f = _collectFrame();
    const qreal devicePixelRatio = window()->effectiveDevicePixelRatio();
    (void) QtConcurrent::run(&_painter, [this, f, devicePixelRatio]() {
        QImage image((QSizeF(f.width, f.height) * devicePixelRatio).toSize(), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(devicePixelRatio);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            _hudPainter.paint(painter, f);
        }
        return image;
    }).then(this, [this](const QImage& image) {
        _image = image;
        _imageChanged = true;
        _painting = false;
        update();
        if (_paintPending) {
            _requestPaint();
        }
    });
}

void HudItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        _requestPaint();
    }
}

void HudItem::itemChange(ItemChange change, const ItemChangeData& value)
{
    QQuickItem::itemChange(change, value);
    if ((change == ItemSceneChange) || (change == ItemVisibleHasChanged) ||
        (change == ItemDevicePixelRatioHasChanged)) {
        _requestPaint();
    }
}

QSGNode* HudItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
    auto* node = static_cast<QSGSimpleTextureNode*>(oldNode);
    if (_image.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
        _imageChanged = true;
    }
    if (_imageChanged) {
        node->setTexture(window()->createTextureFromImage(_image, QQuickWindow::TextureHasAlphaChannel));
        _imageChanged = false;
    }
    // Stretched over a resize until the frame for the new size is in
    node->setRect(boundingRect());
    return node;
}
