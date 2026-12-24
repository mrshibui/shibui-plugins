set(JV1080_EDITOR_VERSION 0.1.0)
set(JV1080_EDITOR_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/SyncEngine.cpp
    Source/MidiPorts.mm)

# The plug-in reaches the synth through CoreMIDI, so it is macOS only for now.
if(NOT APPLE)
    return()
endif()

file(GLOB JV1080_EDITOR_WEB CONFIGURE_DEPENDS web/*.html web/*.css web/*.js web/fonts/*.woff2)
juce_add_binary_data(jv1080_editor_web HEADER_NAME WebFiles.h NAMESPACE WebFiles SOURCES ${JV1080_EDITOR_WEB})
set_target_properties(jv1080_editor_web PROPERTIES POSITION_INDEPENDENT_CODE ON)

# One plug-in, two targets, as Total Recall: a MIDI FX for Logic, on the same track as the External Instrument, and an
# audio effect for Ableton Live, where it can follow the External Instrument device. Both pass everything through.
set(JV1080_EDITOR_COMMON
    VERSION                  ${JV1080_EDITOR_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "JV-1080 Editor"
    DESCRIPTION              "Editor for the Roland JV-1080 with automation"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              JvEd
    IS_SYNTH                 FALSE
    NEEDS_WEB_BROWSER        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE)

juce_add_plugin(Jv1080EditorAU ${JV1080_EDITOR_COMMON}
    FORMATS           AU
    BUNDLE_ID         nl.shibui.jv1080-editor.au
    IS_MIDI_EFFECT    TRUE
    NEEDS_MIDI_INPUT  TRUE
    NEEDS_MIDI_OUTPUT TRUE)

juce_add_plugin(Jv1080EditorVST3 ${JV1080_EDITOR_COMMON}
    FORMATS           VST3
    BUNDLE_ID         nl.shibui.jv1080-editor.vst3
    IS_MIDI_EFFECT    FALSE
    NEEDS_MIDI_INPUT  FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES   Fx Tools)

foreach(target Jv1080EditorAU Jv1080EditorVST3)
    shibui_configure_plugin(${target} WEB_WINDOW SOURCES ${JV1080_EDITOR_SOURCES})
    target_link_libraries(${target} PRIVATE jv1080_editor_web "-framework CoreMIDI")
endforeach()

# The sound and its messages, without MIDI ports.
add_executable(jv1080_editor_tests tests/SoundTests.cpp)
target_include_directories(jv1080_editor_tests PRIVATE Source)
add_test(NAME jv1080_editor COMMAND jv1080_editor_tests)

# The engine against a simulated JV-1080 behind virtual MIDI ports.
add_executable(jv1080_editor_engine_tests tests/EngineTests.cpp Source/SyncEngine.cpp Source/MidiPorts.mm)
target_include_directories(jv1080_editor_engine_tests PRIVATE Source)
target_link_libraries(jv1080_editor_engine_tests PRIVATE "-framework CoreMIDI" "-framework Foundation")
add_test(NAME jv1080_editor_engine COMMAND jv1080_editor_engine_tests)

# For a real JV-1080, run by hand; not part of the tests.
add_executable(jv1080_editor_hardware EXCLUDE_FROM_ALL tests/HardwareCheck.cpp Source/SyncEngine.cpp Source/MidiPorts.mm)
target_include_directories(jv1080_editor_hardware PRIVATE Source)
target_link_libraries(jv1080_editor_hardware PRIVATE "-framework CoreMIDI" "-framework Foundation")

# Loads the finished plug-ins the way a host does, with the same simulated synth.
juce_add_console_app(jv1080_editor_host_test PRODUCT_NAME jv1080_editor_host_test)
target_sources(jv1080_editor_host_test PRIVATE tests/HostTest.mm)
target_include_directories(jv1080_editor_host_test PRIVATE Source)
target_compile_definitions(jv1080_editor_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(jv1080_editor_host_test PRIVATE
    juce::juce_audio_utils juce::juce_recommended_config_flags "-framework CoreMIDI" "-framework AVFoundation")
add_dependencies(jv1080_editor_host_test Jv1080EditorVST3_VST3)
add_test(NAME jv1080_editor_vst3_in_host COMMAND jv1080_editor_host_test
    "$<TARGET_GENEX_EVAL:Jv1080EditorVST3_VST3,$<TARGET_PROPERTY:Jv1080EditorVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Uses the real window, off screen, with the same simulated synth. Can also save a picture of it.
juce_add_console_app(jv1080_editor_window_test PRODUCT_NAME jv1080_editor_window_test NEEDS_WEB_BROWSER TRUE)
target_compile_definitions(jv1080_editor_window_test PRIVATE
    JucePlugin_Name="JV-1080 Editor" JucePlugin_VersionString="${JV1080_EDITOR_VERSION}" JucePlugin_IsMidiEffect=1)
target_include_directories(jv1080_editor_window_test PRIVATE Source)
shibui_configure_plugin(jv1080_editor_window_test WEB_WINDOW SOURCES ${JV1080_EDITOR_SOURCES} tests/WindowTest.mm)
target_link_libraries(jv1080_editor_window_test PRIVATE jv1080_editor_web "-framework CoreMIDI")
add_test(NAME jv1080_editor_window COMMAND jv1080_editor_window_test)
