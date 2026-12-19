# ============================================================================
# Titan Analytics Unit Tests
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME} PRIVATE TitanAnalyticsTest.cc TitanAnalyticsTest.h)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(TitanAnalyticsTest LABELS Unit)
