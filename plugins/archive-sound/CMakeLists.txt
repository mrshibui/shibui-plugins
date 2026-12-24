set(ARCHIVE_SOUND_VERSION 0.1.0)
set(ARCHIVE_SOUND_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

juce_add_plugin(ArchiveSound
    VERSION                  ${ARCHIVE_SOUND_VERSION}
    COMPANY_NAME             "Shibui"
    COMPANY_WEBSITE          "https://music-tools.shibui.nl"
    PRODUCT_NAME             "Archive Sound"
    DESCRIPTION              "The sound of a 78 rpm record or an old radio"
    PLUGIN_MANUFACTURER_CODE Shbu
    PLUGIN_CODE              ArSd
    BUNDLE_ID                nl.shibui.archive-sound
    FORMATS                  AU VST3
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          Fx Distortion
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
shibui_configure_plugin(ArchiveSound SOURCES ${ARCHIVE_SOUND_SOURCES})

add_executable(archive_engine_tests ${PROJECT_SOURCE_DIR}/tests/ArchiveEngineTests.cpp)
target_include_directories(archive_engine_tests PRIVATE Source)
add_test(NAME archive_engine COMMAND archive_engine_tests)

# Loads the finished plug-in the way a host does and sends audio through it.
juce_add_console_app(archive_sound_host_test PRODUCT_NAME archive_sound_host_test)
target_sources(archive_sound_host_test PRIVATE ${PROJECT_SOURCE_DIR}/tests/ArchiveHostTest.cpp)
target_compile_definitions(archive_sound_host_test PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(archive_sound_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(archive_sound_host_test ArchiveSound_VST3)
add_test(NAME archive_sound_vst3_in_host COMMAND archive_sound_host_test
    "$<TARGET_GENEX_EVAL:ArchiveSound_VST3,$<TARGET_PROPERTY:ArchiveSound_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")

# Draws the plug-in window to a PNG, or renders a WAV file with every preset.
juce_add_console_app(archive_sound_preview PRODUCT_NAME archive_sound_preview)
target_compile_definitions(archive_sound_preview PRIVATE JucePlugin_Name="Archive Sound")
target_include_directories(archive_sound_preview PRIVATE Source)
shibui_configure_plugin(archive_sound_preview SOURCES ${ARCHIVE_SOUND_SOURCES} ${PROJECT_SOURCE_DIR}/tests/ArchivePreview.cpp)
add_test(NAME archive_sound_presets COMMAND archive_sound_preview --presets)
