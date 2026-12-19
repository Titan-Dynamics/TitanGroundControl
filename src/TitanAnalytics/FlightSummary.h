#pragma once

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QString>

#include "FlightInfo.h"

/// A flight's summary for the user, as TitanPlanner shows it after a flight of a minute and 100 m: its times,
/// distances, height or depth, speeds, battery, modes and alerts, in the display's units, from FlightRecord::summary.
class FlightSummary
{
    Q_DECLARE_TR_FUNCTIONS(FlightSummary)

public:
    /// The display's units: what a meter of distance or altitude and a m/s of speed are in them, and their names
    struct Units
    {
        double distance = 1;
        double altitude = 1;
        double speed = 1;
        QString distanceName = QStringLiteral("m");
        QString altitudeName = QStringLiteral("m");
        QString speedName = QStringLiteral("m/s");
    };

    /// "Distance" and "3.77 km"
    struct Line
    {
        QString label;
        QString value;
    };

    /// "Flight Summary", "Drive Summary" or "Dive Summary"
    static QString title(VehicleKind kind);

    /// Whether a flight is worth a summary: armed a minute or more, and 100 m or farther
    static bool worthShowing(const QJsonObject& summary);

    /// The summary's lines; what wasn't measured is left out
    static QList<Line> lines(const QJsonObject& summary, VehicleKind kind, const Units& units);

    /// "battery failsafe", "GPS glitch": an alert's name for the user
    static QString alertName(const QString& alert);
};
