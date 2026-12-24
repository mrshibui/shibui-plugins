set(ARTICULATION_VERSION 0.1.0)
set(ARTICULATION_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Two targets, for the same reason as MIDI Loop Guard: Logic wants an "aumi" Audio Unit in its MIDI FX slot, and
# VST3 has no MIDI effect type, so there the plug-in is a silent instrument with a MIDI output.
set(ARTICULATION_COMMON
    VERSION                  ${ARTICULATION_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Articulation"
    DESCRIPTION              "Chooses the articulation from the way you play, with keyswitches"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Artc
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(ArticulationAU ${ARTICULATION_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.articulation.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(ArticulationAU SOURCES ${ARTICULATION_SOURCES})
endif()

juce_add_plugin(ArticulationVST3 ${ARTICULATION_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.articulation.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(ArticulationVST3 SOURCES ${ARTICULATION_SOURCES})

add_executable(articulation_tests tests/EngineTests.cpp)
target_include_directories(articulation_tests PRIVATE Source)
add_test(NAME articulation COMMAND articulation_tests)

# Loads the finished plug-ins the way a host does and plays a phrase through them.
juce_add_console_app(articulation_host_test PRODUCT_NAME articulation_host_test)
target_sources(articulation_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(articulation_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(articulation_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(articulation_host_test ArticulationVST3_VST3)
add_test(NAME articulation_vst3_in_host COMMAND articulation_host_test
    "$<TARGET_GENEX_EVAL:ArticulationVST3_VST3,$<TARGET_PROPERTY:ArticulationVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Tests of saving and bypass. With a file name it draws the plug-in window to a PNG.
juce_add_console_app(articulation_processor_tests PRODUCT_NAME articulation_processor_tests)
target_compile_definitions(articulation_processor_tests PRIVATE
    JucePlugin_Name="Articulation" JucePlugin_IsMidiEffect=0)
target_include_directories(articulation_processor_tests PRIVATE Source)
shibui_configure_plugin(articulation_processor_tests SOURCES ${ARTICULATION_SOURCES} tests/ProcessorTests.cpp)
add_test(NAME articulation_processor COMMAND articulation_processor_tests)
