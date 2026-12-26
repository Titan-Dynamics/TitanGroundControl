#pragma once

#include "UnitTest.h"

/// The Titan HUD's rules: what shows when, its sizes, and its texts
class HudRulesTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _showsLessOnASmallerHud();
    void _grayAndLostWithoutPackets();
    void _targetsOnlyWhileArmed();
    void _targetGoesOnceAboutThere();
    void _crossTrackAndTurnAlwaysThere();
    void _systemsInTheColorOfHowTheyAre();
    void _messageShrinksThenIsCutShort();
    void _messageIsRaisedOverRows();
    void _tapeStepsAndMarks();
    void _readoutRollsOverAtTheHalf();
    void _textsAsWritten();
    void _gridLiesUnderTheHorizon();
    void _gridIsFixedToTheGround();
    void _gridFadesEveryOtherLine();
    void _waypointRadius();
};
