set(STEMMING_VERSION 0.1.0)
set(STEMMING_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    ${PROJECT_SOURCE_DIR}/third_party/mts-esp/libMTSMaster.cpp)
set_source_files_properties(${PROJECT_SOURCE_DIR}/third_party/mts-esp/libMTSMaster.cpp
                            ${PROJECT_SOURCE_DIR}/third_party/mts-esp/libMTSClient.cpp PROPERTIES COMPILE_OPTIONS "-w")

# Two targets, for the same reason as MIDI Loop Guard: Logic wants an "aumi" Audio Unit in its MIDI FX slot, and
# VST3 has no MIDI effect type, so there the plug-in is a silent instrument with a MIDI output.
set(STEMMING_COMMON
    VERSION                  ${STEMMING_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Stemming"
    DESCRIPTION              "Plays synths and samplers in old and other tunings"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Stmm
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

if(APPLE)
    juce_add_plugin(StemmingAU ${STEMMING_COMMON}
        FORMATS        AU
        BUNDLE_ID      nl.shibui.stemming.au
        IS_MIDI_EFFECT TRUE
        IS_SYNTH       FALSE)
    shibui_configure_plugin(StemmingAU SOURCES ${STEMMING_SOURCES})
    target_include_directories(StemmingAU PRIVATE ${PROJECT_SOURCE_DIR}/third_party/mts-esp)
endif()

juce_add_plugin(StemmingVST3 ${STEMMING_COMMON}
    FORMATS         VST3
    BUNDLE_ID       nl.shibui.stemming.vst3
    IS_MIDI_EFFECT  FALSE
    IS_SYNTH        TRUE
    VST3_CATEGORIES Instrument Tools)
shibui_configure_plugin(StemmingVST3 SOURCES ${STEMMING_SOURCES})
target_include_directories(StemmingVST3 PRIVATE ${PROJECT_SOURCE_DIR}/third_party/mts-esp)

add_executable(stemming_tests tests/EngineTests.cpp)
target_include_directories(stemming_tests PRIVATE Source)
add_test(NAME stemming COMMAND stemming_tests)

# Loads the finished plug-ins the way a host does and checks the pitch of what comes out.
juce_add_console_app(stemming_host_test PRODUCT_NAME stemming_host_test)
target_sources(stemming_host_test PRIVATE tests/HostTest.cpp ${PROJECT_SOURCE_DIR}/third_party/mts-esp/libMTSClient.cpp)
target_include_directories(stemming_host_test PRIVATE Source ${PROJECT_SOURCE_DIR}/third_party/mts-esp)
target_compile_definitions(stemming_host_test PRIVATE
    JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(stemming_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(stemming_host_test StemmingVST3_VST3)
add_test(NAME stemming_vst3_in_host COMMAND stemming_host_test
    "$<TARGET_GENEX_EVAL:StemmingVST3_VST3,$<TARGET_PROPERTY:StemmingVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Tests of saving and bypass. With a file name it draws the plug-in window to a PNG.
juce_add_console_app(stemming_processor_tests PRODUCT_NAME stemming_processor_tests)
target_compile_definitions(stemming_processor_tests PRIVATE
    JucePlugin_Name="Stemming" JucePlugin_IsMidiEffect=0)
target_include_directories(stemming_processor_tests PRIVATE Source ${PROJECT_SOURCE_DIR}/third_party/mts-esp)
shibui_configure_plugin(stemming_processor_tests SOURCES ${STEMMING_SOURCES} tests/ProcessorTests.cpp)
add_test(NAME stemming_processor COMMAND stemming_processor_tests)
