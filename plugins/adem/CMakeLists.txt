set(ADEM_VERSION 0.1.0)
set(ADEM_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Two targets, for the same reason as MIDI Loop Guard: Logic wants an "aumi" Audio Unit in its MIDI FX slot, and
# VST3 has no MIDI effect type, so there the plug-in is a silent instrument with a MIDI output.
set(ADEM_COMMON
    VERSION                  ${ADEM_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Adem"
    DESCRIPTION              "Draws swelling dynamics under your notes with CC 1 and CC 11"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Adem
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(AdemAU ${ADEM_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.adem.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(AdemAU SOURCES ${ADEM_SOURCES})
    target_link_libraries(AdemAU PRIVATE shibui_conductor)
endif()

juce_add_plugin(AdemVST3 ${ADEM_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.adem.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(AdemVST3 SOURCES ${ADEM_SOURCES})
target_link_libraries(AdemVST3 PRIVATE shibui_conductor)

add_executable(adem_tests tests/EngineTests.cpp)
target_include_directories(adem_tests PRIVATE Source)
target_link_libraries(adem_tests PRIVATE shibui_conductor)
add_test(NAME adem COMMAND adem_tests)

# Loads the finished plug-ins the way a host does and plays notes through them.
juce_add_console_app(adem_host_test PRODUCT_NAME adem_host_test)
target_sources(adem_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(adem_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(adem_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(adem_host_test AdemVST3_VST3)
add_test(NAME adem_vst3_in_host COMMAND adem_host_test
    "$<TARGET_GENEX_EVAL:AdemVST3_VST3,$<TARGET_PROPERTY:AdemVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Tests of saving and presets. With a file name it draws the plug-in window to a PNG.
juce_add_console_app(adem_processor_tests PRODUCT_NAME adem_processor_tests)
target_compile_definitions(adem_processor_tests PRIVATE
    JucePlugin_Name="Adem" JucePlugin_IsMidiEffect=0)
target_include_directories(adem_processor_tests PRIVATE Source)
shibui_configure_plugin(adem_processor_tests SOURCES ${ADEM_SOURCES} tests/ProcessorTests.cpp)
target_link_libraries(adem_processor_tests PRIVATE shibui_conductor)
add_test(NAME adem_processor COMMAND adem_processor_tests)
