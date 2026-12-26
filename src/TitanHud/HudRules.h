#pragma once

#include <array>
#include <functional>
#include <initializer_list>
#include <optional>

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QtNumeric>
#include <QtGui/QColor>
#include <QtGui/QPainterPath>

/// What one Titan HUD frame shows, already in the user's units, gathered on the GUI thread so painting needs nothing
/// else. Angles are in degrees.
struct HudFrame
{
    qreal width = 0.0;
    qreal height = 0.0;
    bool drawBackground = true;            ///< The sky and the ground; off over video
    double symbolScale = 1.0;              ///< The fork's HUD scale: the size of the text and the symbols
    QColor symbolColor{0xF8, 0xF8, 0xF8};  ///< The marks and texts
    qint64 clockMs = 0;                    ///< Drives the flashing

    bool connected = false;  ///< A vehicle; without one the attitude and the tapes show in gray, and nothing else
    bool armed = false;
    double roll = 0.0;
    double pitch = 0.0;
    double heading = 0.0;
    double groundCourse = qQNaN();
    double navBearing = 0.0;   ///< Where the autopilot is steering
    double homeBearing = 0.0;  ///< From the vehicle to home
    double distanceToHome = 0.0;
    double airspeed = 0.0;
    double groundspeed = 0.0;
    double targetSpeed = 0.0;
    double airspeedAccel = 0.0;  ///< Speed units a second
    bool lowAirspeed = false;
    bool lowGroundspeed = false;
    double altitude = 0.0;  ///< Above home
    double targetAltitude = 0.0;
    bool homeSet = false;
    double northMeters = qQNaN();  ///< The vehicle's place from home, for the grid on the ground
    double eastMeters = qQNaN();
    double heightMeters = 0.0;
    double climbRate = 0.0;      ///< m/s
    double speedPerMeter = 1.0;  ///< The speed unit in 1 m/s
    double altitudePerMeter = 1.0;
    double distancePerMeter = 1.0;
    QString speedUnits = QStringLiteral("m/s");
    QString altitudeUnits = QStringLiteral("m");
    QString distanceUnits = QStringLiteral("m");
    QString mode;
    int wpNumber = 0;
    double wpDistance = 0.0;  ///< Distance units
    double wpBearing = 0.0;
    bool atTarget = false;    ///< About at the waypoint: its distance and ETA are left out
    double xtrack = 0.0;      ///< m
    double aoa = 0.0;
    double ssa = 0.0;

    struct Battery
    {
        double voltage = qQNaN();
        double current = qQNaN();
        double remaining = qQNaN();  ///< %
        int chargeState = 0;         ///< MAV_BATTERY_CHARGE_STATE
    };

    QList<Battery> batteries;
    double ekfStatus = 0.0;
    double vibration = 0.0;    ///< The worst axis
    double load = 0.0;         ///< %
    double linkQuality = 0.0;  ///< %, 0 once packets stop coming
    bool prearmOk = false;
    bool safetyActive = false;
    bool failsafe = false;
    QString message;
    int messageSeverity = 6;  ///< MAV_SEVERITY
};

/// The Titan HUD's rules and sizes, worked out before it paints, as TitanPlanner's TitanHud works them out.
namespace HudRules {

constexpr int BLINK_MS = 400;           ///< How long a flashing warning is on, and then off
constexpr double TREND_SECONDS = 6.0;   ///< The trend marks say where a value will be after this long
constexpr double HEADING_RANGE = 30.0;  ///< The heading tape shows this either side of the heading
constexpr int GRID_STEPS = 24;          ///< The steps the grid on the ground fades in by under the horizon
constexpr double TEXT_SCALE = 0.85;     ///< The text's size, TitanPlanner's Medium

/// Halves away from zero
double roundAway(double value);
/// A value the vehicle has reported, held in range; none for NaN or infinity
std::optional<double> known(double value);
/// The signed difference from b to a, -180 to 180
double angleDiff(double a, double b);
bool blinkOn(qint64 nowMs);

/// Text keeps a readable size, so a smaller HUD shows less
enum class Detail
{
    Minimal,  ///< A picture in a picture: the attitude, the readouts and the alerts
    Compact,
    Full
};

struct Layout
{
    double W = 0.0;
    double H = 0.0;
    double cx = 0.0;
    double cy = 0.0;
    Detail detail = Detail::Full;
    double unit = 1.0;  ///< 1% of the HUD's height, or of its 4:3 width where that is less
    double line = 1.25;
    double outline = 1.0;
    double text = 8.5;           ///< The battery's percentage and the message
    double small = 7.5;          ///< Labels and rows
    double large = 10.0;         ///< The readouts and the mode
    double ppd = 1.0;            ///< Pixels per degree of pitch
    double tapeOffset = 0.0;     ///< From the center to each tape's spine
    double tapeHalf = 0.0;
    double field = 0.0;          ///< Where the pitch ladder has faded out; the bank scale's radius
    double margin = 3.0;
    double messageBottom = 0.0;  ///< The foot of a message over the flight mode
};

Layout layout(double width, double height, double symbolScale = 1.0);

/// Marks fade out toward the edge of their area: opaque within inner of the center, gone from outer
struct Fade
{
    enum class Kind
    {
        Radial,
        Vertical,
        Horizontal
    };

    Kind kind = Kind::Radial;
    double x = 0.0;
    double y = 0.0;
    double inner = 0.0;
    double outer = 1.0;

    double alphaAt(double atX, double atY) const;
};

struct Rect
{
    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;

