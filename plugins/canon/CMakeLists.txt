set(CANON_VERSION 0.1.0)
set(CANON_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# One plug-in, two targets, because the hosts expect different things:
#  - Logic has a real MIDI FX slot, which needs an Audio Unit of type "aumi".
#  - VST3 has no MIDI effect type. Ableton Live only accepts such a plug-in as an instrument
#    whose MIDI output is picked up by another track, so the VST3 is a silent instrument.
set(CANON_COMMON
    VERSION                  ${CANON_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Canon"
    DESCRIPTION              "Repeats a melody in up to three extra voices"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Cano
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(CanonAU ${CANON_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.canon.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(CanonAU SOURCES ${CANON_SOURCES})
endif()

juce_add_plugin(CanonVST3 ${CANON_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.canon.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(CanonVST3 SOURCES ${CANON_SOURCES})

add_executable(canon_tests tests/EngineTests.cpp)
target_include_directories(canon_tests PRIVATE Source)
add_test(NAME canon COMMAND canon_tests)

# Loads the finished plug-ins the way a host does and checks the notes.
juce_add_console_app(canon_host_test PRODUCT_NAME canon_host_test)
target_sources(canon_host_test PRIVATE tests/HostTest.cpp)
target_compile_definitions(canon_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(canon_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(canon_host_test CanonVST3_VST3)
add_test(NAME canon_vst3_in_host COMMAND canon_host_test
    "$<TARGET_GENEX_EVAL:CanonVST3_VST3,$<TARGET_PROPERTY:CanonVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, for the README and the download page.
juce_add_console_app(canon_preview PRODUCT_NAME canon_preview)
target_compile_definitions(canon_preview PRIVATE
    JucePlugin_Name="Canon" JucePlugin_IsMidiEffect=1)
target_include_directories(canon_preview PRIVATE Source)
shibui_configure_plugin(canon_preview SOURCES ${CANON_SOURCES} tests/Preview.cpp)

# Tests of the settings, presets and saving.
juce_add_console_app(canon_processor_tests PRODUCT_NAME canon_processor_tests)
target_compile_definitions(canon_processor_tests PRIVATE
    JucePlugin_Name="Canon" JucePlugin_IsMidiEffect=0)
target_include_directories(canon_processor_tests PRIVATE Source)
shibui_configure_plugin(canon_processor_tests SOURCES ${CANON_SOURCES} tests/ProcessorTests.cpp)
add_test(NAME canon_processor COMMAND canon_processor_tests)
