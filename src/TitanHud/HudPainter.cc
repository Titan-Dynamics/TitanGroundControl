#include "HudPainter.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <QtCore/QStringList>
#include <QtGui/QFont>
#include <QtGui/QFontMetricsF>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <QtGui/QRadialGradient>
#include <QtGui/QTransform>

using namespace HudRules;

namespace {

// The Titan Dynamics theme's
const QColor OUTLINE(0x26, 0x27, 0x28);
const QColor LOST(0xD3, 0xD3, 0xD3);
const QColor PLATE = QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.157f);
const QColor READOUT = QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.588f);
const QColor TARGET(0xFF, 0x91, 0x1B);
const QColor GOOD(0x2E, 0xD8, 0x5A);
const QColor TREND(0x3D, 0x7B, 0xFF);
const QColor REFERENCE(0xFF, 0x00, 0x00);
const QColor CAUTION(0xFF, 0xA5, 0x00);
const QColor WARNING(0xFF, 0x00, 0x00);
const QColor SKY_TOP(0x4A, 0x90, 0xC9);
const QColor SKY_BOTTOM(0x9D, 0xC4, 0xDB);
const QColor GROUND_TOP(0x8B, 0xA5, 0x1E);
const QColor GROUND_BOTTOM(0x36, 0x42, 0x05);

/// How dark the outline of a line is; a text's is opaque
constexpr double LINE_OUTLINE = 0.75;
/// The rows' labels and other secondary texts
constexpr double DIM = 0.85;
/// Canvas's: a miter join is bevelled once it would reach past four half widths
constexpr double MITER_LIMIT = 4.0;
constexpr qsizetype MAX_CACHED_GLYPHS = 4096;

int pixels(double size)
{
    return std::max(1, static_cast<int>(std::floor(size + 0.5)));
}

QString number(double value)
{
    return QString::number(static_cast<qint64>(roundAway(value)));
}

QFont hudFont(int pixelSize, bool bold)
{
    // TitanPlanner's HUD font, and what has its measures where it isn't there
    QFont font;
    font.setFamilies({QStringLiteral("Arial"), QStringLiteral("Liberation Sans"), QStringLiteral("Arimo"),
                      QStringLiteral("Helvetica")});
    font.setStyleHint(QFont::SansSerif);
    font.setPixelSize(pixelSize);
    font.setWeight(bold ? QFont::Bold : QFont::Normal);
    font.setKerning(false);
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

QColor withAlpha(QColor color, double alpha)
{
    color.setAlphaF(static_cast<float>(std::clamp(color.alphaF() * alpha, 0.0, 1.0)));
    return color;
}

QBrush fadeBrush(const Fade& f, const QColor& color)
{
    const QColor clear = withAlpha(color, 0.0);
    if (f.kind == Fade::Kind::Radial) {
        QRadialGradient gradient(QPointF(f.x, f.y), f.outer);
        gradient.setColorAt(0.0, color);
        gradient.setColorAt(std::clamp(f.inner / f.outer, 0.0, 1.0), color);
        gradient.setColorAt(1.0, clear);
        return gradient;
    }
    const double dx = f.kind == Fade::Kind::Horizontal ? f.outer : 0.0;
    const double dy = f.outer - dx;
    const double edge = std::clamp((f.outer - f.inner) / (2.0 * f.outer), 0.0, 0.5);
    QLinearGradient gradient(QPointF(f.x - dx, f.y - dy), QPointF(f.x + dx, f.y + dy));
    gradient.setColorAt(0.0, clear);
    gradient.setColorAt(edge, color);
    gradient.setColorAt(1.0 - edge, color);
    gradient.setColorAt(1.0, clear);
    return gradient;
}

void line(QPainterPath& path, double x1, double y1, double x2, double y2)
{
    path.moveTo(x1, y1);
    path.lineTo(x2, y2);
}

void circle(QPainterPath& path, double x, double y, double r)
{
    path.addEllipse(QPointF(x, y), r, r);
}

/// A closed shape of points
void shape(QPainterPath& path, std::initializer_list<QPointF> points)
{
    bool first = true;
    for (const QPointF& point : points) {
        if (first) {
            path.moveTo(point);
            first = false;
        } else {
            path.lineTo(point);
        }
    }
    path.closeSubpath();
}

/// Drawn from the center, turned with the horizon
template <typename Draw>
void turned(QPainter& p, const Layout& l, double roll, Draw draw)
{
    p.save();
    p.translate(l.cx, l.cy);
    p.rotate(-roll);
    draw();
    p.restore();
}

}  // namespace

size_t qHash(const HudPainter::GlyphKey& key, size_t seed)
{
    return qHashMulti(seed, key.character, key.pixelSize, key.bold, key.outline, key.color);
}

// ---------------------------------------------------------------------------
// The frame

void HudPainter::paint(QPainter& p, const HudFrame& frame)
{
    if (!std::isfinite(frame.width) || !std::isfinite(frame.height) || (frame.width < 1.0) || (frame.height < 1.0)) {
        return;
    }
    const TitanFrame t = titanFrame(frame);
    _p = &p;
    _l = layout(frame.width, frame.height, frame.symbolScale);
    _taken = Taken{};
    _devicePixelRatio = p.device() ? p.device()->devicePixelRatio() : 1.0;
    const auto live = [&t](const QColor& color) { return t.live ? color : LOST; };
    const QColor symbol = frame.symbolColor.isValid() ? frame.symbolColor : QColor(0xF8, 0xF8, 0xF8);
    _c = Colors{.symbol = live(symbol),
                .target = live(TARGET),
                .good = live(GOOD),
                .trend = live(TREND),
                .reference = live(REFERENCE),
                .caution = CAUTION,
                .warning = WARNING};
    const bool detailed = _l.detail != Detail::Minimal;

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (frame.drawBackground) {
        _background(t, frame);
    }
    _pitchLadder(t);
    _bankScale(t);
    // The corners first: the tapes keep clear of them
    if (t.connected) {
        if (detailed) {
            _systems(t);
        }
        _batteries(t);
        if (detailed) {
            _home(t, frame.distanceUnits);
            _targetAndArming(t, frame.distanceUnits);
        }
    }
    _headingTape(t);
    _speedTape(t, frame.speedUnits);
    _altitudeTape(t, frame.altitudeUnits);
    _nose();
    _flightPath(t);
    if (t.connected) {
        _flightMode(t);
        _alerts(t, blinkOn(frame.clockMs));
    }
    p.restore();
    _p = nullptr;
}

