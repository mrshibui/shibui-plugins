set(LOOP_GUARD_VERSION 0.1.1)
set(LOOP_GUARD_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# One plug-in, two targets, because the hosts expect different things:
#  - Logic has a real MIDI FX slot, which needs an Audio Unit of type "aumi".
#  - VST3 has no MIDI effect type. Ableton Live only accepts such a plug-in as an instrument
#    whose MIDI output is picked up by another track, so the VST3 is a silent instrument.
set(LOOP_GUARD_COMMON
    VERSION                  ${LOOP_GUARD_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "MIDI Loop Guard"
    DESCRIPTION              "Stops doubled MIDI notes caused by MIDI loops"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              LpGd
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(MidiLoopGuardAU ${LOOP_GUARD_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.midi-loop-guard.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(MidiLoopGuardAU SOURCES ${LOOP_GUARD_SOURCES})
endif()

juce_add_plugin(MidiLoopGuardVST3 ${LOOP_GUARD_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.midi-loop-guard.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(MidiLoopGuardVST3 SOURCES ${LOOP_GUARD_SOURCES})

add_executable(loop_guard_tests ${PROJECT_SOURCE_DIR}/tests/LoopGuardTests.cpp)
target_include_directories(loop_guard_tests PRIVATE Source)
add_test(NAME loop_guard COMMAND loop_guard_tests)

# Loads the finished plug-ins the way a host does and sends doubled notes through them.
juce_add_console_app(loop_guard_host_test PRODUCT_NAME loop_guard_host_test)
target_sources(loop_guard_host_test PRIVATE ${PROJECT_SOURCE_DIR}/tests/HostTest.cpp)
target_compile_definitions(loop_guard_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(loop_guard_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(loop_guard_host_test MidiLoopGuardVST3_VST3)
add_test(NAME loop_guard_vst3_in_host COMMAND loop_guard_host_test
    "$<TARGET_GENEX_EVAL:MidiLoopGuardVST3_VST3,$<TARGET_PROPERTY:MidiLoopGuardVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, for the README and the download page.
juce_add_console_app(loop_guard_preview PRODUCT_NAME loop_guard_preview)
target_compile_definitions(loop_guard_preview PRIVATE
    JucePlugin_Name="MIDI Loop Guard" JucePlugin_IsMidiEffect=1)
target_include_directories(loop_guard_preview PRIVATE Source)
shibui_configure_plugin(loop_guard_preview SOURCES ${LOOP_GUARD_SOURCES} ${PROJECT_SOURCE_DIR}/tests/Preview.cpp)
