#include "HudRulesTest.h"

#include <algorithm>
#include <map>

#include <QtCore/QStringList>
#include <QtGui/QPainterPath>

#include "HudRules.h"

using namespace HudRules;

namespace {

HudFrame flying()
{
    HudFrame f;
    f.connected = true;
    f.linkQuality = 100.0;
    f.armed = true;
    f.mode = QStringLiteral("Auto");
    f.homeSet = true;
    f.groundspeed = 12.0;
    f.airspeed = 14.0;
    return f;
}

/// Each character as wide as half its size
double halfWidths(double size, const QString& text, bool)
{
    return std::floor(size + 0.5) * 0.5 * text.size();
}

QList<std::pair<QString, Alert>> rows(const HudFrame& f)
{
    QList<std::pair<QString, Alert>> out;
    for (const SystemRow& row : titanFrame(f).systems) {
        out.append({row.text, row.alert});
    }
    return out;
}

QList<QPointF> gridPoints(const GroundGrid& grid)
{
    QList<QPointF> points;
    for (const QPainterPath& path : grid.paths) {
        for (int i = 0; i < path.elementCount(); i++) {
            points.append(QPointF(path.elementAt(i).x, path.elementAt(i).y));
        }
    }
    return points;
}

GroundGrid grid(double pitch = 0.0, double north = 0.0, double east = 0.0, double height = 100.0)
{
    return groundGrid(540.0, 6.0, pitch, 0.0, north, east, height);
}

ParameterLookup parameters(const std::map<QString, double>& values)
{
    return [values](const QString& name) -> std::optional<double> {
        const auto found = values.find(name);
        return found == values.end() ? std::nullopt : std::optional<double>(found->second);
    };
}

}  // namespace

void HudRulesTest::_showsLessOnASmallerHud()
{
    QCOMPARE(layout(800, 600).detail, Detail::Full);
    QCOMPARE(layout(480, 270).detail, Detail::Compact);
    QCOMPARE(layout(240, 135).detail, Detail::Minimal);
    QCOMPARE_LE(std::abs(layout(800, 600).small - 3.57 * 6.0 * 0.85), 1e-9);
    // Never under what can be read
    const Layout tiny = layout(200, 150);
    QCOMPARE(tiny.text, 7.5);
    QCOMPARE(tiny.small, 7.0);
    QCOMPARE(tiny.large, 9.0);
}

void HudRulesTest::_grayAndLostWithoutPackets()
{
    HudFrame f = flying();
    f.linkQuality = 0.0;
    const TitanFrame lost = titanFrame(f);
    QVERIFY(!lost.live);
    QVERIFY(lost.connected);
    QCOMPARE(lost.callouts, QStringList{QStringLiteral("LINK LOST")});
    QCOMPARE(lost.systems.first().text, QStringLiteral("LOST"));
    QCOMPARE(lost.systems.first().alert, 2);

    f = flying();
    f.failsafe = true;
    QCOMPARE(titanFrame(f).callouts, QStringList{QStringLiteral("FAILSAFE")});
    QVERIFY(titanFrame(flying()).callouts.isEmpty());
}

void HudRulesTest::_targetsOnlyWhileArmed()
{
    HudFrame f = flying();
    f.navBearing = 90.0;
    f.targetSpeed = 15.0;
    f.targetAltitude = 120.0;
    f.wpDistance = 300.0;
    const TitanFrame armed = titanFrame(f);
    QCOMPARE(armed.targetHeading, std::optional<double>(90.0));
    QCOMPARE(armed.speed.target, std::optional<double>(15.0));
    QCOMPARE(armed.altitude.target, std::optional<double>(120.0));
    QVERIFY(armed.target);
    QCOMPARE(armed.target->label, QStringLiteral("WP"));
    QCOMPARE(armed.target->distance, 300.0);
    QCOMPARE(armed.target->eta, std::optional<double>(25.0));

    f.armed = false;
    const TitanFrame down = titanFrame(f);
    QVERIFY(!down.targetHeading && !down.speed.target && !down.altitude.target);
    QCOMPARE(down.readyToArm, std::optional<bool>(false));

    f.armed = true;
    f.atTarget = true;
    QVERIFY(!titanFrame(f).target);

    f.atTarget = false;
    f.wpNumber = 3;
    QStringList labels;
    for (const char* mode : {"Auto", "RTL", "Loiter", "Guided", "FBWA"}) {
        f.mode = QLatin1String(mode);
        labels.append(titanFrame(f).target->label);
    }
    QCOMPARE(labels, (QStringList{QStringLiteral("WP 3"), QStringLiteral("RTL"), QStringLiteral("LOITER"),
                                  QStringLiteral("GUIDED"), QStringLiteral("WP")}));
}

