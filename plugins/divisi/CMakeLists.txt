set(DIVISI_VERSION 0.1.0)
set(DIVISI_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Two targets, for the same reason as MIDI Loop Guard: Logic wants an "aumi" Audio Unit in its MIDI FX slot, and
# VST3 has no MIDI effect type, so there the plug-in is a silent instrument with a MIDI output.
set(DIVISI_COMMON
    VERSION                  ${DIVISI_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Divisi"
    DESCRIPTION              "Divides chords over the sections of an orchestra"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Divs
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(DivisiAU ${DIVISI_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.divisi.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(DivisiAU SOURCES ${DIVISI_SOURCES})
endif()

juce_add_plugin(DivisiVST3 ${DIVISI_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.divisi.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(DivisiVST3 SOURCES ${DIVISI_SOURCES})

add_executable(divisi_tests tests/EngineTests.cpp)
target_include_directories(divisi_tests PRIVATE Source)
add_test(NAME divisi COMMAND divisi_tests)

# Loads the finished plug-ins the way a host does and plays chords through them.
juce_add_console_app(divisi_host_test PRODUCT_NAME divisi_host_test)
target_sources(divisi_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(divisi_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(divisi_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(divisi_host_test DivisiVST3_VST3)
add_test(NAME divisi_vst3_in_host COMMAND divisi_host_test
    "$<TARGET_GENEX_EVAL:DivisiVST3_VST3,$<TARGET_PROPERTY:DivisiVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Tests of saving and of linked copies. With a file name it draws the plug-in window to a PNG.
juce_add_console_app(divisi_processor_tests PRODUCT_NAME divisi_processor_tests)
target_compile_definitions(divisi_processor_tests PRIVATE
    JucePlugin_Name="Divisi" JucePlugin_IsMidiEffect=0)
target_include_directories(divisi_processor_tests PRIVATE Source)
shibui_configure_plugin(divisi_processor_tests SOURCES ${DIVISI_SOURCES} tests/ProcessorTests.cpp)
add_test(NAME divisi_processor COMMAND divisi_processor_tests)
