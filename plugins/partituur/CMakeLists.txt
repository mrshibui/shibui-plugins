set(PARTITUUR_VERSION 0.1.0)
set(PARTITUUR_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Two targets, for the same reason as MIDI Loop Guard: Logic wants an "aumi" Audio Unit in its MIDI FX slot, and
# VST3 has no MIDI effect type, so there the plug-in is a silent instrument with a MIDI output.
set(PARTITUUR_COMMON
    VERSION                  ${PARTITUUR_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Partituur"
    DESCRIPTION              "Writes what you play as sheet music (MusicXML)"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Part
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(PartituurAU ${PARTITUUR_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.partituur.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(PartituurAU SOURCES ${PARTITUUR_SOURCES})
endif()

juce_add_plugin(PartituurVST3 ${PARTITUUR_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.partituur.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(PartituurVST3 SOURCES ${PARTITUUR_SOURCES})

add_executable(partituur_tests tests/EngineTests.cpp)
target_include_directories(partituur_tests PRIVATE Source)
add_test(NAME partituur COMMAND partituur_tests)

# Loads the finished plug-ins the way a host does and plays music through them.
juce_add_console_app(partituur_host_test PRODUCT_NAME partituur_host_test)
target_sources(partituur_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(partituur_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(partituur_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(partituur_host_test PartituurVST3_VST3)
add_test(NAME partituur_vst3_in_host COMMAND partituur_host_test
    "$<TARGET_GENEX_EVAL:PartituurVST3_VST3,$<TARGET_PROPERTY:PartituurVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Tests of recording from a host, saving and linked copies. With a file name it draws the plug-in window to a PNG.
juce_add_console_app(partituur_processor_tests PRODUCT_NAME partituur_processor_tests)
target_compile_definitions(partituur_processor_tests PRIVATE
    JucePlugin_Name="Partituur" JucePlugin_IsMidiEffect=0)
target_include_directories(partituur_processor_tests PRIVATE Source)
shibui_configure_plugin(partituur_processor_tests SOURCES ${PARTITUUR_SOURCES} tests/ProcessorTests.cpp)
add_test(NAME partituur_processor COMMAND partituur_processor_tests)