void HudRulesTest::_targetGoesOnceAboutThere()
{
    QVERIFY(targetShown(true, 100, 50));
    QVERIFY(targetShown(true, 63, 50));
    QVERIFY(!targetShown(true, 62, 50));
    QVERIFY(!targetShown(false, 70, 50));
    QVERIFY(targetShown(false, 75, 50));
}

void HudRulesTest::_crossTrackAndTurnAlwaysThere()
{
    HudFrame f = flying();
    f.xtrack = 25.0;
    QCOMPARE(titanFrame(f).xtrack, std::optional<double>(25.0));
    f.roll = 20.0;
    QVERIFY(titanFrame(f).turn > 5.0);
}

void HudRulesTest::_systemsInTheColorOfHowTheyAre()
{
    using Rows = QList<std::pair<QString, Alert>>;
    QCOMPARE(rows(flying()),
             (Rows{{QStringLiteral("100%"), 0}, {QStringLiteral("EKF"), 0}, {QStringLiteral("VIB"), 0}}));
    HudFrame f = flying();
    f.linkQuality = 79.0;
    f.ekfStatus = 0.6;
    f.vibration = 31.0;
    f.load = 93.0;
    QCOMPARE(rows(f), (Rows{{QStringLiteral("79%"), 1},
                            {QStringLiteral("EKF"), 1},
                            {QStringLiteral("VIB"), 1},
                            {QStringLiteral("CPU 93%"), 1}}));
    f = flying();
    f.linkQuality = 49.0;
    f.ekfStatus = 0.81;
    f.vibration = 61.0;
    QCOMPARE(rows(f), (Rows{{QStringLiteral("49%"), 2}, {QStringLiteral("EKF"), 2}, {QStringLiteral("VIB"), 2}}));
}

void HudRulesTest::_messageShrinksThenIsCutShort()
{
    const MessageFit fitted = messageFit(QStringLiteral("Short"), 400, 20, 18, halfWidths);
    QCOMPARE(fitted.text, QStringLiteral("Short"));
    QCOMPARE(fitted.size, 20.0);
    QCOMPARE(fitted.width, 82.0);

    const MessageFit longer = messageFit(QStringLiteral("PreArm: Compass not calibrated"), 280, 20, 18, halfWidths);
    QCOMPARE(longer.text, QStringLiteral("PreArm: Compass not calibrated"));
    QCOMPARE(longer.size, 16.0);
    QVERIFY(longer.width <= 280.0);

    const MessageFit cut =
        messageFit(QStringLiteral("PreArm: Compass not calibrated, and much more besides"), 200, 20, 18, halfWidths);
    QCOMPARE_LE(std::abs(cut.size - 14.4), 1e-9);
    QVERIFY(cut.text.endsWith(QChar(0x2026)));
    QCOMPARE(fit(10, QStringLiteral("ABCDEF"), 20, halfWidths), QStringLiteral("ABC") + QChar(0x2026));
}

void HudRulesTest::_messageIsRaisedOverRows()
{
    const Rect plate{0, 80, 100, 100};
    QCOMPARE(lift(plate, {Rect{90, 95, 200, 110}, std::nullopt}, 5), (Rect{0, 70, 100, 90}));
    QCOMPARE(lift(plate, {Rect{120, 95, 200, 110}}, 5), plate);
}

void HudRulesTest::_tapeStepsAndMarks()
{
    QCOMPARE(tapeSteps(10, 12, 5), (TapeSteps{5, 1}));
    QList<double> values;
    for (const TapeMark& mark : tapeMarks(3, 5, TapeSteps{5, 1}, true)) {
        values.append(mark.value);
    }
    QCOMPARE(values, (QList<double>{0, 1, 2, 3, 4, 5, 6, 7, 8}));
    const QList<TapeMark> below = tapeMarks(-3, 5, TapeSteps{5, 5}, false);
    QCOMPARE(below.size(), 2);
    QCOMPARE(below.at(0).value, -5.0);
    QVERIFY(below.at(0).major && below.at(1).major);
    QCOMPARE(below.at(1).value + 0.0, 0.0);
}

