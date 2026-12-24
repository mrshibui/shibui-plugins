set(TAPE_LOOP_VERSION 0.1.0)
set(TAPE_LOOP_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

juce_add_plugin(TapeLoop
    VERSION                  ${TAPE_LOOP_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Tape Loop"
    DESCRIPTION              "A long tape loop that wears out with every repeat"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              TpLp
    BUNDLE_ID                nl.shibui.tape-loop
    FORMATS                  AU VST3
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          Fx Delay
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
shibui_configure_plugin(TapeLoop SOURCES ${TAPE_LOOP_SOURCES})

# The engine tests run in parts, so that ctest -j can run them side by side.
add_executable(tape_engine_tests tests/EngineTests.cpp)
target_include_directories(tape_engine_tests PRIVATE Source)
foreach(part repeats wear ending limits)
    add_test(NAME tape_engine_${part} COMMAND tape_engine_tests ${part})
endforeach()

# Loads the finished plug-in the way a host does and sends audio through it.
juce_add_console_app(tape_loop_host_test PRODUCT_NAME tape_loop_host_test)
target_sources(tape_loop_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(tape_loop_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(tape_loop_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(tape_loop_host_test TapeLoop_VST3)
add_test(NAME tape_loop_vst3_in_host COMMAND tape_loop_host_test
    "$<TARGET_GENEX_EVAL:TapeLoop_VST3,$<TARGET_PROPERTY:TapeLoop_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, or renders a WAV file with every preset.
juce_add_console_app(tape_loop_preview PRODUCT_NAME tape_loop_preview)
target_compile_definitions(tape_loop_preview PRIVATE JucePlugin_Name="Tape Loop")
target_include_directories(tape_loop_preview PRIVATE Source)
shibui_configure_plugin(tape_loop_preview SOURCES ${TAPE_LOOP_SOURCES} tests/Preview.cpp)
add_test(NAME tape_loop_presets COMMAND tape_loop_preview --presets)
