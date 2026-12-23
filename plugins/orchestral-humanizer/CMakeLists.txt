set(HUMANIZER_VERSION 0.1.0)
set(HUMANIZER_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Two targets, for the same reason as MIDI Loop Guard: Logic wants an "aumi" Audio Unit in its MIDI FX slot, and
# VST3 has no MIDI effect type, so there the plug-in is a silent instrument with a MIDI output.
set(HUMANIZER_COMMON
    VERSION                  ${HUMANIZER_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Orchestral Humanizer"
    DESCRIPTION              "Lets the timing and dynamics of orchestral MIDI parts breathe"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              OrHu
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(OrchestralHumanizerAU ${HUMANIZER_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.orchestral-humanizer.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(OrchestralHumanizerAU SOURCES ${HUMANIZER_SOURCES})
    target_link_libraries(OrchestralHumanizerAU PRIVATE shibui_conductor)
endif()

juce_add_plugin(OrchestralHumanizerVST3 ${HUMANIZER_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.orchestral-humanizer.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(OrchestralHumanizerVST3 SOURCES ${HUMANIZER_SOURCES})
target_link_libraries(OrchestralHumanizerVST3 PRIVATE shibui_conductor)

add_executable(humanizer_tests ${PROJECT_SOURCE_DIR}/tests/HumanizerTests.cpp)
target_include_directories(humanizer_tests PRIVATE Source)
target_link_libraries(humanizer_tests PRIVATE shibui_conductor)
add_test(NAME humanizer COMMAND humanizer_tests)

# Loads the finished plug-ins the way a host does and plays notes through them.
juce_add_console_app(humanizer_host_test PRODUCT_NAME humanizer_host_test)
target_sources(humanizer_host_test PRIVATE ${PROJECT_SOURCE_DIR}/tests/HumanizerHostTest.cpp)
target_compile_definitions(humanizer_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(humanizer_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(humanizer_host_test OrchestralHumanizerVST3_VST3)
add_test(NAME humanizer_vst3_in_host COMMAND humanizer_host_test
    "$<TARGET_GENEX_EVAL:OrchestralHumanizerVST3_VST3,$<TARGET_PROPERTY:OrchestralHumanizerVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, for the README and the download page.
juce_add_console_app(humanizer_preview PRODUCT_NAME humanizer_preview)
target_compile_definitions(humanizer_preview PRIVATE
    JucePlugin_Name="Orchestral Humanizer" JucePlugin_IsMidiEffect=1 JUCE_MODAL_LOOPS_PERMITTED=1)
target_include_directories(humanizer_preview PRIVATE Source)
shibui_configure_plugin(humanizer_preview SOURCES ${HUMANIZER_SOURCES} ${PROJECT_SOURCE_DIR}/tests/HumanizerPreview.cpp)
target_link_libraries(humanizer_preview PRIVATE shibui_conductor)