// ---------------------------------------------------------------------------
// Primitives

void HudPainter::_stroke(const QPainterPath& path, const QColor& color, double width, double alpha, const Fade* fade)
{
    QPainter& p = *_p;
    const double lineWidth = width > 0.0 ? width : _l.line;
    const auto brush = [fade](const QColor& of) { return fade ? fadeBrush(*fade, of) : QBrush(of); };
    p.setBrush(Qt::NoBrush);
    p.setOpacity(LINE_OUTLINE * alpha);
    QPen outline(brush(OUTLINE), lineWidth + 2.0 * _l.outline, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(outline);
    p.drawPath(path);
    p.setOpacity(alpha);
    QPen pen(brush(color), lineWidth, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
    pen.setMiterLimit(MITER_LIMIT);
    p.setPen(pen);
    p.drawPath(path);
    p.setOpacity(1.0);
}

void HudPainter::_fill(const QPainterPath& path, const QColor& color, double alpha)
{
    QPainter& p = *_p;
    QPainterPath filled = path;
    filled.setFillRule(Qt::WindingFill);
    p.setBrush(Qt::NoBrush);
    p.setOpacity(LINE_OUTLINE * alpha);
    p.setPen(QPen(OUTLINE, 2.0 * _l.outline, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(filled);
    p.setOpacity(alpha);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawPath(filled);
    p.setBrush(Qt::NoBrush);
    p.setOpacity(1.0);
}

void HudPainter::_plate(const QPainterPath& path, bool readout)
{
    QPainterPath filled = path;
    filled.setFillRule(Qt::WindingFill);
    _p->setPen(Qt::NoPen);
    _p->setBrush(readout ? READOUT : PLATE);
    _p->drawPath(filled);
    _p->setBrush(Qt::NoBrush);
}

void HudPainter::_arrow(double x, double y, double size, double angle, const QColor& color)
{
    const double radians = angle * std::numbers::pi / 180.0;
    const double cos = std::cos(radians);
    const double sin = std::sin(radians);
    const auto at = [&](double dx, double dy) {
        return QPointF(x + (dx * cos - dy * sin) * size, y + (dx * sin + dy * cos) * size);
    };
    QPainterPath path;
    path.moveTo(at(0.0, 0.5));
    path.lineTo(at(0.0, -0.5));
    path.moveTo(at(-0.32, -0.14));
    path.lineTo(at(0.0, -0.5));
    path.lineTo(at(0.32, -0.14));
    _stroke(path, color);
}

double HudPainter::_advance(QChar character, int pixelSize, bool bold)
{
    const GlyphKey key{character.unicode(), pixelSize, bold, false, 0};
    const auto cached = _advances.constFind(key);
    if (cached != _advances.cend()) {
        return *cached;
    }
    if (_advances.size() > MAX_CACHED_GLYPHS) {
        _advances.clear();
    }
    const qreal advance = QFontMetricsF(hudFont(pixelSize, bold)).horizontalAdvance(character);
    _advances.insert(key, advance);
    return advance;
}

double HudPainter::measure(double size, const QString& text, bool bold)
{
    const int pixelSize = pixels(size);
    double width = 0.0;
    for (const QChar character : text) {
        width += _advance(character, pixelSize, bold);
    }
    return width;
}

const HudPainter::Glyph& HudPainter::_glyph(QChar character, int pixelSize, bool bold, bool outline,
                                            const QColor& color)
{
    if ((_devicePixelRatio != _glyphsDevicePixelRatio) || (_glyphs.size() > MAX_CACHED_GLYPHS)) {
        _glyphs.clear();
        _glyphsDevicePixelRatio = _devicePixelRatio;
    }
    const GlyphKey key{character.unicode(), pixelSize, bold, outline, outline ? 0 : color.rgba()};
    const auto cached = _glyphs.constFind(key);
    if (cached != _glyphs.cend()) {
        return *cached;
    }

    Glyph glyph;
    QPainterPath path;
    path.addText(0.0, 0.0, hudFont(pixelSize, bold), QString(character));
    if (!path.isEmpty()) {
        // Canvas's strokeText: a line twice this wide along the glyph's edge, under the fill
        const double halo = outline ? std::max(1.0, 0.065 * pixelSize) : 0.0;
        const QRectF bounds = path.boundingRect().adjusted(-halo - 1.0, -halo - 1.0, halo + 1.0, halo + 1.0);
        const qreal ratio = _devicePixelRatio;
        const QRect area = QRectF(bounds.topLeft() * ratio, bounds.size() * ratio).toAlignedRect();
        glyph.image = QImage(area.size(), QImage::Format_ARGB32_Premultiplied);
        glyph.image.fill(Qt::transparent);
        QPainter painter(&glyph.image);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.translate(-area.topLeft());
        painter.scale(ratio, ratio);
        if (outline) {
            painter.strokePath(path, QPen(OUTLINE, 2.0 * halo, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        } else {
            painter.fillPath(path, color);
        }
        painter.end();
        glyph.image.setDevicePixelRatio(ratio);
        glyph.origin = QPointF(area.left() / ratio, area.top() / ratio);
    }
    return *_glyphs.insert(key, glyph);
}

double HudPainter::_text(double x, double y, double size, const QString& text, const QColor& color, Align align,
                         bool bold, double alpha)
{
    if (text.isEmpty() || (size < 1.0) || (alpha <= 0.0)) {
        return 0.0;
    }
    QPainter& p = *_p;
    const int pixelSize = pixels(size);
    const double width = measure(size, text, bold);
    const double start = align == Align::Center ? x - width / 2.0 : align == Align::Right ? x - width : x;
    const double baseline = y + 0.36 * pixelSize;
    const QTransform device = p.deviceTransform();
    // On whole device pixels where nothing turns the text, so each glyph is copied rather than resampled
    const bool snap = device.type() <= QTransform::TxScale;
    const QTransform toLogical = device.inverted();
    p.setOpacity(std::min(alpha, 1.0));
    // Canvas strokes the whole text and then fills it: every outline, then every glyph
    for (const bool outline : {true, false}) {
        double pen = start;
        for (const QChar character : text) {
            const Glyph& glyph = _glyph(character, pixelSize, bold, outline, color);
            if (!glyph.image.isNull()) {
                QPointF topLeft = QPointF(pen, baseline) + glyph.origin;
                if (snap) {
                    const QPointF pixel = device.map(topLeft);
                    topLeft = toLogical.map(QPointF(std::round(pixel.x()), std::round(pixel.y())));
                }
                p.drawImage(topLeft, glyph.image);
            }
            pen += _advance(character, pixelSize, bold);
        }
    }
    p.setOpacity(1.0);
    return width;
}

void HudPainter::_fadedText(const Fade& fade, double x, double y, const QString& text, Align align)
{
    _text(x, y, _l.small, text, _c.symbol, align, false, fade.alphaAt(x, y));
}

// ---------------------------------------------------------------------------
// The attitude

void HudPainter::_background(const TitanFrame& t, const HudFrame& f)
{
    QPainter& p = *_p;
    const double reach = std::hypot(_l.W, _l.H);
    const double half = reach / 2.0 + 2.0;
    const double y = t.pitch * _l.ppd;
    const double extent = std::max(_l.H, half);
    turned(p, _l, t.roll, [&]() {
        const auto fill = [&](double from, double to, const QColor& a, const QColor& b, double seen, double until) {
            QLinearGradient shade(0.0, from, 0.0, std::max(from + 1.0, to));
            shade.setColorAt(0.0, a);
            shade.setColorAt(1.0, b);
            p.fillRect(QRectF(-half, seen, 2.0 * half, until - seen), shade);
        };
        const double horizon = std::clamp(y, -half, half);
        // The sky reaches under the ground's smoothed edge
        fill(-extent, y, SKY_TOP, SKY_BOTTOM, -half, horizon + 1.0);
        fill(y, extent, GROUND_TOP, GROUND_BOTTOM, horizon, half);

        // The grid on the ground, in the HUD's color, brighter on a large HUD
        const GroundGrid grid =
            groundGrid(_l.H, _l.ppd, t.pitch, t.heading, f.northMeters, f.eastMeters, f.heightMeters);
        const double weight = std::clamp(0.12 * _l.unit, 1.0, 2.0);
        p.setBrush(Qt::NoBrush);
        QPen gridPen(_c.symbol, 1.0, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
        gridPen.setMiterLimit(MITER_LIMIT);
        p.setPen(gridPen);
        for (size_t i = 0; i < grid.paths.size(); i++) {
            if (grid.paths[i].isEmpty()) {
                continue;
            }
            const auto step = static_cast<int>(i % (GRID_STEPS + 1));
            p.setOpacity(0.3 * weight * (step == GRID_STEPS ? 1.0 : (step + 0.5) / GRID_STEPS) *
                         (i > GRID_STEPS ? grid.odd : 1.0));
            p.drawPath(grid.paths[i]);
        }
        p.setOpacity(1.0);

        // A thin band of light along the horizon
        const double band = 2.5 * _l.unit;
        QLinearGradient glow(0.0, y - band, 0.0, y + band);
        glow.setColorAt(0.0, withAlpha(_c.symbol, 0.0));
        glow.setColorAt(0.5, withAlpha(_c.symbol, 0x4d / 255.0));
        glow.setColorAt(1.0, withAlpha(_c.symbol, 0.0));
        p.fillRect(QRectF(-reach, y - band, 2.0 * reach, 2.0 * band), glow);
        p.setOpacity(0.55);
        p.setPen(QPen(_c.symbol, 1.0, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(-reach, y), QPointF(reach, y));
        p.setOpacity(1.0);
    });
}

void HudPainter::_pitchLadder(const TitanFrame& t)
{
    const double u = _l.unit;
    const Fade fade{Fade::Kind::Radial, 0.0, 0.0, 0.68 * _l.field, _l.field};
    const double gap = 4.2 * u;
    const double tick = 0.9 * u;

    struct Label
    {
        double x;
        double y;
        QString text;
        Align align;
    };

    turned(*_p, _l, t.roll, [&]() {
        const auto at = [&](int deg) { return (t.pitch - deg) * _l.ppd; };
        QList<int> seen;
        for (int deg = -90; deg <= 90; deg += 5) {
            if (std::abs(at(deg)) <= _l.field) {
                seen.append(deg);
            }
        }
        if (seen.contains(0)) {
            QPainterPath horizon;
            for (const double s : {-1.0, 1.0}) {
                line(horizon, s * _l.field, at(0), s * gap, at(0));
            }
            _stroke(horizon, _c.symbol, 1.25 * _l.line, 1.0, &fade);
        }
        QList<Label> labels;
        QPainterPath rungs;
        for (const int deg : seen) {
            const double y = at(deg);
            if (deg == 0) {
                continue;
            }
            if (std::abs(deg) == 90) {
                // Zenith and nadir
                const double r = 1.2 * u;
                const double d = (deg > 0 ? 0.35 : 0.7) * r;
                circle(rungs, 0.0, y, r);
                line(rungs, -d, y - d, d, y + d);
                line(rungs, d, y - d, -d, y + d);
                continue;
            }
            for (const double s : {-1.0, 1.0}) {
                if (deg % 10 != 0) {
                    // Short and plain, and only with room for them
                    if (_l.detail != Detail::Full) {
                        continue;
                    }
                    const double length = 2.2 * u;
                    if (deg > 0) {
                        line(rungs, s * gap, y, s * (gap + length), y);
                    } else {
                        line(rungs, s * gap, y, s * (gap + 0.4 * length), y);
                        line(rungs, s * (gap + 0.6 * length), y, s * (gap + length), y);
                    }
                    continue;
                }
                // Climb lines are solid; dive lines are dashed and bent by half their angle, their ends toward the
                // horizon
                const double length = 7.0 * u;
                const double bend = deg < 0 ? (-deg / 2.0) * (std::numbers::pi / 180.0) : 0.0;
                const double toward = deg > 0 ? 1.0 : -1.0;
                const double dx = s * std::cos(bend);
                const double dy = -std::sin(bend);
                const double x = s * gap;
                const double outX = x + dx * length;
                const double outY = y + dy * length;
                if (deg > 0) {
                    line(rungs, x, y, outX, outY);
                } else {
                    const double dash = length / 4.2;
                    for (int i = 0; i < 3; i++) {
                        line(rungs, x + dx * i * 1.6 * dash, y + dy * i * 1.6 * dash, x + dx * (i * 1.6 + 1.0) * dash,
                             y + dy * (i * 1.6 + 1.0) * dash);
                    }
                }
                rungs.lineTo(outX, outY + toward * tick);
                labels.append({outX + dx * 0.8 * u, outY + dy * 0.8 * u + toward * tick * 0.5, QString::number(deg),
                               s < 0.0 ? Align::Right : Align::Left});
            }
        }
        _stroke(rungs, _c.symbol, 0.0, 1.0, &fade);
        if (_l.detail != Detail::Minimal) {
            for (const Label& label : labels) {
                _fadedText(fade, label.x, label.y, label.text, label.align);
            }
        }
    });
}

void HudPainter::_bankScale(const TitanFrame& t)
{
    const double cx = _l.cx;
    const double cy = _l.cy;
    const double u = _l.unit;
    const double r = _l.field;
    // From straight down, toward the right for a positive angle
    const auto along = [](double deg) {
        const double radians = deg * std::numbers::pi / 180.0;
        return QPointF(std::sin(radians), std::cos(radians));
    };
    QPainterPath scale;
    const QPointF start = along(60.0);
    scale.moveTo(cx + start.x() * r, cy + start.y() * r);
    scale.arcTo(QRectF(cx - r, cy - r, 2.0 * r, 2.0 * r), -30.0, -120.0);
    for (const int deg : {-60, -45, -30, -20, -10, 10, 20, 30, 45, 60}) {
        const QPointF a = along(deg);
        const double out = r + ((deg % 30) != 0 ? 0.9 : 1.7) * u;
        line(scale, cx + a.x() * r, cy + a.y() * r, cx + a.x() * out, cy + a.y() * out);
    }
    shape(scale, {QPointF(cx, cy + r + 0.25 * u), QPointF(cx - 0.7 * u, cy + r + 1.5 * u),
                  QPointF(cx + 0.7 * u, cy + r + 1.5 * u)});
    _stroke(scale, _c.symbol);

    // Bigger past 45 degrees
    const QPointF a = along(t.roll);
    const double size = std::abs(t.roll) > 45.0 ? 1.3 : 1.0;
    const double tip = r - 0.25 * u;
    const double back = r - size * 1.7 * u;
    const double across = size * 0.8 * u;
    QPainterPath pointer;
    shape(pointer, {QPointF(cx + a.x() * tip, cy + a.y() * tip),
                    QPointF(cx + a.x() * back + a.y() * across, cy + a.y() * back - a.x() * across),
                    QPointF(cx + a.x() * back - a.y() * across, cy + a.y() * back + a.x() * across)});
    _fill(pointer, _c.reference);
}

void HudPainter::_nose()
{
    // Where the airframe points. It never moves, and is red with a link or without: it is no value
    const double u = _l.unit;
    QPainterPath path;
    path.moveTo(_l.cx - 3.8 * u, _l.cy);
    for (const QPointF& point : {QPointF(-1.9, 0.0), QPointF(-0.95, 1.4), QPointF(0.0, 0.0), QPointF(0.95, 1.4),
                                 QPointF(1.9, 0.0), QPointF(3.8, 0.0)}) {
        path.lineTo(_l.cx + point.x() * u, _l.cy + point.y() * u);
    }
    _stroke(path, REFERENCE, 1.5 * _l.line);
}

void HudPainter::_flightPath(const TitanFrame& t)
{
    // Where it goes through the air: down from the nose by the angle of attack, right by the sideslip, held at the edge
    // of the field and crossed out past it
    const double u = _l.unit;
    const double far = std::hypot(t.ssa, t.aoa) * _l.ppd;
    const double limit = _l.field - 3.0 * u;
    const double held = far > limit ? limit / far : 1.0;
    const double x = _l.cx + t.ssa * _l.ppd * held;
    const double y = _l.cy + t.aoa * _l.ppd * held;
    const double r = 1.5 * u;
    QPainterPath path;
    circle(path, x, y, r);
    line(path, x - 2.0 * r, y, x - r, y);
    line(path, x + r, y, x + 2.0 * r, y);
    line(path, x, y - r, x, y - 2.0 * r);
    if (held != 1.0) {
        const double d = 0.7 * r;
        line(path, x - d, y - d, x + d, y + d);
        line(path, x + d, y - d, x - d, y + d);
    }
    _stroke(path, _c.reference, 1.15 * _l.line);
}

// ---------------------------------------------------------------------------
// The tapes

void HudPainter::_headingTape(const TitanFrame& t)
{
    const double cx = _l.cx;
    const double u = _l.unit;
    const double small = _l.small;
    const double large = _l.large;
    // Clear of the rows in the corners
    double room = std::min(0.27 * _l.W, _l.tapeOffset - 6.0 * u);
    if (_taken.leftHead) {
        room = std::min(room, cx - _taken.leftHead->right - 1.5 * u);
    }
    if (_taken.rightHead) {
        room = std::min(room, _taken.rightHead->left - cx - 1.5 * u);
    }
    const double half = std::max(10.0 * u, room);
    const double px = half / HEADING_RANGE;
    const Fade fade{Fade::Kind::Horizontal, cx, 0.0, 0.7 * half, half};
    const double labelY = _l.margin + 0.5 * small + 0.2 * u;
    const double baseY = labelY + 0.6 * small + 1.5 * u;
    const auto at = [&](double bearing) {
        const HeadingOff off = headingOff(bearing, t.heading);
        return std::pair<double, int>(cx + std::clamp(off.off, -HEADING_RANGE, HEADING_RANGE) * px, off.held);
    };

    // The readout is on the tape's center, over the marks it would hide
    const QString text =
        QStringLiteral("%1").arg(static_cast<qint64>(roundAway(t.heading)) % 360, 3, 10, QLatin1Char('0'));
    const double boxHalf = (measure(large, text) + 1.6 * u) / 2.0;
    const double top = labelY - 0.65 * large;
    const double bottom = top + 1.3 * large;
    const int step = (10.0 * px >= 2.4 * measure(small, QStringLiteral("00"))) ? 10 : 30;
    QList<HeadingMark> marks;
    for (const HeadingMark& mark : headingMarks(t.heading)) {
        if (std::abs(mark.off * px) >= boxHalf + 0.4 * u) {
            marks.append(mark);
        }
    }
    QPainterPath ticks;
    for (const HeadingMark& mark : marks) {
        line(ticks, cx + mark.off * px, baseY, cx + mark.off * px, baseY - ((mark.deg % 10) != 0 ? 0.7 : 1.4) * u);
    }
    _stroke(ticks, _c.symbol, 0.0, 1.0, &fade);
    if (_l.detail != Detail::Minimal) {
        static const QStringList cardinals = {QStringLiteral("N"), QStringLiteral("E"), QStringLiteral("S"),
                                              QStringLiteral("W")};
        for (const HeadingMark& mark : marks) {
            if (((mark.deg % step) != 0) || (std::abs(mark.off * px) <= boxHalf + 0.8 * small)) {
                continue;
            }
            const QString label = (mark.deg % 90) != 0
                                      ? QStringLiteral("%1").arg(mark.deg / 10, 2, 10, QLatin1Char('0'))
                                      : cardinals.at(mark.deg / 90);
            _fadedText(fade, cx + mark.off * px, labelY, label, Align::Center);
        }
    }

    // Where the heading will be at this rate of turn
    if (std::abs(t.turn) * px > boxHalf) {
        const double end = cx + t.turn * px;
        QPainterPath trend;
        line(trend, cx + (t.turn > 0.0 ? 1.0 : -1.0) * boxHalf, baseY, end, baseY);
        line(trend, end, baseY - 0.7 * u, end, baseY + 0.7 * u);
        _stroke(trend, _c.trend, 1.6 * _l.line);
    }
    const double y = baseY + 0.5 * u;
    if (t.track && (headingOff(*t.track, t.heading).held == 0)) {
        const double x = at(*t.track).first;
        QPainterPath track;
        shape(track, {QPointF(x, y), QPointF(x - 0.6 * u, y + u), QPointF(x + 0.6 * u, y + u)});
        _fill(track, _c.symbol);
    }
    if (t.targetHeading) {
        const double x = at(*t.targetHeading).first;
        QPainterPath bug;
        shape(bug, {QPointF(x - 0.4 * u, y), QPointF(x - u, y), QPointF(x - u, y + 1.1 * u),
                    QPointF(x + u, y + 1.1 * u), QPointF(x + u, y), QPointF(x + 0.4 * u, y), QPointF(x, y + 0.55 * u)});
        _fill(bug, _c.target);
    }
    if (t.home && (t.home->distance > 0.0)) {
        // Off the tape it is at its end, with a chevron pointing on round
        const auto [end, held] = at(t.home->bearing);
        const double x = end - held * 0.75 * small;
        const double below = y + 1.8 * u + 0.5 * small;
        const double s = 0.3 * small;
        _text(x, below, small, QStringLiteral("H"), _c.good, Align::Center);
        if (held != 0) {
            QPainterPath chevron;
            chevron.moveTo(end - held * s, below - s);
            chevron.lineTo(end, below);
            chevron.lineTo(end - held * s, below + s);
            _stroke(chevron, _c.good);
        }
    }

    const double caret = 0.7 * u;
    const double tip = std::max(bottom + caret, baseY + 0.3 * u);
    QPainterPath box;
    shape(box,
          {QPointF(cx - boxHalf, top), QPointF(cx + boxHalf, top), QPointF(cx + boxHalf, bottom),
           QPointF(cx + caret, bottom), QPointF(cx, tip), QPointF(cx - caret, bottom), QPointF(cx - boxHalf, bottom)});
    _plate(box);
    _stroke(box, _c.symbol);
    _text(cx, (top + bottom) / 2.0, large, text, _c.symbol, Align::Center);
    if (_l.detail != Detail::Minimal) {
        _crossTrack(t, y + 2.0 * u + small);
    }
}

void HudPainter::_crossTrack(const TitanFrame& t, double top)
{
    // How far off its track: a dot each 20 m, the diamond on the track
    if (!t.xtrack) {
        return;
    }
    const double cx = _l.cx;
    const double u = _l.unit;
    const double y = top + 0.6 * u;
    const double dots = *t.xtrack / 20.0;
    QPainterPath scale;
    for (const int k : {-2, -1, 1, 2}) {
        circle(scale, cx + k * 5.0 * u, y, 0.32 * u);
    }
    line(scale, cx, y - 0.8 * u, cx, y + 0.8 * u);
    _stroke(scale, _c.symbol, 0.0, 0.8);
    const double x = cx + std::clamp(dots, -2.4, 2.4) * 5.0 * u;
    const double d = 0.75 * u;
    QPainterPath diamond;
    shape(diamond, {QPointF(x, y - d), QPointF(x + d, y), QPointF(x, y + d), QPointF(x - d, y)});
    // Hollow past the last dot
    if (std::abs(dots) > 2.4) {
        _stroke(diamond, _c.target);
    } else {
        _fill(diamond, _c.target);
    }
}

void HudPainter::_tape(const Tape& tape)
{
    const double cy = _l.cy;
    const double u = _l.unit;
    const double small = _l.small;
    const double large = _l.large;
    const double out = tape.out;
    const double x = _l.cx + out * _l.tapeOffset;
    const double top = cy - _l.tapeHalf;
    const double bottom = cy + _l.tapeHalf;
    const double px = _l.tapeHalf / tape.range;
    const auto at = [&](double v) { return cy - (v - tape.value) * px; };
    const Fade fade{Fade::Kind::Vertical, x, cy, 0.55 * _l.tapeHalf, _l.tapeHalf};
    const double boxHeight = 1.4 * large;
    const bool full = _l.detail != Detail::Minimal;

    const QList<TapeMark> marks = tapeMarks(tape.value, tape.range, tapeSteps(px, small, u), tape.positive);
    const double end = tape.positive ? std::min(bottom, at(0.0)) : bottom;
    QPainterPath ticks;
    if (end > top) {
        line(ticks, x, top, x, end);
    }
    for (const TapeMark& mark : marks) {
        line(ticks, x, at(mark.value), x + out * (mark.major ? 1.6 : 0.8) * u, at(mark.value));
    }
    _stroke(ticks, _c.symbol, 0.0, 1.0, &fade);
    if (full) {
        for (const TapeMark& mark : marks) {
            if (mark.major && (std::abs(at(mark.value) - cy) > boxHeight / 2.0 + 0.5 * small)) {
                _fadedText(fade, x + out * 2.3 * u, at(mark.value), number(mark.value),
                           out > 0.0 ? Align::Left : Align::Right);
            }
        }
    }

    if (tape.ground && (tape.value - tape.range < 0.0)) {
        const double ground = std::max(top, at(0.0));
        const double width = 1.6 * u;
        const double step = 0.9 * u;
        QPainterPath hatch;
        line(hatch, x, ground, x + out * width, ground);
        for (double y = ground + step; y < bottom + width; y += step) {
            const double from = std::min(y, bottom);
            const double to = std::max(ground, y - width);
            if (from > to) {
                line(hatch, x + out * (y - from), from, x + out * (y - to), to);
            }
        }
        _stroke(hatch, _c.symbol, 0.6 * _l.line, 0.75, &fade);
    }
    if (tape.target) {
        // Held at the tape's end, with its value, when it is off it
        const double y = std::clamp(at(*tape.target), top, bottom);
        QPainterPath bug;
        shape(bug, {QPointF(x - out * 0.35 * u, y), QPointF(x - out * 1.7 * u, y - 0.85 * u),
                    QPointF(x - out * 1.7 * u, y + 0.85 * u)});
        _fill(bug, _c.target);
        if (full && (at(*tape.target) != y)) {
            _text(x - out * 2.3 * u, y, small, number(*tape.target), _c.target, out > 0.0 ? Align::Right : Align::Left);
        }
    }
    // Where the value will be in a few seconds
    const double trendY = std::clamp(at(tape.value + tape.trend), top, bottom);
    if (std::abs(trendY - cy) > boxHeight / 2.0 + 0.5 * u) {
        const double tx = x - out * 0.55 * u;
        const double head = trendY < cy ? 0.7 * u : -0.7 * u;
        QPainterPath trend;
        line(trend, tx, cy, tx, trendY);
        trend.moveTo(tx - 0.45 * u, trendY + head);
        trend.lineTo(tx, trendY);
        trend.lineTo(tx + 0.45 * u, trendY + head);
        _stroke(trend, _c.trend, 1.3 * _l.line);
    }

    // The readout, over the tape's center and pointing at its spine
    const QColor color = tape.alert ? _c.warning : _c.symbol;
    const double advance = measure(large, QStringLiteral("0"));
    const double wide = tape.digits * advance;
    const double neck = x + out * 1.4 * u;
    const double far = neck + out * (wide + 1.4 * u);
    const double h = boxHeight / 2.0;
    QPainterPath box;
    shape(box,
          {QPointF(x + out * 0.3 * u, cy), QPointF(neck, cy - 0.32 * boxHeight), QPointF(neck, cy - h),
           QPointF(far, cy - h), QPointF(far, cy + h), QPointF(neck, cy + h), QPointF(neck, cy + 0.32 * boxHeight)});
    _plate(box, true);
    _stroke(box, color);
    const double right = std::max(neck, far) - 0.7 * u;
    _p->save();
    _p->setClipRect(QRectF(right - wide - 0.3 * u, cy - h + 0.5 * _l.line, wide + 0.3 * u, boxHeight - _l.line));
    // A row is far enough from the next that a resting digit's neighbors stay outside the box
    for (const RollingDigit& digit : rollingDigits(tape.value)) {
        _text(right - (digit.place + 1) * advance, cy + digit.row * 1.2 * large, large, QString(digit.text), color);
    }
    _p->restore();

    if (!full) {
        return;
    }
    // Over the tape, where the rows in its corner leave room
    const double width = measure(small, tape.caption);
    const double captionY = top - 2.2 * u;
    const Rect caption = lineAt(out > 0.0 ? x : x - width, captionY, width, small);
    if (near(caption, out > 0.0 ? _taken.rightHead : _taken.leftHead, 0.5 * u)) {
        return;
    }
    _text(x, captionY, small, tape.caption, _c.symbol, out > 0.0 ? Align::Left : Align::Right, false, DIM);
}

void HudPainter::_foot(int out, const QString& text, const QString& widest, const QColor& color)
{
    // A line under a tape, where the rows in its corner leave room; widest holds what keeps clear of it still
    const double x = _l.cx + out * _l.tapeOffset;
    const double y = _l.cy + _l.tapeHalf + 1.4 * _l.unit;
    const double width = std::max(measure(_l.small, text), measure(_l.small, widest));
    const Rect at = lineAt(out > 0 ? x : x - width, y, width, _l.small);
    if (near(at, out > 0 ? _taken.rightFoot : _taken.leftFoot, 0.5 * _l.unit)) {
        return;
    }
    _text(x, y, _l.small, text, color, out > 0 ? Align::Left : Align::Right);
    if (out > 0) {
        _taken.altitudeFoot = at;
    } else {
        _taken.speedFoot = at;
    }
}

void HudPainter::_speedTape(const TitanFrame& t, const QString& unit)
{
    _tape(Tape{.out = -1,
               .value = t.speed.value,
               .range = t.speed.range,
               .trend = t.speed.trend,
               .target = t.speed.target,
               .ground = false,
               .positive = true,
               .alert = t.speed.low,
               .caption = QStringLiteral("%1 %2").arg(t.speed.air ? QStringLiteral("AS") : QStringLiteral("GS"), unit),
               .digits = 3});
    if (t.speed.air && (_l.detail != Detail::Minimal)) {
        _foot(-1, QStringLiteral("GS %1").arg(number(t.groundspeed)), QStringLiteral("GS 000"),
              t.groundspeedLow ? _c.caution : _c.symbol);
    }
}

void HudPainter::_altitudeTape(const TitanFrame& t, const QString& unit)
{
    _tape(Tape{.out = 1,
               .value = t.altitude.value,
               .range = t.altitude.range,
               .trend = t.altitude.trend,
               .target = t.altitude.target,
               .ground = t.altitude.ground,
               .positive = false,
               .alert = false,
               .caption = QStringLiteral("ALT %1").arg(unit),
               .digits = 4});
    if (_l.detail != Detail::Minimal) {
        _foot(1, QStringLiteral("VS %1").arg(formatSigned(t.climb)), QStringLiteral("VS +00.0"), _c.symbol);
    }
}

// ---------------------------------------------------------------------------
// The corners

namespace {

QColor alertColor(Alert alert, const QColor& well, const QColor& caution, const QColor& warning)
{
    return alert == 2 ? warning : alert == 1 ? caution : well;
}

}  // namespace

void HudPainter::_systems(const TitanFrame& t)
{
    // The link as its bars and quality, the EKF and the vibration in the color of how they are, and a busy processor
    const double u = _l.unit;
    const double size = _l.small;
    const double left = _l.margin;
    double y = left + 0.5 * size + 0.2 * u;
    for (const SystemRow& row : t.systems) {
        const QColor own = alertColor(row.alert, _c.good, _c.caution, _c.warning);
        double x = left;
        if (row.signal) {
            // Three bars, lit past 20, 50 and 80%
            const double quality = *row.signal;
            const double bottom = y + 0.4 * size;
            const auto bars = [&](bool lit) {
                QPainterPath path;
                for (int i = 0; i < 3; i++) {
                    const double past = i == 0 ? 20.0 : i == 1 ? 50.0 : 80.0;
                    const double height = (0.4 + 0.3 * i) * 0.8 * size;
                    if ((quality > past) == lit) {
                        path.addRect(QRectF(left + i * 0.75 * u, bottom - height, 0.45 * u, height));
                    }
                }
                return path;
            };
            _fill(bars(true), own);
            _fill(bars(false), _c.symbol, 0.35);
            x += 1.95 * u + 0.6 * u;
        }
        // The quality in the HUD's own color, as its bars say how it is
        const double width =
            _text(x, y, size, row.text, (row.signal && t.live) ? _c.symbol : own, Align::Left, row.bold);
        const double widest = row.widest.isEmpty() ? 0.0 : measure(size, row.widest);
        _taken.leftHead = join(_taken.leftHead, lineAt(left, y, x - left + std::max(width, widest), size));
        y += 1.8 * size;
    }
}

void HudPainter::_batteries(const TitanFrame& t)
{
    double y = _l.margin + 0.5 * _l.text + 0.2 * _l.unit;
    for (const BatteryRow& battery : t.batteries) {
        if (battery.voltage || battery.remaining) {
            y = _battery(battery, y);
        }
    }
}

double HudPainter::_battery(const BatteryRow& b, double y)
{
    const double u = _l.unit;
    const double text = _l.text;
    const double small = _l.small;
    const double right = _l.W - _l.margin;
    const QColor own = alertColor(b.alert, _c.symbol, _c.caution, _c.warning);
    const auto take = [this](const Rect& r) { _taken.rightHead = join(_taken.rightHead, r); };
    // What keeps clear of the corner goes by each value at its widest, so that it doesn't move as they change
    const QString head = b.remaining ? QStringLiteral("%1%").arg(number(*b.remaining))
                                     : QStringLiteral("%1V").arg(b.voltage.value_or(0.0), 0, 'f', 1);
    const QString widest = b.remaining ? QStringLiteral("100%") : QStringLiteral("00.0V");
    const double width = std::max(measure(text, widest), _text(right, y, text, head, own, Align::Right));
    if (_l.detail == Detail::Minimal) {
        take(lineAt(right - width, y, width, text));
        return y + 1.6 * text;
    }
    const double labelRight = right - width - 0.4 * u;
    const double labelLeft = labelRight - _text(labelRight, y, small, b.label, own, Align::Right, false, DIM);
    take(lineAt(labelLeft, y, right - labelLeft, text));
    y += 0.5 * text + 0.7 * u;
    if (b.remaining) {
        // Ten segments, green while the pack is well
        const double wide = measure(text, QStringLiteral("100%")) + measure(small, b.label + QStringLiteral(" "));
        const double h = 0.75 * u;
        const double gap = 0.3 * u;
        const double w = (wide - 9.0 * gap) / 10.0;
        const int lit = static_cast<int>(roundAway(*b.remaining / 10.0));
        const double top = y;
        const auto segments = [&](int from, int to) {
            QPainterPath path;
            for (int i = from; i < to; i++) {
                path.addRect(QRectF(right - wide + i * (w + gap), top, w, h));
            }
            return path;
        };
        _fill(segments(0, lit), b.alert ? own : _c.good);
        _stroke(segments(lit, 10), own, 0.5 * _l.line, 0.5);
        take(Rect{right - wide, top, right, top + h});
        y += h + 0.6 * u;
    }
    QStringList now;
    QStringList widestDetails;
    if (b.voltage) {
        now.append(QStringLiteral("%1V").arg(*b.voltage, 0, 'f', 1));
        widestDetails.append(QStringLiteral("00.0V"));
    }
    if (b.current && (_l.detail == Detail::Full)) {
        now.append(QStringLiteral("%1A").arg(*b.current, 0, 'f', 1));
        widestDetails.append(QStringLiteral("00.0A"));
    }
    y += 0.5 * small;
    if (!now.isEmpty()) {
        const double w = std::max(measure(small, widestDetails.join(QLatin1Char(' '))),
                                  _text(right, y, small, now.join(QLatin1Char(' ')), own, Align::Right, false, DIM));
        take(lineAt(right - w, y, w, small));
    }
    return y + 0.5 * small + 1.6 * u + 0.5 * text;
}

void HudPainter::_home(const TitanFrame& t, const QString& distanceUnit)
{
    // Home, in the bottom right corner; its arrow as seen from the nose
    if (!t.home || (_l.detail != Detail::Full)) {
        return;
    }
    const double u = _l.unit;
    const double small = _l.small;
    const double arrow = 1.1 * small;
    const double y = _l.H - _l.margin - 0.5 * small;
    const double right = _l.W - _l.margin;
    double x = right - _text(right, y, small, formatDistance(t.home->distance, distanceUnit), _c.symbol, Align::Right);
    if (t.home->distance > 0.0) {
        _arrow(x - 0.5 * u - arrow / 2.0, y, arrow, t.home->bearing - t.heading, _c.good);
        x -= 0.5 * u + arrow;
    }
    x -= 0.6 * u;
    x -= _text(x, y, small, QStringLiteral("H"), _c.symbol, Align::Right, false, DIM);
    _taken.rightFoot = join(_taken.rightFoot, lineAt(x, y, right - x, arrow));
}

void HudPainter::_targetAndArming(const TitanFrame& t, const QString& distanceUnit)
{
    // The bottom left corner, from its foot up: the ETA, where the autopilot is going, whether a disarmed vehicle is
    // ready to arm, and the safety switch. Armed or not is in the toolbar
    const double u = _l.unit;
    const double small = _l.small;
    const double left = _l.margin;
    double y = _l.H - left - 0.5 * small;
    const auto took = [&](double width, double height) {
        _taken.leftFoot = join(_taken.leftFoot, lineAt(left, y, width, height));
    };
    if (t.target) {
        if (t.target->eta) {
            const double x =
                left + _text(left, y, small, QStringLiteral("ETA"), _c.symbol, Align::Left, false, DIM) + 0.6 * u;
            took(x + _text(x, y, small, formatTime(*t.target->eta), _c.symbol) - left, small);
            y -= 1.9 * small;
        }
        const double arrow = 1.1 * small;
        double x = left + _text(left, y, small, t.target->label, _c.symbol, Align::Left, false, DIM) + 0.6 * u;
        if (t.target->distance > 0.0) {
            _arrow(x + arrow / 2.0, y, arrow, t.target->bearing - t.heading, _c.target);
            x += arrow + 0.5 * u;
        }
        took(x + _text(x, y, small, formatDistance(t.target->distance, distanceUnit), _c.symbol) - left, arrow);
        y -= 1.7 * small;
    }
    if (t.readyToArm) {
        const bool ready = *t.readyToArm;
        took(_text(left, y, small, ready ? QStringLiteral("READY TO ARM") : QStringLiteral("NOT READY"),
                   ready ? _c.good : _c.caution, Align::Left, true),
             small);
        y -= 1.7 * small;
    }
    if (t.safety) {
        took(_text(left, y, small, QStringLiteral("SAFETY ON"), _c.caution), small);
    }
}

void HudPainter::_flightMode(const TitanFrame& t)
{
    const double cx = _l.cx;
    const double u = _l.unit;
    const double size = _l.detail == Detail::Minimal ? _l.text : _l.large;
    const double half = measure(size, t.mode, true) / 2.0 + 1.2 * u;
    const double h = 0.72 * size;
    const double y = _l.H - _l.margin - h;
    const double arm = 0.9 * u;
    QPainterPath plate;
    plate.addRect(QRectF(cx - half, y - h, 2.0 * half, 2.0 * h));
    _plate(plate);
    QPainterPath brackets;
    for (const double s : {-1.0, 1.0}) {
        const double x = cx + s * half;
        brackets.moveTo(x - s * arm, y - h);
        brackets.lineTo(x, y - h);
        brackets.lineTo(x, y + h);
        brackets.lineTo(x - s * arm, y + h);
    }
    _stroke(brackets, _c.symbol);
    _text(cx, y, size, t.mode, _c.symbol, Align::Center, true);
}

void HudPainter::_alerts(const TitanFrame& t, bool framed)
{
    // Callouts over the middle, one over the other, their frames flashing; a message over the flight mode
    const double cx = _l.cx;
    const double u = _l.unit;
    const double large = _l.large;
    const double h = 1.6 * large;
    for (qsizetype i = 0; i < t.callouts.size(); i++) {
        const QString& text = t.callouts.at(i);
        const double w = measure(large, text) + 2.0 * large;
        const double y = _l.cy - 0.42 * _l.field - i * (h + 0.8 * u);
        QPainterPath box;
        box.addRect(QRectF(cx - w / 2.0, y - h / 2.0, w, h));
        _plate(box);
        if (framed) {
            _stroke(box, _c.warning);
        }
        _text(cx, y, large, text, _c.warning, Align::Center);
    }
    if (!t.message) {
        return;
    }
    // As wide as it needs up to the HUD's width; raised over the corners' rows and the lines under the tapes where it
    // would cover them
    const Measure measurer = [this](double size, const QString& text, bool bold) { return measure(size, text, bold); };
    const MessageFit fitted = messageFit(t.message->text, _l.W - 2.0 * (_l.margin + u), _l.text, _l.small, measurer);
    const Rect at = lift(
        Rect{cx - fitted.width / 2.0, _l.messageBottom - 1.6 * fitted.size, cx + fitted.width / 2.0, _l.messageBottom},
        {_taken.leftFoot, _taken.rightFoot, _taken.speedFoot, _taken.altitudeFoot}, 0.5 * u);
    QPainterPath plate;
    plate.addRect(QRectF(at.left, at.top, fitted.width, at.bottom - at.top));
    _plate(plate);
    _text(cx, (at.top + at.bottom) / 2.0, fitted.size, fitted.text,
          alertColor(t.message->alert, _c.symbol, _c.caution, _c.warning), Align::Center);
}
