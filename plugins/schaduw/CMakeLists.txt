set(SCHADUW_VERSION 0.1.0)
set(SCHADUW_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# One plug-in, two targets, because the hosts expect different things:
#  - Logic has a real MIDI FX slot, which needs an Audio Unit of type "aumi".
#  - VST3 has no MIDI effect type. Ableton Live only accepts such a plug-in as an instrument
#    whose MIDI output is picked up by another track, so the VST3 is a silent instrument.
set(SCHADUW_COMMON
    VERSION                  ${SCHADUW_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Schaduw"
    DESCRIPTION              "Lays a second instrument softly under your melody"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Schd
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(SchaduwAU ${SCHADUW_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.schaduw.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(SchaduwAU SOURCES ${SCHADUW_SOURCES})
endif()

juce_add_plugin(SchaduwVST3 ${SCHADUW_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.schaduw.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(SchaduwVST3 SOURCES ${SCHADUW_SOURCES})

add_executable(schaduw_tests tests/EngineTests.cpp)
target_include_directories(schaduw_tests PRIVATE Source)
add_test(NAME schaduw COMMAND schaduw_tests)

# Loads the finished plug-ins the way a host does and checks the notes.
juce_add_console_app(schaduw_host_test PRODUCT_NAME schaduw_host_test)
target_sources(schaduw_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(schaduw_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(schaduw_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(schaduw_host_test SchaduwVST3_VST3)
add_test(NAME schaduw_vst3_in_host COMMAND schaduw_host_test
    "$<TARGET_GENEX_EVAL:SchaduwVST3_VST3,$<TARGET_PROPERTY:SchaduwVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, for the README and the download page.
juce_add_console_app(schaduw_preview PRODUCT_NAME schaduw_preview)
target_compile_definitions(schaduw_preview PRIVATE
    JucePlugin_Name="Schaduw" JucePlugin_IsMidiEffect=1)
target_include_directories(schaduw_preview PRIVATE Source)
shibui_configure_plugin(schaduw_preview SOURCES ${SCHADUW_SOURCES} tests/Preview.cpp)

# Tests of the settings, presets and saving.
juce_add_console_app(schaduw_processor_tests PRODUCT_NAME schaduw_processor_tests)
target_compile_definitions(schaduw_processor_tests PRIVATE
    JucePlugin_Name="Schaduw" JucePlugin_IsMidiEffect=0)
target_include_directories(schaduw_processor_tests PRIVATE Source)
shibui_configure_plugin(schaduw_processor_tests SOURCES ${SCHADUW_SOURCES} tests/ProcessorTests.cpp)
add_test(NAME schaduw_processor COMMAND schaduw_processor_tests)