    bool operator==(const Rect&) const = default;
};

/// Where a line of text from left, centered on y, is
Rect lineAt(double left, double y, double width, double size);
Rect join(const std::optional<Rect>& a, const Rect& b);
/// Whether a would cover b, or come within gap of it
bool near(const Rect& a, const std::optional<Rect>& b, double gap);
/// A plate raised over whatever of below it would cover, and over what that brings it to
Rect lift(const Rect& plate, std::initializer_list<std::optional<Rect>> below, double gap);

/// The smallest of 1, 2 and 5 times a power of ten that is at least least
double niceStep(double least);

struct TapeSteps
{
    double major = 1.0;
    double minor = 1.0;

    bool operator==(const TapeSteps&) const = default;
};

/// Labels at least two and a half text heights apart, marks one and a half units
TapeSteps tapeSteps(double pxPerUnit, double small, double unit);

struct TapeMark
{
    double value = 0.0;
    bool major = false;
};

/// The marks within range of the value, lowest first; none below zero where the value can't be
QList<TapeMark> tapeMarks(double value, double range, TapeSteps steps, bool positive);

struct RollingDigit
{
    QChar text;
    int place = 0;     ///< From the right
    double row = 0.0;  ///< Down from the middle, in rows
};

/// An odometer that rests on the rounded value and turns over quickly round each half, the higher digits along with it
/// while every digit below shows 9
QList<RollingDigit> rollingDigits(double value);

/// Whether where the autopilot is going, and its ETA, show: gone once about there, back only clear of it
bool targetShown(bool was, double meters, double radius);
QString targetLabel(const QString& mode, int wpNumber);

/// m:ss, or h:mm:ss from an hour
QString formatTime(double seconds);
QString formatDistance(double distance, const QString& unit);
/// One decimal and always a sign, but no minus on a zero
QString formatSigned(double value);

/// A text's width in a size, as the painter measures it
using Measure = std::function<double(double size, const QString& text, bool bold)>;

/// The text, cut short with an ellipsis where it is wider than room
QString fit(double size, const QString& text, double room, const Measure& measure);

struct MessageFit
{
    QString text;
    double size = 0.0;
    double width = 0.0;
};

/// Its size and its words: shrunk only past room, to four fifths of the small text, and cut short past that
MessageFit messageFit(const QString& text, double room, double textSize, double smallSize, const Measure& measure);

struct HeadingMark
{
    int deg = 0;
    double off = 0.0;
};

/// The heading's marks each 5 degrees within 30 of it, with how far they are from it
QList<HeadingMark> headingMarks(double heading);

struct HeadingOff
{
    double off = 0.0;
    int held = 0;  ///< -1 or 1 where the bearing is held at the tape's end
};

HeadingOff headingOff(double bearing, double heading);

/// The grid on the ground under the vehicle, in the pitch ladder's projection, its lines before the roll and y down
/// from the center: a path for each step of its fade, the even lines' 0 to GRID_STEPS and then the odd ones'. Its
/// spacing doubles with height; every other line, about to go, is fainter by odd, 0 to 1, so that none pops.
struct GroundGrid
{
    std::array<QPainterPath, 2 * (GRID_STEPS + 1)> paths;
    double odd = 0.0;
};

GroundGrid groundGrid(double height, double ppd, double pitch, double heading, double north, double east,
                      double vehicleHeight);

/// 0 well, 1 a caution, 2 a warning
using Alert = int;

/// The link's, the EKF's and the vibration's rows in the top left corner
struct SystemRow
{
    QString text;
    Alert alert = 0;
    std::optional<double> signal;  ///< The link's quality, as bars before the text
    bool bold = false;
    QString widest;  ///< The text at its widest, so that what keeps clear of the row stays put as it changes
};

struct BatteryRow
{
    QString label;
    std::optional<double> voltage;
    std::optional<double> current;
    std::optional<double> remaining;
    Alert alert = 0;
};

/// What the Titan HUD shows of a HudFrame: none for what the vehicle has not reported
struct TitanFrame
{
    bool live = false;  ///< Packets are coming; without them every mark is light gray
    bool connected = false;
    double roll = 0.0;
    double pitch = 0.0;
    double heading = 0.0;
    double aoa = 0.0;  ///< The marker of the way through the air: down from the nose by this, right by ssa
    double ssa = 0.0;
    std::optional<double> track;
    double turn = 0.0;  ///< The change of heading in TREND_SECONDS
    std::optional<double> targetHeading;

    struct Speed
    {
        double value = 0.0;
        bool air = false;  ///< AS, else GS
        double trend = 0.0;
        double range = 12.0;
        std::optional<double> target;
        bool low = false;
    } speed;

    double groundspeed = 0.0;
    bool groundspeedLow = false;

    struct Altitude
    {
        double value = 0.0;
        double trend = 0.0;
        double range = 15.0;
        std::optional<double> target;
        bool ground = false;
    } altitude;

    double climb = 0.0;  ///< In the speed's unit
    std::optional<double> xtrack;

    struct Home
    {
        double distance = 0.0;
        double bearing = 0.0;
    };

    std::optional<Home> home;

    struct Target
    {
        QString label;
        double distance = 0.0;
        double bearing = 0.0;
        std::optional<double> eta;
    };

    std::optional<Target> target;
    QList<SystemRow> systems;
    QList<BatteryRow> batteries;
    std::optional<bool> readyToArm;  ///< While disarmed
    bool safety = false;
    QString mode;
    QStringList callouts;  ///< Over the middle, the first the lowest

    struct Message
    {
        QString text;
        Alert alert = 0;
    };

    std::optional<Message> message;
};

TitanFrame titanFrame(const HudFrame& f);

/// A parameter of the vehicle's, none where it has no such parameter
using ParameterLookup = std::function<std::optional<double>(const QString& name)>;

/// How near its target the vehicle counts as there, in metres: the waypoint radius, and for a plane no less than the
/// radius it circles at
double waypointRadius(const ParameterLookup& parameter, bool plane, const QString& mode);

}  // namespace HudRules
