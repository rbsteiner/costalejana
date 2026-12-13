# catch_discover_tests() registers every TEST_CASE with CTest.
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)

add_executable(CostalejanaTests
    unit/plugin/ParametersTests.cpp
    unit/plugin/PluginProcessorTests.cpp
    unit/plugin/StateTests.cpp
)

# The tests drive the real processor, so they link the plugin's shared code
# (the static library JUCE builds for the Costalejana target).
target_link_libraries(CostalejanaTests
    PRIVATE
        Costalejana
        Catch2::Catch2WithMain
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# JUCE module headers need the same include paths and JUCE_* definitions the
# plugin compiles with. They are copied from the plugin target instead of
# linking the JUCE modules again, which would compile JUCE a second time.
target_include_directories(CostalejanaTests
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
        $<TARGET_PROPERTY:Costalejana,INCLUDE_DIRECTORIES>)
target_compile_definitions(CostalejanaTests
    PRIVATE $<TARGET_PROPERTY:Costalejana,COMPILE_DEFINITIONS>)

set_target_properties(CostalejanaTests PROPERTIES COMPILE_WARNING_AS_ERROR ON)

catch_discover_tests(CostalejanaTests)
