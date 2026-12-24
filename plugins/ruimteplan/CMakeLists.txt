set(RUIMTEPLAN_VERSION 0.1.0)
set(RUIMTEPLAN_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

juce_add_plugin(Ruimteplan
    VERSION                  ${RUIMTEPLAN_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Ruimteplan"
    DESCRIPTION              "Gives every section of the orchestra its own place on the stage"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Rmpl
    BUNDLE_ID                nl.shibui.ruimteplan
    FORMATS                  AU VST3
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          Fx Spatial
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
shibui_configure_plugin(Ruimteplan SOURCES ${RUIMTEPLAN_SOURCES})

# The engine tests run in parts, so that ctest -j can run them side by side.
add_executable(ruimteplan_engine_tests tests/EngineTests.cpp)
target_include_directories(ruimteplan_engine_tests PRIVATE Source)
foreach(part place recorded hall limits)
    add_test(NAME ruimteplan_engine_${part} COMMAND ruimteplan_engine_tests ${part})
endforeach()

# Loads the finished plug-in the way a host does and sends audio through it.
juce_add_console_app(ruimteplan_host_test PRODUCT_NAME ruimteplan_host_test)
target_sources(ruimteplan_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(ruimteplan_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ruimteplan_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(ruimteplan_host_test Ruimteplan_VST3)
add_test(NAME ruimteplan_vst3_in_host COMMAND ruimteplan_host_test
    "$<TARGET_GENEX_EVAL:Ruimteplan_VST3,$<TARGET_PROPERTY:Ruimteplan_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, checks linked copies, or plays WAV files from their seats.
juce_add_console_app(ruimteplan_preview PRODUCT_NAME ruimteplan_preview)
target_compile_definitions(ruimteplan_preview PRIVATE JucePlugin_Name="Ruimteplan")
target_include_directories(ruimteplan_preview PRIVATE Source)
shibui_configure_plugin(ruimteplan_preview SOURCES ${RUIMTEPLAN_SOURCES} tests/Preview.cpp)
add_test(NAME ruimteplan_linked COMMAND ruimteplan_preview --linked)
