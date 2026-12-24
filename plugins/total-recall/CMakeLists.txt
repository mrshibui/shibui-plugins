set(TOTAL_RECALL_VERSION 0.1.1)
set(TOTAL_RECALL_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/RecallEngine.cpp
    Source/MidiPorts.mm)

# The plug-in reaches the synth through CoreMIDI, so it is macOS only for now.
if(NOT APPLE)
    return()
endif()

# One plug-in, two targets: a MIDI FX for Logic, so that it sits on the same track as the External Instrument, and an
# audio effect for Ableton Live, where it can follow the External Instrument device. Both pass everything through.
set(TOTAL_RECALL_COMMON
    VERSION                  ${TOTAL_RECALL_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Total Recall"
    DESCRIPTION              "Keeps the sound of a hardware synth in your project"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              TtRc
    IS_SYNTH                 FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

juce_add_plugin(TotalRecallAU ${TOTAL_RECALL_COMMON}
    FORMATS           AU
    BUNDLE_ID         nl.shibui.total-recall.au
    IS_MIDI_EFFECT    TRUE
    NEEDS_MIDI_INPUT  TRUE
    NEEDS_MIDI_OUTPUT TRUE)

juce_add_plugin(TotalRecallVST3 ${TOTAL_RECALL_COMMON}
    FORMATS           VST3
    BUNDLE_ID         nl.shibui.total-recall.vst3
    IS_MIDI_EFFECT    FALSE
    NEEDS_MIDI_INPUT  FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES   Fx Tools)

foreach(target TotalRecallAU TotalRecallVST3)
    shibui_configure_plugin(${target} SOURCES ${TOTAL_RECALL_SOURCES})
    target_link_libraries(${target} PRIVATE "-framework CoreMIDI")
endforeach()

# Protocol tests against simulated synths, without MIDI ports.
add_executable(total_recall_tests tests/ProtocolTests.cpp)
target_include_directories(total_recall_tests PRIVATE Source)
add_test(NAME total_recall COMMAND total_recall_tests)

add_executable(total_recall_port_tests tests/PortTests.cpp Source/MidiPorts.mm)
target_include_directories(total_recall_port_tests PRIVATE Source)
target_link_libraries(total_recall_port_tests PRIVATE "-framework CoreMIDI" "-framework Foundation")
add_test(NAME total_recall_ports COMMAND total_recall_port_tests)

# The engine when a host loads one state after another. Takes about a minute.
juce_add_console_app(total_recall_engine_tests PRODUCT_NAME total_recall_engine_tests)
target_compile_definitions(total_recall_engine_tests PRIVATE JucePlugin_Name="Total Recall" JucePlugin_IsMidiEffect=1)
target_include_directories(total_recall_engine_tests PRIVATE Source)
shibui_configure_plugin(total_recall_engine_tests SOURCES ${TOTAL_RECALL_SOURCES} tests/EngineTests.cpp)
target_link_libraries(total_recall_engine_tests PRIVATE "-framework CoreMIDI")
add_test(NAME total_recall_engine COMMAND total_recall_engine_tests)

# Loads the finished plug-ins the way a host does, with a simulated synth behind virtual MIDI ports.
juce_add_console_app(total_recall_host_test PRODUCT_NAME total_recall_host_test)
target_sources(total_recall_host_test PRIVATE tests/HostTest.mm)
target_include_directories(total_recall_host_test PRIVATE Source)
target_compile_definitions(total_recall_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(total_recall_host_test PRIVATE
    juce::juce_audio_utils juce::juce_recommended_config_flags "-framework CoreMIDI" "-framework AVFoundation")
add_dependencies(total_recall_host_test TotalRecallVST3_VST3)
add_test(NAME total_recall_vst3_in_host COMMAND total_recall_host_test
    "$<TARGET_GENEX_EVAL:TotalRecallVST3_VST3,$<TARGET_PROPERTY:TotalRecallVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, for the README and the download page.
juce_add_console_app(total_recall_preview PRODUCT_NAME total_recall_preview)
target_compile_definitions(total_recall_preview PRIVATE JucePlugin_Name="Total Recall" JucePlugin_IsMidiEffect=1)
target_include_directories(total_recall_preview PRIVATE Source)
shibui_configure_plugin(total_recall_preview SOURCES ${TOTAL_RECALL_SOURCES} tests/Preview.cpp)
target_link_libraries(total_recall_preview PRIVATE "-framework CoreMIDI")
