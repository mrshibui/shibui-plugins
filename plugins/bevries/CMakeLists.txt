set(BEVRIES_VERSION 0.1.0)
set(BEVRIES_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

juce_add_plugin(Bevries
    VERSION                  ${BEVRIES_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Bevries"
    DESCRIPTION              "Holds a moment of your sound as an endless cloud"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Bvrs
    BUNDLE_ID                nl.shibui.bevries
    FORMATS                  AU VST3
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          Fx Reverb
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
shibui_configure_plugin(Bevries SOURCES ${BEVRIES_SOURCES})

# The engine tests run in parts, so that ctest -j can run them side by side.
add_executable(bevries_engine_tests tests/EngineTests.cpp)
target_include_directories(bevries_engine_tests PRIVATE Source)
foreach(part hold capture ending limits)
    add_test(NAME bevries_engine_${part} COMMAND bevries_engine_tests ${part})
endforeach()

# Loads the finished plug-in the way a host does and sends audio through it.
juce_add_console_app(bevries_host_test PRODUCT_NAME bevries_host_test)
target_sources(bevries_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(bevries_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(bevries_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(bevries_host_test Bevries_VST3)
add_test(NAME bevries_vst3_in_host COMMAND bevries_host_test
    "$<TARGET_GENEX_EVAL:Bevries_VST3,$<TARGET_PROPERTY:Bevries_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, or renders a WAV file with every preset.
juce_add_console_app(bevries_preview PRODUCT_NAME bevries_preview)
target_compile_definitions(bevries_preview PRIVATE JucePlugin_Name="Bevries")
target_include_directories(bevries_preview PRIVATE Source)
shibui_configure_plugin(bevries_preview SOURCES ${BEVRIES_SOURCES} tests/Preview.cpp)
add_test(NAME bevries_presets COMMAND bevries_preview --presets)
