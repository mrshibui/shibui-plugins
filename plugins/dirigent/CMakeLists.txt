set(DIRIGENT_VERSION 0.1.0)
set(DIRIGENT_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# An audio effect that leaves the audio alone. On the stereo output or master there is always one, and unlike a MIDI
# effect it needs no instrument in Logic and no second track in Live.
juce_add_plugin(Dirigent
    VERSION                  ${DIRIGENT_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Dirigent"
    DESCRIPTION              "Draws one arc of tension that the other Shibui plug-ins follow"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Dirg
    BUNDLE_ID                nl.shibui.dirigent
    FORMATS                  AU VST3
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          Fx Tools
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
shibui_configure_plugin(Dirigent SOURCES ${DIRIGENT_SOURCES})
target_link_libraries(Dirigent PRIVATE shibui_conductor)

# Loads finished plug-ins the way a host does, each in a process of its own.
juce_add_console_app(dirigent_host_test PRODUCT_NAME dirigent_host_test)
target_sources(dirigent_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(dirigent_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(dirigent_host_test PRIVATE shibui_conductor juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(dirigent_host_test Dirigent_VST3)
add_test(NAME dirigent_vst3_in_host COMMAND dirigent_host_test
    "$<TARGET_GENEX_EVAL:Dirigent_VST3,$<TARGET_PROPERTY:Dirigent_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Tests of drawing, saving and sharing. With a file name it draws the plug-in window to a PNG.
juce_add_console_app(dirigent_processor_tests PRODUCT_NAME dirigent_processor_tests)
target_compile_definitions(dirigent_processor_tests PRIVATE JucePlugin_Name="Dirigent" JUCE_MODAL_LOOPS_PERMITTED=1)
target_include_directories(dirigent_processor_tests PRIVATE Source)
shibui_configure_plugin(dirigent_processor_tests SOURCES ${DIRIGENT_SOURCES} tests/ProcessorTests.cpp)
target_link_libraries(dirigent_processor_tests PRIVATE shibui_conductor)
add_test(NAME dirigent_processor COMMAND dirigent_processor_tests)
set_tests_properties(dirigent_vst3_in_host dirigent_processor PROPERTIES RESOURCE_LOCK music_stand)
