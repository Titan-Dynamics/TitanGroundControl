#pragma once

#include <optional>

#include <QtCore/QHash>
#include <QtCore/QPointF>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QImage>

#include "HudRules.h"

class QPainter;
class QPainterPath;

/// Paints the Titan HUD: lines and text in the HUD's color, each over a dark
/// outline that holds it against any sky, ground or video, with green, blue, red, amber and the target's orange where
/// they mean something. Holds a glyph cache, so a painter belongs to one painting thread at a time.
class HudPainter
{
public:
    void paint(QPainter& p, const HudFrame& f);

    /// A text's width at a HUD text size, as it is drawn: in whole pixels, without kerning
    double measure(double size, const QString& text, bool bold = false);

private:
    enum class Align
    {
        Left,
        Center,
        Right
    };

    struct Colors
    {
        QColor symbol;
        QColor target;
        QColor good;
        QColor trend;
        QColor reference;  ///< The nose, the bank pointer and the way through the air
        QColor caution;
        QColor warning;
    };

    /// The rows in the corners and the lines at the tapes, as wide as their values can make them: what others keep
    /// clear of
    struct Taken
    {
        std::optional<HudRules::Rect> leftHead;
        std::optional<HudRules::Rect> rightHead;
        std::optional<HudRules::Rect> leftFoot;
        std::optional<HudRules::Rect> rightFoot;
        std::optional<HudRules::Rect> speedFoot;
        std::optional<HudRules::Rect> altitudeFoot;
    };

    struct Tape
    {
        int out = 1;         ///< 1 the right side, -1 the left
        double value = 0.0;
        double range = 1.0;  ///< Shown each side of the value
        double trend = 0.0;
        std::optional<double> target;
        bool ground = false;    ///< Hatched below zero
        bool positive = false;  ///< Nothing below zero
        bool alert = false;
        QString caption;
        int digits = 3;
    };

    struct GlyphKey
    {
        char16_t character = 0;
        int pixelSize = 0;
        bool bold = false;
        bool outline = false;
        QRgb color = 0;

        bool operator==(const GlyphKey&) const = default;
    };

    friend size_t qHash(const GlyphKey& key, size_t seed);

    /// A character's outline or its fill, drawn once and blitted from then on: outlining text every frame is slow
    struct Glyph
    {
        QImage image;    ///< Device pixels; null for blanks
        QPointF origin;  ///< Of the image, from the pen position on the baseline
    };

    void _background(const HudRules::TitanFrame& t, const HudFrame& f);
    void _pitchLadder(const HudRules::TitanFrame& t);
    void _bankScale(const HudRules::TitanFrame& t);
    void _nose();
    void _flightPath(const HudRules::TitanFrame& t);
    void _headingTape(const HudRules::TitanFrame& t);
    void _crossTrack(const HudRules::TitanFrame& t, double top);
    void _tape(const Tape& tape);
    void _foot(int out, const QString& text, const QString& widest, const QColor& color);
    void _speedTape(const HudRules::TitanFrame& t, const QString& unit);
    void _altitudeTape(const HudRules::TitanFrame& t, const QString& unit);
    void _systems(const HudRules::TitanFrame& t);
    void _batteries(const HudRules::TitanFrame& t);
    double _battery(const HudRules::BatteryRow& battery, double y);
    void _home(const HudRules::TitanFrame& t, const QString& distanceUnit);
    void _targetAndArming(const HudRules::TitanFrame& t, const QString& distanceUnit);
    void _flightMode(const HudRules::TitanFrame& t);
    void _alerts(const HudRules::TitanFrame& t, bool framed);

    /// A line over its dark outline
    void _stroke(const QPainterPath& path, const QColor& color, double width = 0.0, double alpha = 1.0,
                 const HudRules::Fade* fade = nullptr);
    void _fill(const QPainterPath& path, const QColor& color, double alpha = 1.0);
    /// The backings under the tapes, the heading and the mode, and the darker ones of the speed and altitude readouts
    void _plate(const QPainterPath& path, bool readout = false);
    /// An arrow about a point, pointing angle degrees clockwise from straight up
    void _arrow(double x, double y, double size, double angle, const QColor& color);
    /// Text with its digits and capitals centered on y; returns its width
    double _text(double x, double y, double size, const QString& text, const QColor& color, Align align = Align::Left,
                 bool bold = false, double alpha = 1.0);
    void _fadedText(const HudRules::Fade& fade, double x, double y, const QString& text, Align align);

    double _advance(QChar character, int pixelSize, bool bold);
    const Glyph& _glyph(QChar character, int pixelSize, bool bold, bool outline, const QColor& color);

    QPainter* _p = nullptr;
    HudRules::Layout _l;
    Colors _c;
    Taken _taken;
    qreal _devicePixelRatio = 1.0;

    QHash<GlyphKey, Glyph> _glyphs;
    QHash<GlyphKey, qreal> _advances;
    qreal _glyphsDevicePixelRatio = 0.0;
};
