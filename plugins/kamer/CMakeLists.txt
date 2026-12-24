set(KAMER_VERSION 0.1.0)
set(KAMER_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

juce_add_plugin(Kamer
    VERSION                  ${KAMER_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Kamer"
    DESCRIPTION              "Puts a dry sound in an old room or plays it through an old loudspeaker"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Kamr
    BUNDLE_ID                nl.shibui.kamer
    FORMATS                  AU VST3
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          Fx Reverb
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
shibui_configure_plugin(Kamer SOURCES ${KAMER_SOURCES})

# The engine tests run in parts, so that ctest -j can run them side by side.
add_executable(kamer_engine_tests tests/EngineTests.cpp)
target_include_directories(kamer_engine_tests PRIVATE Source)
foreach(part decay ending sound limits)
    add_test(NAME kamer_engine_${part} COMMAND kamer_engine_tests ${part})
endforeach()

# Loads the finished plug-in the way a host does and sends audio through it.
juce_add_console_app(kamer_host_test PRODUCT_NAME kamer_host_test)
target_sources(kamer_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(kamer_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(kamer_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(kamer_host_test Kamer_VST3)
add_test(NAME kamer_vst3_in_host COMMAND kamer_host_test
    "$<TARGET_GENEX_EVAL:Kamer_VST3,$<TARGET_PROPERTY:Kamer_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, or renders a WAV file with every preset.
juce_add_console_app(kamer_preview PRODUCT_NAME kamer_preview)
target_compile_definitions(kamer_preview PRIVATE JucePlugin_Name="Kamer")
target_include_directories(kamer_preview PRIVATE Source)
shibui_configure_plugin(kamer_preview SOURCES ${KAMER_SOURCES} tests/Preview.cpp)
add_test(NAME kamer_presets COMMAND kamer_preview --presets)
