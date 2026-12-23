# Offline render library (SPEC 4.3): drives the real processor without a host.
add_library(CostalejanaRender STATIC
    Fixtures.cpp
    Metrics.cpp
    Renderer.cpp
    Signals.cpp
)

# Links the plugin's shared code (the static library JUCE builds for the
# Costalejana target). JUCE module headers need the same include paths and
# JUCE_* definitions the plugin compiles with. They are copied from the plugin
# target instead of linking the JUCE modules again, which would compile JUCE a
# second time. Everything is PUBLIC, so the tests get it by linking this
# library.
target_link_libraries(CostalejanaRender PUBLIC Costalejana)
target_include_directories(CostalejanaRender
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src"
        "${PROJECT_SOURCE_DIR}/tools"
        $<TARGET_PROPERTY:Costalejana,INCLUDE_DIRECTORIES>)
target_compile_definitions(CostalejanaRender
    PUBLIC $<TARGET_PROPERTY:Costalejana,COMPILE_DEFINITIONS>)

# Where fixturePath() finds the recorded fixtures (Fixtures.h).
target_compile_definitions(CostalejanaRender
    PRIVATE COSTALEJANA_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures")

set_target_properties(CostalejanaRender PROPERTIES COMPILE_WARNING_AS_ERROR ON)