void HudRulesTest::_readoutRollsOverAtTheHalf()
{
    const auto resting = [](double value) {
        QList<RollingDigit> digits = rollingDigits(value);
        digits.removeIf([](const RollingDigit& digit) { return digit.row != 0.0; });
        std::sort(digits.begin(), digits.end(),
                  [](const RollingDigit& a, const RollingDigit& b) { return a.place > b.place; });
        QString text;
        for (const RollingDigit& digit : digits) {
            text += digit.text;
        }
        return text;
    };
    QStringList texts;
    for (const double value : {12.3, 12.7, 0.0, -4.0, 199.4}) {
        texts.append(resting(value));
    }
    QCOMPARE(texts, (QStringList{QStringLiteral("12"), QStringLiteral("13"), QStringLiteral("0"), QStringLiteral("-4"),
                                 QStringLiteral("199")}));

    QStringList rolling;
    for (const RollingDigit& digit : rollingDigits(99.5)) {
        rolling.append(QStringLiteral("%1 %2 %3").arg(digit.text).arg(digit.place).arg(digit.row));
    }
    QCOMPARE(rolling, (QStringList{QStringLiteral("9 0 -0.5"), QStringLiteral("0 0 0.5"), QStringLiteral("9 1 -0.5"),
                                   QStringLiteral("0 1 0.5"), QStringLiteral("1 2 0.5")}));
}

void HudRulesTest::_textsAsWritten()
{
    QCOMPARE(formatTime(65), QStringLiteral("1:05"));
    QCOMPARE(formatTime(3725), QStringLiteral("1:02:05"));
    QCOMPARE(formatSigned(0.04), QStringLiteral("+0.0"));
    QCOMPARE(formatSigned(-0.04), QStringLiteral("+0.0"));
    QCOMPARE(formatSigned(-1.26), QStringLiteral("-1.3"));
    QCOMPARE(formatDistance(999.6, QStringLiteral("m")), QStringLiteral("1000m"));
    QCOMPARE(formatDistance(1234, QStringLiteral("m")), QStringLiteral("1.2km"));
    QCOMPARE(formatDistance(5280, QStringLiteral("ft")), QStringLiteral("1.0mi"));
}

void HudRulesTest::_gridLiesUnderTheHorizon()
{
    const auto lowest = [](const QList<QPointF>& points) {
        return std::min_element(points.begin(), points.end(), [](QPointF a, QPointF b) { return a.y() < b.y(); })->y();
    };
    const QList<QPointF> level = gridPoints(grid());
    const QList<QPointF> up = gridPoints(grid(10.0));
    QVERIFY(lowest(level) > 0.0);
    QCOMPARE_LE(std::abs(lowest(up) - lowest(level) - 10.0 * 6.0), 1e-6);
    // Straight down is 90 degrees under it
    const double deepest =
        std::max_element(level.begin(), level.end(), [](QPointF a, QPointF b) { return a.y() < b.y(); })->y();
    QCOMPARE_LE(std::abs(deepest - 90.0 * 6.0), 0.5);
}

void HudRulesTest::_gridIsFixedToTheGround()
{
    // At 100 m its lines are 64 m apart: the same again one pair of lines on, and other in between
    QCOMPARE(gridPoints(grid(0.0, 128.0)), gridPoints(grid()));
    QVERIFY(gridPoints(grid(0.0, 20.0)) != gridPoints(grid()));
    QVERIFY(gridPoints(grid(0.0, qQNaN(), qQNaN())).isEmpty());
}

void HudRulesTest::_gridFadesEveryOtherLine()
{
    QCOMPARE_LE(std::abs(grid(0.0, 0.0, 0.0, 80.0).odd - 1.0), 1e-9);
    QVERIFY(grid(0.0, 0.0, 0.0, 159.9).odd < 0.01);
}

void HudRulesTest::_waypointRadius()
{
    const ParameterLookup plane = parameters({{QStringLiteral("WP_RADIUS"), 90},
                                              {QStringLiteral("WP_LOITER_RAD"), -120},
                                              {QStringLiteral("RTL_RADIUS"), 200}});
    QCOMPARE(waypointRadius(plane, true, QStringLiteral("Auto")), 120.0);
    QCOMPARE(waypointRadius(plane, true, QStringLiteral("RTL")), 200.0);
    QCOMPARE(waypointRadius(plane, false, QStringLiteral("Auto")), 90.0);
    QCOMPARE(waypointRadius(parameters({{QStringLiteral("WPNAV_RADIUS"), 200}}), false, QStringLiteral("Auto")), 2.0);
    QCOMPARE(waypointRadius(parameters({{QStringLiteral("WP_RADIUS_M"), 3}, {QStringLiteral("WPNAV_RADIUS"), 200}}),
                            false, QStringLiteral("Auto")),
             3.0);
    QCOMPARE(waypointRadius(parameters({{QStringLiteral("LOITER_RADIUS"), 80}}), true, QStringLiteral("Auto")), 80.0);
    QCOMPARE(waypointRadius(parameters({}), false, QStringLiteral("Auto")), 0.0);
}

UT_REGISTER_TEST(HudRulesTest, TestLabel::Unit)
