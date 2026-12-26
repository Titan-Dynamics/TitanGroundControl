#include "HudRules.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <QtCore/QtMath>

namespace HudRules {

namespace {

constexpr double MAX_VALUE = 1e9;
/// The share of a unit over which a digit turns to the next, centered on the half
constexpr double ROLL = 0.2;

double jsRound(double value)
{
    return std::floor(value + 0.5);
}

double any(double value)
{
    return known(value).value_or(0.0);
}

/// fmod's sign, as JavaScript's %, then within 0 to 360
double wrap360(double degrees)
{
    return std::fmod(std::fmod(degrees, 360.0) + 360.0, 360.0);
}

Alert above(double value, double caution, double warning)
{
    return value > warning ? 2 : value > caution ? 1 : 0;
}

SystemRow systemRow(const QString& text, Alert alert, std::optional<double> signal = std::nullopt, bool bold = false,
                    const QString& widest = QString())
{
    SystemRow row;
    row.text = text;
    row.alert = alert;
    row.signal = signal;
    row.bold = bold;
    row.widest = widest;
    return row;
}

QList<SystemRow> systemRows(const HudFrame& f, bool live)
{
    QList<SystemRow> rows;
    if (!live) {
        rows.append(systemRow(QStringLiteral("LOST"), 2, 0.0, false, QStringLiteral("100%")));
    } else if (std::isfinite(f.linkQuality)) {
        const double quality = std::clamp(f.linkQuality, 0.0, 100.0);
        rows.append(systemRow(QStringLiteral("%1%").arg(jsRound(quality)),
                              quality >= 80.0   ? 0
                              : quality >= 50.0 ? 1
                                                : 2,
                              quality, false, QStringLiteral("100%")));
    }
    rows.append(systemRow(QStringLiteral("EKF"), above(f.ekfStatus, 0.5, 0.8), std::nullopt, true));
    rows.append(systemRow(QStringLiteral("VIB"), above(f.vibration, 30.0, 60.0), std::nullopt, true));
    if (f.load >= 90.0) {
        rows.append(systemRow(QStringLiteral("CPU %1%").arg(jsRound(f.load)), 1, std::nullopt, false,
                              QStringLiteral("CPU 100%")));
    }
    return rows;
}

}  // namespace

double roundAway(double value)
{
    const double rounded = std::copysign(jsRound(std::abs(value)), value);
    return rounded == 0.0 ? 0.0 : rounded;
}

std::optional<double> known(double value)
{
    if (!std::isfinite(value)) {
        return std::nullopt;
    }
    return std::clamp(value, -MAX_VALUE, MAX_VALUE);
}

double angleDiff(double a, double b)
{
    const double d = std::fmod(a - b, 360.0);
    return d > 180.0 ? d - 360.0 : d < -180.0 ? d + 360.0 : d;
}

bool blinkOn(qint64 nowMs)
{
    return (nowMs / BLINK_MS) % 2 == 0;
}

Layout layout(double width, double height, double symbolScale)
{
    Layout l;
    l.W = width;
    l.H = height;
    // How much shows goes by the HUD's own size; the fork's HUD scale only makes it larger or smaller
    const double size = std::min(height, width * 0.75) / 100.0;
    l.detail = size >= 4.4 ? Detail::Full : size >= 2.2 ? Detail::Compact : Detail::Minimal;
    l.unit = size * (std::isfinite(symbolScale) ? std::clamp(symbolScale, 0.5, 2.0) : 1.0);
    const bool minimal = l.detail == Detail::Minimal;
    const double of = TEXT_SCALE * l.unit;
    l.text = std::max(minimal ? 7.5 : 8.5, 4.1 * of);
    l.small = std::max(minimal ? 7.0 : 7.5, 3.57 * of);
    l.large = std::max(minimal ? 9.0 : 10.0, 4.6 * of);
    l.cx = width / 2.0;
    l.cy = height / 2.0;
    l.margin = std::max(3.0, 1.6 * l.unit);
    l.tapeOffset = std::min(0.31 * width, 44.0 * l.unit);
    // At the foot, the flight mode and a message over it, which the bank scale and the mark under it keep clear of
    l.messageBottom = height - l.margin - 1.44 * (minimal ? l.text : l.large) - 0.5 * l.unit;
    const double underCenter = l.messageBottom - 1.6 * l.text - 2.0 * l.unit - l.cy;
    l.line = std::max(1.25, 0.24 * l.unit);
    l.outline = std::max(1.0, 0.2 * l.unit);
    l.ppd = 1.75 * l.unit;
    l.tapeHalf = std::min(0.27 * height, 27.0 * l.unit);
    l.field = std::max(10.0 * l.unit, std::min({0.36 * height, l.tapeOffset - 5.0 * l.unit, underCenter}));
    return l;
}

double Fade::alphaAt(double atX, double atY) const
{
    const double far =
        kind == Kind::Radial ? std::hypot(atX - x, atY - y) : std::abs(kind == Kind::Vertical ? atY - y : atX - x);
    return std::clamp((outer - far) / (outer - inner), 0.0, 1.0);
}

Rect lineAt(double left, double y, double width, double size)
{
    return Rect{left, y - size / 2.0, left + width, y + size / 2.0};
}

Rect join(const std::optional<Rect>& a, const Rect& b)
{
    if (!a) {
        return b;
    }
    return Rect{std::min(a->left, b.left), std::min(a->top, b.top), std::max(a->right, b.right),
                std::max(a->bottom, b.bottom)};
}

bool near(const Rect& a, const std::optional<Rect>& b, double gap)
{
    return b && (a.left < b->right + gap) && (a.right > b->left - gap) && (a.top < b->bottom + gap) &&
           (a.bottom > b->top - gap);
}

Rect lift(const Rect& plate, std::initializer_list<std::optional<Rect>> below, double gap)
{
    Rect at = plate;
    bool moved = true;
    for (int again = 0; moved && (again < 4); again++) {
        moved = false;
        for (const std::optional<Rect>& b : below) {
            if (!b || !near(at, b, gap)) {
                continue;
            }
            const double bottom = b->top - gap;
            at = Rect{at.left, bottom - (at.bottom - at.top), at.right, bottom};
            moved = true;
        }
    }
    return at;
}

double niceStep(double least)
{
    const double magnitude = std::pow(10.0, std::floor(std::log10(std::max(least, 1e-6))));
    for (const double factor : {1.0, 2.0, 5.0}) {
        if (factor * magnitude >= least) {
            return factor * magnitude;
        }
    }
    return 10.0 * magnitude;
}

TapeSteps tapeSteps(double pxPerUnit, double small, double unit)
{
    const double major = niceStep(2.5 * small / pxPerUnit);
    double parts = 1.0;
    for (const double n : {5.0, 2.0}) {
        if (major / n * pxPerUnit >= 1.5 * unit) {
            parts = n;
            break;
        }
    }
    return TapeSteps{major, major / parts};
}

QList<TapeMark> tapeMarks(double value, double range, TapeSteps steps, bool positive)
{
    QList<TapeMark> marks;
    const double lowest = positive ? std::max(0.0, value - range) : value - range;
    for (double i = std::ceil(lowest / steps.minor); i * steps.minor <= value + range; i++) {
        const double v = i * steps.minor;
        const double of = v / steps.major;
        marks.append({v, std::abs(of - jsRound(of)) < 1e-6});
    }
    return marks;
}

QList<RollingDigit> rollingDigits(double value)
{
    const double magnitude = std::min(std::abs(value), MAX_VALUE);
    const double whole = std::floor(magnitude);
    double turn = std::clamp((magnitude - whole - 0.5) / ROLL + 0.5, 0.0, 1.0);
    if (turn < 0.001) {
        turn = 0.0;
    }
    QList<RollingDigit> out;
    int place = 0;
    qint64 rest = static_cast<qint64>(whole);
    bool nines = true;
    for (;; place++, rest /= 10) {
        const bool beyond = (place > 0) && (rest == 0);
        const int digit = static_cast<int>(rest % 10);
        const double own = nines ? turn : 0.0;
        if (beyond && (own == 0.0)) {
            break;
        }
        if (!beyond && (own < 1.0)) {
            out.append({QChar(u'0' + digit), place, own == 0.0 ? 0.0 : -own});
        }
        if (own != 0.0) {
            out.append({QChar(u'0' + (beyond ? 1 : (digit + 1) % 10)), place, 1.0 - own});
        }
        if (beyond) {
            place++;
            break;
        }
        nines = nines && (digit == 9);
    }
    if (value <= -0.5) {
        out.append({QChar(u'-'), place, 0.0});
    }
    return out;
}

bool targetShown(bool was, double meters, double radius)
{
    if (meters <= std::abs(radius) * 1.25) {
        return false;
    }
    if (meters >= std::abs(radius) * 1.5) {
        return true;
    }
    return was;
}

QString targetLabel(const QString& mode, int wpNumber)
{
    const QString lower = mode.toLower();
    if (lower == QLatin1String("auto")) {
        return wpNumber > 0 ? QStringLiteral("WP %1").arg(wpNumber) : QStringLiteral("WP");
    }
    if (lower == QLatin1String("loiter")) {
        return QStringLiteral("LOITER");
    }
    if (lower == QLatin1String("rtl")) {
        return QStringLiteral("RTL");
    }
    if (lower == QLatin1String("guided")) {
        return QStringLiteral("GUIDED");
    }
    return QStringLiteral("WP");
}

QString formatTime(double seconds)
{
    const qint64 s = static_cast<qint64>(jsRound(std::clamp(seconds, 0.0, 359999.0)));
    const qint64 minutes = s / 60;
    if (minutes >= 60) {
        return QStringLiteral("%1:%2:%3")
            .arg(minutes / 60)
            .arg(minutes % 60, 2, 10, QLatin1Char('0'))
            .arg(s % 60, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(minutes).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString formatDistance(double distance, const QString& unit)
{
    if ((unit == QLatin1String("m")) && (distance >= 1000.0)) {
        return QStringLiteral("%1km").arg(distance / 1000.0, 0, 'f', 1);
    }
    if ((unit == QLatin1String("ft")) && (distance >= 5280.0)) {
        return QStringLiteral("%1mi").arg(distance / 5280.0, 0, 'f', 1);
    }
    return QStringLiteral("%1%2").arg(static_cast<qint64>(roundAway(distance))).arg(unit);
}

QString formatSigned(double value)
{
    QString text = QString::number(value, 'f', 1);
    if (text == QLatin1String("-0.0")) {
        text = QStringLiteral("0.0");
    }
    return text.startsWith(QLatin1Char('-')) ? text : QStringLiteral("+") + text;
}

QString fit(double size, const QString& text, double room, const Measure& measure)
{
    // A room worked out from this text's own width can come out a rounding short of it
    if (measure(size, text, false) <= room + 0.01) {
        return text;
    }
    const QString ellipsis(QChar(0x2026));
    QString kept = text;
    while (!kept.isEmpty()) {
        QString shown = kept;
        while (!shown.isEmpty() && shown.back().isSpace()) {
            shown.chop(1);
        }
        if (measure(size, shown + ellipsis, false) <= room) {
            return shown + ellipsis;
        }
        kept.chop(kept.size() >= 2 && kept.back().isLowSurrogate() ? 2 : 1);
    }
    return QString();
}

MessageFit messageFit(const QString& text, double room, double textSize, double smallSize, const Measure& measure)
{
    const auto wide = [&measure](double size, const QString& s) { return measure(size, s, false) + 1.6 * size; };
    double size = textSize;
    if (wide(size, text) > room) {
        // To the whole pixels that text is drawn in, which a size worked out from the width can round up past
        const double least = 0.8 * smallSize;
        size = std::floor(size * room / wide(size, text));
        while ((size > least) && (wide(size, text) > room)) {
            size--;
        }
        size = std::max(least, size);
    }
    const QString words = fit(size, text, room - 1.6 * size, measure);
    return MessageFit{words, size, wide(size, words)};
}

QList<HeadingMark> headingMarks(double heading)
{
    QList<HeadingMark> marks;
    for (int i = static_cast<int>(std::ceil((heading - HEADING_RANGE) / 5.0)); i * 5 <= heading + HEADING_RANGE; i++) {
        marks.append({((i * 5) % 360 + 360) % 360, i * 5 - heading});
    }
    return marks;
}

HeadingOff headingOff(double bearing, double heading)
{
    const double off = angleDiff(bearing, heading);
    return HeadingOff{off, std::abs(off) <= HEADING_RANGE ? 0 : (off > 0.0 ? 1 : -1)};
}

GroundGrid groundGrid(double height, double ppd, double pitch, double heading, double north, double east,
                      double vehicleHeight)
{
    GroundGrid grid;
    if (!((std::abs(north) <= MAX_VALUE) && (std::abs(east) <= MAX_VALUE))) {
        return grid;
    }
    const double above = std::clamp(std::isnan(vehicleHeight) ? 0.0 : vehicleHeight, 3.0, 50000.0);
    const double level = std::log2(above * 0.8);
    const double spacing = std::exp2(std::floor(level));
    const double reach = 14.0 * above;
    const int count = static_cast<int>(std::ceil(reach / spacing));
    constexpr int SAMPLES = 40;
    // The lines fade in over the first 0.4 of the HUD's height under the horizon
    const double fadeDepth = 0.4 * height;

    struct Point
    {
        double x;
        double y;
        double depth;
    };

    for (const bool northSouth : {true, false}) {
        const double position = northSouth ? east : north;
        const qint64 first = static_cast<qint64>(std::floor(position / spacing));
        for (int k = -count; k <= count; k++) {
            const qint64 index = first + k;
            const double offset = static_cast<double>(index) * spacing - position;
            if (std::abs(offset) > reach) {
                continue;
            }
            const int set = (index % 2 == 0) ? 0 : GRID_STEPS + 1;
            int on = -1;
            std::optional<Point> last;
            for (int i = 0; i <= SAMPLES; i++) {
                // Denser near the vehicle, where the lines sweep fastest
                const double t = 2.0 * i / SAMPLES - 1.0;
                const double along = reach * t * std::abs(t);
                const double toNorth = northSouth ? along : offset;
                const double toEast = northSouth ? offset : along;
                const double relative = angleDiff(qRadiansToDegrees(std::atan2(toEast, toNorth)), heading);
                if (std::abs(relative) >= 100.0) {
                    last.reset();
                    on = -1;
                    continue;
                }
                const double depth = qRadiansToDegrees(std::atan2(above, std::hypot(toNorth, toEast))) * ppd;
                const double x = relative * ppd;
                const double y = pitch * ppd + depth;
                if (last) {
                    const int step =
                        set +
                        std::min(GRID_STEPS,
                                 static_cast<int>(std::floor((last->depth + depth) / 2.0 / fadeDepth * GRID_STEPS)));
                    QPainterPath& path = grid.paths[static_cast<size_t>(step)];
                    if (step != on) {
                        path.moveTo(last->x, last->y);
                    }
                    path.lineTo(x, y);
                    on = step;
                }
                last = Point{x, y, depth};
            }
        }
    }
    grid.odd = 1.0 - (level - std::floor(level));
    return grid;
}

TitanFrame titanFrame(const HudFrame& f)
{
    TitanFrame t;
    t.connected = f.connected;
    t.live = f.connected && (f.linkQuality > 0.0);
    const double speedPer = f.speedPerMeter > 0.0 ? f.speedPerMeter : 1.0;
    const double altitudePer = f.altitudePerMeter > 0.0 ? f.altitudePerMeter : 1.0;
    const double distancePer = f.distancePerMeter > 0.0 ? f.distancePerMeter : 1.0;
    // m/s
    const double over = any(f.groundspeed) / speedPer;
    t.roll = angleDiff(any(f.roll), 0.0);
    t.pitch = std::clamp(any(f.pitch), -90.0, 90.0);
    t.heading = wrap360(any(f.heading));
    t.aoa = std::clamp(any(f.aoa), -90.0, 90.0);
    t.ssa = std::clamp(any(f.ssa), -90.0, 90.0);
    const double airspeed = any(f.airspeed);
    const bool air = airspeed > 0.0;
    // The autopilot's targets are its own only while it flies
    const auto aim = [&f](double value) { return (f.armed && (value != 0.0)) ? known(value) : std::nullopt; };

    if (over > 2.0) {
        t.track = known(f.groundCourse);
    }
    if (over > 1.0) {
        // The rate of a coordinated turn at this bank
        t.turn = std::clamp(
            9.80665 * std::tan(qDegreesToRadians(t.roll)) / over * (180.0 / std::numbers::pi) * TREND_SECONDS,
            -HEADING_RANGE, HEADING_RANGE);
    }
    if (f.armed) {
        t.targetHeading = known(f.navBearing);
    }
    t.speed = TitanFrame::Speed{.value = air ? airspeed : any(f.groundspeed),
                                .air = air,
                                .trend = f.armed ? any(f.airspeedAccel) * TREND_SECONDS : 0.0,
                                .range = 12.0 * speedPer,
                                .target = aim(f.targetSpeed),
                                .low = f.armed && f.lowAirspeed};
    t.groundspeed = any(f.groundspeed);
    t.groundspeedLow = f.armed && f.lowGroundspeed;
    t.altitude = TitanFrame::Altitude{.value = any(f.altitude),
                                      .trend = any(f.climbRate) * altitudePer * TREND_SECONDS,
                                      .range = 15.0 * altitudePer,
                                      .target = aim(f.targetAltitude),
                                      .ground = f.homeSet};
    t.climb = any(f.climbRate) * speedPer;
    t.xtrack = known(f.xtrack);
    if (f.homeSet) {
        t.home = TitanFrame::Home{any(f.distanceToHome), any(f.homeBearing)};
    }
    const std::optional<double> wp = known(f.wpDistance);
    if (!f.atTarget && wp && ((*wp > 0.0) || f.armed)) {
        t.target =
            TitanFrame::Target{.label = targetLabel(f.mode, f.wpNumber),
                               .distance = *wp,
                               .bearing = any(f.wpBearing),
                               .eta = over > 1.0 ? std::optional<double>(*wp / distancePer / over) : std::nullopt};
    }
    t.systems = systemRows(f, t.live);
    for (qsizetype i = 0; i < std::min<qsizetype>(f.batteries.size(), 2); i++) {
        const HudFrame::Battery& b = f.batteries.at(i);
        BatteryRow row;
        row.label = i ? QStringLiteral("BAT2") : QStringLiteral("BAT");
        // What is not measured is sent as -1
        if (b.voltage > 0.0) {
            row.voltage = known(b.voltage);
        }
        if (b.current >= 0.0) {
            row.current = known(b.current);
        }
        if (b.remaining >= 0.0) {
            row.remaining = std::min(b.remaining, 100.0);
        }
        // MAV_BATTERY_CHARGE_STATE: low is a caution; critical, emergency, failed and unhealthy a warning
        row.alert = (b.chargeState >= MAV_BATTERY_CHARGE_STATE_CRITICAL) &&
                            (b.chargeState <= MAV_BATTERY_CHARGE_STATE_UNHEALTHY)
                        ? 2
                    : b.chargeState == MAV_BATTERY_CHARGE_STATE_LOW ? 1
                                                                    : 0;
        t.batteries.append(row);
    }
    if (!f.armed) {
        t.readyToArm = f.prearmOk;
    }
    t.safety = f.safetyActive;
    t.mode = f.mode.isEmpty() ? QStringLiteral("----") : f.mode.toUpper();
    if (!t.live) {
        t.callouts.append(QStringLiteral("LINK LOST"));
    }
    if (f.failsafe) {
        t.callouts.append(QStringLiteral("FAILSAFE"));
    }
    if (!f.message.isEmpty()) {
        // MAV_SEVERITY: an error and what is worse is a warning, a warning a caution
        t.message = TitanFrame::Message{f.message, f.messageSeverity <= 3 ? 2 : f.messageSeverity == 4 ? 1 : 0};
    }
    return t;
}

double waypointRadius(const ParameterLookup& parameter, bool plane, const QString& mode)
{
    const auto p = [&parameter](const QString& name) { return std::abs(parameter(name).value_or(0.0)); };
    const auto has = [&parameter](const QString& name) { return parameter(name).has_value(); };
    const double radius = has(QStringLiteral("WP_RADIUS_M"))    ? p(QStringLiteral("WP_RADIUS_M"))
                          : has(QStringLiteral("WPNAV_RADIUS")) ? p(QStringLiteral("WPNAV_RADIUS")) / 100.0
                                                                : p(QStringLiteral("WP_RADIUS"));
    double loiter = p(QStringLiteral("LOITER_RADIUS"));
    if (loiter == 0.0) {
        loiter = p(QStringLiteral("WP_LOITER_RAD"));
    }
    if (plane) {
        const double rtl = mode.toUpper() == QLatin1String("RTL") ? p(QStringLiteral("RTL_RADIUS")) : 0.0;
        return std::max(radius, rtl != 0.0 ? rtl : loiter);
    }
    return radius != 0.0 ? radius : loiter;
}

}  // namespace HudRules
