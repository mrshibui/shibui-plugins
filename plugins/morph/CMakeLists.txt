set(MORPH_VERSION 0.1.1)

# The plug-in reaches the synth through CoreMIDI, so it is macOS only for now.
if(NOT APPLE)
    return()
endif()

# The connection to a MIDI port, and reading a sound from each synth, come from Total Recall.
set(MORPH_PORTS ${CMAKE_CURRENT_SOURCE_DIR}/../total-recall/Source)
set(MORPH_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/MorphEngine.cpp
    ${MORPH_PORTS}/MidiPorts.mm)

# One plug-in, two targets: a MIDI FX for Logic, so that it sits on the same track as the External Instrument, and an
# audio effect for Ableton Live, where it can follow the External Instrument device. Both pass everything through.
set(MORPH_COMMON
    VERSION                  ${MORPH_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Morph"
    DESCRIPTION              "Morphs a Roland JV-1080 or Behringer PRO-800 from one sound to another"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              Mrph
    IS_SYNTH                 FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)

juce_add_plugin(MorphAU ${MORPH_COMMON}
    FORMATS           AU
    BUNDLE_ID         nl.shibui.morph.au
    IS_MIDI_EFFECT    TRUE
    NEEDS_MIDI_INPUT  TRUE
    NEEDS_MIDI_OUTPUT TRUE)

juce_add_plugin(MorphVST3 ${MORPH_COMMON}
    FORMATS           VST3
    BUNDLE_ID         nl.shibui.morph.vst3
    IS_MIDI_EFFECT    FALSE
    NEEDS_MIDI_INPUT  FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES   Fx Tools)

foreach(target MorphAU MorphVST3)
    shibui_configure_plugin(${target} SOURCES ${MORPH_SOURCES})
    target_include_directories(${target} PRIVATE ${MORPH_PORTS})
    target_link_libraries(${target} PRIVATE "-framework CoreMIDI")
endforeach()

# The way from A to B, and the clock. No MIDI ports.
add_executable(morph_tests tests/PlanTests.cpp)
target_include_directories(morph_tests PRIVATE Source ${MORPH_PORTS})
add_test(NAME morph COMMAND morph_tests)

# The engine with simulated synths behind virtual MIDI ports (about a minute), and the window as a PNG for the README.
foreach(program engine_tests preview hardware hardware_pro)
    set(target morph_${program})
    juce_add_console_app(${target} PRODUCT_NAME ${target})
    target_compile_definitions(${target} PRIVATE JucePlugin_Name="Morph" JucePlugin_IsMidiEffect=1)
    target_include_directories(${target} PRIVATE Source tests ${MORPH_PORTS} ${MORPH_PORTS}/../tests)
    target_link_libraries(${target} PRIVATE "-framework CoreMIDI")
endforeach()
shibui_configure_plugin(morph_engine_tests SOURCES ${MORPH_SOURCES} tests/EngineTests.cpp)
shibui_configure_plugin(morph_preview SOURCES ${MORPH_SOURCES} tests/Preview.cpp)
shibui_configure_plugin(morph_hardware SOURCES ${MORPH_SOURCES} tests/Hardware.cpp)   # for a real JV-1080, by hand
shibui_configure_plugin(morph_hardware_pro SOURCES ${MORPH_SOURCES} tests/HardwarePro.cpp)   # and for a real PRO-800
add_test(NAME morph_engine COMMAND morph_engine_tests)

# Loads the finished plug-ins the way a host does, with a simulated JV-1080.
juce_add_console_app(morph_host_test PRODUCT_NAME morph_host_test)
target_sources(morph_host_test PRIVATE tests/HostTest.mm)
target_include_directories(morph_host_test PRIVATE Source ${MORPH_PORTS} ${MORPH_PORTS}/../tests)
target_compile_definitions(morph_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(morph_host_test PRIVATE
    juce::juce_audio_utils juce::juce_recommended_config_flags "-framework CoreMIDI" "-framework AVFoundation")
add_dependencies(morph_host_test MorphVST3_VST3)
add_test(NAME morph_vst3_in_host COMMAND morph_host_test
    "$<TARGET_GENEX_EVAL:MorphVST3_VST3,$<TARGET_PROPERTY:MorphVST3_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
