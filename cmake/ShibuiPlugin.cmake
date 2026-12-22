# Shared settings for every Shibui plug-in target.
#
#   shibui_configure_plugin(<target> SOURCES a.cpp b.cpp ...)
#
# Call it after juce_add_plugin().
function(shibui_configure_plugin target)
    cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})
    target_sources(${target} PRIVATE ${ARG_SOURCES})
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_REPORT_APP_USAGE=0)
    target_link_libraries(${target}
        PRIVATE
            shibui_ui
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endfunction()
