# ============================================================================
# Titan Analytics Module
# Anonymous usage statistics in PostHog, as TitanPlanner sends them: the
# screens opened, firmware uploads, timings, errors and each vehicle's
# flights. The C++ type registers in the app's QML module.
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        FlightInfo.cc
        FlightInfo.h
        FlightRecord.cc
        FlightRecord.h
        FlightTracker.cc
        FlightTracker.h
        TitanAnalytics.cc
        TitanAnalytics.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
