set(TUNE_CHECKER_VERSION 0.1.0)

# The voice check reaches the synth through CoreMIDI, so the plug-in is macOS only for now.
if(NOT APPLE)
    return()
endif()

set(TUNE_CHECKER_PORTS ${CMAKE_CURRENT_SOURCE_DIR}/../total-recall/Source)   # the connection to a MIDI port
set(TUNE_CHECKER_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Engine.cpp
    ${TUNE_CHECKER_PORTS}/MidiPorts.mm)

juce_add_plugin(TuneChecker
    VERSION                  ${TUNE_CHECKER_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Tune Checker"
    DESCRIPTION              "Shows whether an analogue synth is still in tune"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              TnCk
    BUNDLE_ID                nl.shibui.tune-checker
    FORMATS                  AU VST3
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          Fx Analyzer
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
shibui_configure_plugin(TuneChecker SOURCES ${TUNE_CHECKER_SOURCES})
target_include_directories(TuneChecker PRIVATE Source ${TUNE_CHECKER_PORTS})
target_link_libraries(TuneChecker PRIVATE "-framework CoreMIDI")

add_executable(tune_checker_pitch_tests tests/PitchTests.cpp)
target_include_directories(tune_checker_pitch_tests PRIVATE Source)
add_test(NAME tune_checker_pitch COMMAND tune_checker_pitch_tests)

# The whole plug-in with a simulated synth in memory, without MIDI ports. The other one draws the window to a PNG.
foreach(program tests preview)
    set(target tune_checker_${program})
    juce_add_console_app(${target} PRODUCT_NAME ${target})
    target_compile_definitions(${target} PRIVATE JucePlugin_Name="Tune Checker")
    target_include_directories(${target} PRIVATE Source tests ${TUNE_CHECKER_PORTS})
    target_link_libraries(${target} PRIVATE "-framework CoreMIDI")
endforeach()
shibui_configure_plugin(tune_checker_tests SOURCES ${TUNE_CHECKER_SOURCES} tests/Tests.cpp)
shibui_configure_plugin(tune_checker_preview SOURCES ${TUNE_CHECKER_SOURCES} tests/Preview.cpp)
foreach(part cycle first-free other)
    add_test(NAME tune_checker_${part} COMMAND tune_checker_tests ${part})
endforeach()

# Loads the finished plug-in the way a host does.
juce_add_console_app(tune_checker_host_test PRODUCT_NAME tune_checker_host_test)
target_sources(tune_checker_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(tune_checker_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(tune_checker_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(tune_checker_host_test TuneChecker_VST3)
add_test(NAME tune_checker_vst3_in_host COMMAND tune_checker_host_test
    "$<TARGET_GENEX_EVAL:TuneChecker_VST3,$<TARGET_PROPERTY:TuneChecker_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
