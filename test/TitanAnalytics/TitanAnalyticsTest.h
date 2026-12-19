#pragma once

#include "UnitTest.h"

class TitanAnalyticsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _aFlightIsCountedAndItsExtremesFound();
    void _nothingSaysWhereTheVehicleIs();
    void _aLinkLostIsCounted();
    void _aFlightEndsWhereTheVehicleWasLastHeard();
    void _aGroundVehicleIsUnderWayRatherThanInTheAir();
    void _aSubReportsItsDepth();
    void _modesAreListedInTheOrderFirstFlown();
    void _statusTextsBecomeAlertsWithoutTheirNumbers();
    void _theWorstOfGpsEkfVibrationAndLink();
    void _theArmedPropertiesAreTheStateAsItArmed();
    void _unknownBatteryReadingsAreLeftOut();
    void _vehiclesAreClassifiedByTheirMavType();
    void _namesReadAsWords();
    void _theFirmwareVersionAndRelease();
    void _theBoardIsNamedWithoutItsSerialNumber();
    void _theVehicleIdMatchesTitanPlannersAndHidesTheSerialNumber();
    void _alertsFromArduPilotsTexts();
    void _timesAreInTheirUnits();
    void _theSummaryReadsInTheDisplaysUnits();
    void _aSummaryAfterAMinuteAnd100Meters();
    void _screensAreNamedByTheirFile();
    void _errorsLoseTheirPathsAddressesAndUser();
    void _sessionIdsAreVersion7Uuids();
    void _batchesArePostHogsFormat();
};
