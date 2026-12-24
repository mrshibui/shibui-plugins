set(BANDRECORDER_VERSION 0.1.0)
set(BANDRECORDER_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

juce_add_plugin(Bandrecorder
    VERSION                  ${BANDRECORDER_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Bandrecorder"
    DESCRIPTION              "Warm tape saturation and gentle pitch movement for a whole track"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Band
    BUNDLE_ID                nl.shibui.bandrecorder
    FORMATS                  AU VST3
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          Fx Distortion
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
shibui_configure_plugin(Bandrecorder SOURCES ${BANDRECORDER_SOURCES})

# The engine tests run in parts, so that ctest -j can run them side by side.
add_executable(bandrecorder_engine_tests tests/EngineTests.cpp)
target_include_directories(bandrecorder_engine_tests PRIVATE Source)
foreach(part sound transport ending limits)
    add_test(NAME bandrecorder_engine_${part} COMMAND bandrecorder_engine_tests ${part})
endforeach()

# Loads the finished plug-in the way a host does and sends audio through it.
juce_add_console_app(bandrecorder_host_test PRODUCT_NAME bandrecorder_host_test)
target_sources(bandrecorder_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(bandrecorder_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(bandrecorder_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(bandrecorder_host_test Bandrecorder_VST3)
add_test(NAME bandrecorder_vst3_in_host COMMAND bandrecorder_host_test
    "$<TARGET_GENEX_EVAL:Bandrecorder_VST3,$<TARGET_PROPERTY:Bandrecorder_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, or renders a WAV file with every preset.
juce_add_console_app(bandrecorder_preview PRODUCT_NAME bandrecorder_preview)
target_compile_definitions(bandrecorder_preview PRIVATE JucePlugin_Name="Bandrecorder")
target_include_directories(bandrecorder_preview PRIVATE Source)
shibui_configure_plugin(bandrecorder_preview SOURCES ${BANDRECORDER_SOURCES} tests/Preview.cpp)
add_test(NAME bandrecorder_presets COMMAND bandrecorder_preview --presets)
