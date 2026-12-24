set(PRO800_EDITOR_VERSION 0.1.0)

# The plug-in reaches the synth through CoreMIDI, so it is macOS only for now.
if(NOT APPLE)
    return()
endif()

# The protocol and the connection to a MIDI port come from Total Recall, hearing the synth's knobs from the Randomizer.
set(PRO800_EDITOR_PORTS ${CMAKE_CURRENT_SOURCE_DIR}/../total-recall/Source)
set(PRO800_EDITOR_KNOBS ${CMAKE_CURRENT_SOURCE_DIR}/../pro800-randomizer/Source)
set(PRO800_EDITOR_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Engine.cpp
    ${PRO800_EDITOR_KNOBS}/KnobListener.cpp
    ${PRO800_EDITOR_PORTS}/MidiPorts.mm)

# One plug-in, two targets: a MIDI FX for Logic, so that it sits on the same track as the External Instrument, and an
# audio effect for Ableton Live, where it can follow the External Instrument device. Both pass everything through.
set(PRO800_EDITOR_COMMON
    VERSION                  ${PRO800_EDITOR_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Pro-800 Editor"
    DESCRIPTION              "Editor for the Behringer PRO-800 with automation"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              P8Ed
    IS_SYNTH                 FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

juce_add_plugin(Pro800EditorAU ${PRO800_EDITOR_COMMON}
    FORMATS           AU
    BUNDLE_ID         nl.shibui.pro800-editor.au
    IS_MIDI_EFFECT    TRUE
    NEEDS_MIDI_INPUT  TRUE
    NEEDS_MIDI_OUTPUT TRUE)

juce_add_plugin(Pro800EditorVST3 ${PRO800_EDITOR_COMMON}
    FORMATS           VST3
    BUNDLE_ID         nl.shibui.pro800-editor.vst3
    IS_MIDI_EFFECT    FALSE
    NEEDS_MIDI_INPUT  FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES   Fx Tools)

foreach(target Pro800EditorAU Pro800EditorVST3)
    shibui_configure_plugin(${target} SOURCES ${PRO800_EDITOR_SOURCES})
    target_include_directories(${target} PRIVATE Source ${PRO800_EDITOR_PORTS} ${PRO800_EDITOR_KNOBS})
    target_link_libraries(${target} PRIVATE "-framework CoreMIDI")
endforeach()

# The sound and the engine against a simulated PRO-800 in memory, without MIDI ports, so that a host that is open on this
# machine does not hear it. Then the window as a PNG, and a tool for a real PRO-800, to run by hand.
foreach(program tests preview hardware)
    set(target pro800_editor_${program})
    juce_add_console_app(${target} PRODUCT_NAME ${target})
    target_compile_definitions(${target} PRIVATE JucePlugin_Name="Pro-800 Editor" JucePlugin_IsMidiEffect=1)
    target_include_directories(${target} PRIVATE Source tests ${PRO800_EDITOR_PORTS} ${PRO800_EDITOR_KNOBS} ${PRO800_EDITOR_PORTS}/../tests)
    target_link_libraries(${target} PRIVATE "-framework CoreMIDI")
endforeach()
shibui_configure_plugin(pro800_editor_tests SOURCES ${PRO800_EDITOR_SOURCES} tests/Tests.cpp)
shibui_configure_plugin(pro800_editor_preview SOURCES ${PRO800_EDITOR_SOURCES} tests/Preview.cpp)
shibui_configure_plugin(pro800_editor_hardware SOURCES ${PRO800_EDITOR_SOURCES} tests/Hardware.cpp)
add_test(NAME pro800_editor COMMAND pro800_editor_tests)

# Loads the finished plug-ins the way a host does. Only this one uses virtual MIDI ports.
juce_add_console_app(pro800_editor_host_test PRODUCT_NAME pro800_editor_host_test)
target_sources(pro800_editor_host_test PRIVATE tests/HostTest.mm)
target_include_directories(pro800_editor_host_test PRIVATE Source tests ${PRO800_EDITOR_PORTS} ${PRO800_EDITOR_PORTS}/../tests)
target_compile_definitions(pro800_editor_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(pro800_editor_host_test PRIVATE
    juce::juce_audio_utils juce::juce_recommended_config_flags "-framework CoreMIDI" "-framework AVFoundation")
add_dependencies(pro800_editor_host_test Pro800EditorVST3_VST3)
add_test(NAME pro800_editor_vst3_in_host COMMAND pro800_editor_host_test
    "$<TARGET_GENEX_EVAL:Pro800EditorVST3_VST3,$<TARGET_PROPERTY:Pro800EditorVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
