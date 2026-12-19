# ============================================================================
# Titan Analytics Module
# Anonymous usage statistics in PostHog, as TitanPlanner sends them: the
# screens opened, firmware uploads, timings, errors and each vehicle's
# flights, and the flight summary shown as a vehicle disarms. The C++ types
# register in the app's QML module.
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        FlightInfo.cc
        FlightInfo.h
        FlightRecord.cc
        FlightRecord.h
        FlightSummary.cc
        FlightSummary.h
        FlightTracker.cc
        FlightTracker.h
        TitanAnalytics.cc
        TitanAnalytics.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

qt_add_library(TitanAnalyticsModule STATIC)

qt_add_qml_module(
    TitanAnalyticsModule
    URI QGroundControl.TitanAnalytics
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES FlightSummaryDialog.qml
    NO_PLUGIN
)

target_link_libraries(TitanAnalyticsModule PUBLIC Qt6::Core Qt6::Qml Qt6::Quick)
