#pragma once

#include <QtCore/QString>

#include "MAVLinkLib.h"

/// The kinds of vehicle the flight statistics tell apart. None is anything that doesn't fly or drive: a ground
/// station, gimbal, camera, antenna tracker or companion computer.
enum class VehicleKind
{
    None,
    Copter,
    Helicopter,
    Plane,
    VTOL,
    Blimp,
    Rover,
    Boat,
    Sub,
};

/// What the flight statistics say about a vehicle, in words that read well in PostHog, as TitanPlanner's FlightInfo
/// says them: its kind, firmware, board and frame, an id that can't be traced back to its serial number, and the
/// alerts its status texts tell of.
namespace FlightInfo {

VehicleKind classify(MAV_TYPE type);
bool isAircraft(VehicleKind kind);
QString kindName(VehicleKind kind);

/// "Quadrotor", "Fixed Wing", "VTOL Tiltrotor", "Ground Rover"
QString vehicleTypeName(MAV_TYPE type);

QString autopilotName(MAV_AUTOPILOT autopilot);

/// ArduPilot's firmware by the kind of vehicle (a helicopter runs ArduCopter, a VTOL ArduPlane, a boat ArduRover),
/// else the autopilot's name
QString firmwareName(MAV_AUTOPILOT autopilot, VehicleKind kind);

/// "4.5.7" from AUTOPILOT_VERSION (a major of -1 is unknown), else from the vehicle's banner
/// ("ArduCopter V4.5.7 (2a3dc4b7)"), else empty
QString firmwareVersion(int majorVersion, int minorVersion, int patchVersion, const QString& banner);

/// official, rc, beta, alpha or dev
QString firmwareRelease(FIRMWARE_VERSION_TYPE type);

/// The board's name from the line ArduPilot sends with its serial number ("CubeOrange 003F0036 3133510D 36383430"),
/// without the number; empty for any other line, or one whose first word could be part of it
QString boardName(const QString& serialLine);

/// "QUAD/X" from ArduPilot's "Frame: QUAD/X", else empty
QString frameName(const QString& frameLine);

/// Whether a status text is the vehicle's banner, "ArduCopter V4.5.7 (2a3dc4b7)"
bool isBanner(const QString& text);

/// The same short id for the same autopilot every time, and the one TitanPlanner gives it, from its unique id
/// (AUTOPILOT_VERSION's uid2 as hex, else uid) through SHA-256, so that it counts vehicles without giving their serial
/// numbers. Empty without one, as in SITL.
QString vehicleId(quint64 uid, const QString& uid2Hex);

QString gpsFixName(int fix);

/// The alert a status text tells of, by its words and not its numbers: crash, thrust_loss, yaw_imbalance, parachute,
/// radio_failsafe, gcs_failsafe, ekf_failsafe, battery_failsafe, fence_breach, terrain_failsafe, gps_glitch,
/// vibration_compensation, ekf_lane_switch, internal_error, or failsafe for another. Empty for a text that tells of
/// none.
QString alert(const QString& text);

bool isMissionComplete(const QString& text);

/// A time in its units, to the second: "45 sec", "2 min 20 sec", "2 min", "1 hr 2 min 3 sec"; "0 sec" for none
QString duration(double seconds);

}  // namespace FlightInfo
