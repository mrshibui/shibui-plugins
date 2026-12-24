set(KRINGLOOP_VERSION 0.1.1)
set(KRINGLOOP_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/RingView.cpp
    Source/PatternFile.cpp)

# One plug-in, two targets, because the hosts expect different things:
#  - Logic has a real MIDI FX slot, which needs an Audio Unit of type "aumi".
#  - VST3 has no MIDI effect type. Ableton Live only accepts such a plug-in as an instrument
#    whose MIDI output is picked up by another track, so the VST3 is a silent instrument.
set(KRINGLOOP_COMMON
    VERSION                  ${KRINGLOOP_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Kringloop"
    DESCRIPTION              "Polyrhythmic step sequencer with four rings"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              KrLp
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(KringloopAU ${KRINGLOOP_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.kringloop.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(KringloopAU SOURCES ${KRINGLOOP_SOURCES})
endif()

juce_add_plugin(KringloopVST3 ${KRINGLOOP_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.kringloop.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(KringloopVST3 SOURCES ${KRINGLOOP_SOURCES})

add_executable(kringloop_tests tests/SequencerTests.cpp)
target_include_directories(kringloop_tests PRIVATE Source)
add_test(NAME kringloop COMMAND kringloop_tests)

# Loads the finished plug-ins the way a host does and checks the notes.
juce_add_console_app(kringloop_host_test PRODUCT_NAME kringloop_host_test)
target_sources(kringloop_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(kringloop_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(kringloop_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(kringloop_host_test KringloopVST3_VST3)
add_test(NAME kringloop_vst3_in_host COMMAND kringloop_host_test
    "$<TARGET_GENEX_EVAL:KringloopVST3_VST3,$<TARGET_PROPERTY:KringloopVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, for the README and the download page.
juce_add_console_app(kringloop_preview PRODUCT_NAME kringloop_preview)
target_compile_definitions(kringloop_preview PRIVATE
    JucePlugin_Name="Kringloop" JucePlugin_IsMidiEffect=1)
target_include_directories(kringloop_preview PRIVATE Source)
shibui_configure_plugin(kringloop_preview SOURCES ${KRINGLOOP_SOURCES} tests/Preview.cpp)

# Tests of the pattern files, saving, undo and linked copies.
juce_add_console_app(kringloop_processor_tests PRODUCT_NAME kringloop_processor_tests)
target_compile_definitions(kringloop_processor_tests PRIVATE
    JucePlugin_Name="Kringloop" JucePlugin_IsMidiEffect=0)
target_include_directories(kringloop_processor_tests PRIVATE Source)
shibui_configure_plugin(kringloop_processor_tests SOURCES ${KRINGLOOP_SOURCES} tests/ProcessorTests.cpp)
add_test(NAME kringloop_processor COMMAND kringloop_processor_tests)
