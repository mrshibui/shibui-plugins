# Shared settings for every Shibui plug-in target.
#
#   shibui_configure_plugin(<target> [WEB_WINDOW] SOURCES a.cpp b.cpp ...)
#
# WEB_WINDOW: the plug-in's window is a built-in web page. juce_add_plugin() then needs NEEDS_WEB_BROWSER TRUE.
# Call it after juce_add_plugin().
function(shibui_configure_plugin target)
    cmake_parse_arguments(ARG "WEB_WINDOW" "" "SOURCES" ${ARGN})
    target_sources(${target} PRIVATE ${ARG_SOURCES})
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=$<BOOL:${ARG_WEB_WINDOW}>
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
