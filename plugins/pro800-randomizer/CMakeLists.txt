set(PRO800_RANDOMIZER_VERSION 0.1.0)

# The plug-in reaches the synth through CoreMIDI, so it is macOS only for now.
if(NOT APPLE)
    return()
endif()

# The connection to a MIDI port comes from Total Recall.
set(PRO800_RANDOMIZER_PORTS ${CMAKE_CURRENT_SOURCE_DIR}/../total-recall/Source)
set(PRO800_RANDOMIZER_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/RandomizerEngine.cpp
    Source/KnobListener.cpp
    ${PRO800_RANDOMIZER_PORTS}/MidiPorts.mm)

# One plug-in, two targets: a MIDI FX for Logic, so that it sits on the same track as the External Instrument, and an
# audio effect for Ableton Live, where it can follow the External Instrument device. Both pass everything through.
set(PRO800_RANDOMIZER_COMMON
    VERSION                  ${PRO800_RANDOMIZER_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Pro-800 Randomizer"
    DESCRIPTION              "Finds new sounds for the Behringer PRO-800 while your project plays"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              P8Rn
    IS_SYNTH                 FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

juce_add_plugin(Pro800RandomizerAU ${PRO800_RANDOMIZER_COMMON}
    FORMATS           AU
    BUNDLE_ID         nl.shibui.pro800-randomizer.au
    IS_MIDI_EFFECT    TRUE
    NEEDS_MIDI_INPUT  TRUE
    NEEDS_MIDI_OUTPUT TRUE)

juce_add_plugin(Pro800RandomizerVST3 ${PRO800_RANDOMIZER_COMMON}
    FORMATS           VST3
    BUNDLE_ID         nl.shibui.pro800-randomizer.vst3
    IS_MIDI_EFFECT    FALSE
    NEEDS_MIDI_INPUT  FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES   Fx Tools)

foreach(target Pro800RandomizerAU Pro800RandomizerVST3)
    shibui_configure_plugin(${target} SOURCES ${PRO800_RANDOMIZER_SOURCES})
    target_include_directories(${target} PRIVATE ${PRO800_RANDOMIZER_PORTS})
    target_link_libraries(${target} PRIVATE "-framework CoreMIDI")
endforeach()

# The sounds, compared with the web version, and the bar clock. No MIDI ports.
add_executable(pro800_randomizer_tests tests/SoundTests.cpp)
target_include_directories(pro800_randomizer_tests PRIVATE Source)
add_test(NAME pro800_randomizer COMMAND pro800_randomizer_tests)

# The engine with a simulated PRO-800 behind virtual MIDI ports, the window as a PNG for the README, and a
# tool to try the engine on a real PRO-800 by hand.
foreach(program engine_tests preview hardware)
    set(target pro800_randomizer_${program})
    juce_add_console_app(${target} PRODUCT_NAME ${target})
    target_compile_definitions(${target} PRIVATE JucePlugin_Name="Pro-800 Randomizer" JucePlugin_IsMidiEffect=1)
    target_include_directories(${target} PRIVATE Source tests ${PRO800_RANDOMIZER_PORTS})
    target_link_libraries(${target} PRIVATE "-framework CoreMIDI")
endforeach()
shibui_configure_plugin(pro800_randomizer_engine_tests SOURCES ${PRO800_RANDOMIZER_SOURCES} tests/EngineTests.cpp)
shibui_configure_plugin(pro800_randomizer_preview SOURCES ${PRO800_RANDOMIZER_SOURCES} tests/Preview.cpp)
shibui_configure_plugin(pro800_randomizer_hardware SOURCES ${PRO800_RANDOMIZER_SOURCES} tests/Hardware.cpp)
add_test(NAME pro800_randomizer_engine COMMAND pro800_randomizer_engine_tests)

# Loads the finished plug-ins the way a host does, with the same simulated synth.
juce_add_console_app(pro800_randomizer_host_test PRODUCT_NAME pro800_randomizer_host_test)
target_sources(pro800_randomizer_host_test PRIVATE tests/HostTest.mm)
target_include_directories(pro800_randomizer_host_test PRIVATE Source)
target_compile_definitions(pro800_randomizer_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(pro800_randomizer_host_test PRIVATE
    juce::juce_audio_utils juce::juce_recommended_config_flags "-framework CoreMIDI" "-framework AVFoundation")
add_dependencies(pro800_randomizer_host_test Pro800RandomizerVST3_VST3)
add_test(NAME pro800_randomizer_vst3_in_host COMMAND pro800_randomizer_host_test
    "$<TARGET_GENEX_EVAL:Pro800RandomizerVST3_VST3,$<TARGET_PROPERTY:Pro800RandomizerVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
