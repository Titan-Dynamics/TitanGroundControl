#pragma once

#include <map>
#include <memory>

#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>

#include "FlightRecord.h"
#include "MAVLinkLib.h"

class Vehicle;

/// The vehicles' flights (or drives, or dives) in the usage statistics, as TitanPlanner's FlightTracking sends them:
/// vehicle_armed as one arms, with what the vehicle is and its state, and vehicle_disarmed as its flight ends
/// (disarmed, disconnected or app_closed), with the same and how it went, linked by flight_id. Each vehicle's flight is
/// a FlightRecord sampled five times a second; what QGroundControl's Vehicle doesn't keep (the EKF's variances, the
/// battery's energy and cells, its critical state, its unique id, board and frame) is read from its messages. A log
/// playing is left out. Nothing sent says where a vehicle is: distances and heights are from home.
class FlightTracker : public QObject
{
    Q_OBJECT

public:
    explicit FlightTracker(QObject* parent = nullptr);
    ~FlightTracker() override;

    /// Ends the flights going on, as the app closes
    void endAll(const QString& reason);

private:
    struct Tracked
    {
        QPointer<Vehicle> vehicle;
        std::unique_ptr<FlightRecord> flight;
        bool heartbeatSeen = false;
        bool failsafe = false;
        double ekf = 0;
        double energyWh = qQNaN();
        int cells = 0;
        double minCell = 0;
        QString banner;
        QString board;
        QString frame;
        QString uid2;

        // Mission Planner's link quality: packets received and lost, both cut by a fifth every five seconds
        uint lastReceived = 0;
        uint lastLost = 0;
        double received = 0;
        double lost = 0;
        qint64 lastDecayMs = 0;
        int linkQuality = 0;
    };

    void _vehicleAdded(Vehicle* vehicle);
    void _vehicleRemoved(Vehicle* vehicle);
    void _armedChanged(Vehicle* vehicle, bool armed);
    void _messageReceived(Vehicle* vehicle, const mavlink_message_t& message);
    void _textReceived(Vehicle* vehicle, int componentId, int severity, const QString& text);
    void _sampleAll();
    void _start(Tracked& tracked, bool armedBeforeConnect);
    void _end(Tracked& tracked, const QString& reason);
    void _updateLinkQuality(Tracked& tracked, qint64 nowMs);
    FlightSample _sample(const Tracked& tracked, bool linkOk) const;
    QJsonObject _describe(const Tracked& tracked, VehicleKind kind) const;
    int _vehiclesConnected() const;

    std::map<Vehicle*, Tracked> _tracked;
    QTimer _sampleTimer;
    QElapsedTimer _clock;
};
