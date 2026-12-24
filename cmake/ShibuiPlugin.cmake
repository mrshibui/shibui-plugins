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

    # Export only what the host calls. Otherwise macOS shares parts of JUCE between all plug-ins in one process, and a
    # string made by one copy of JUCE and released by another crashes the host.
    if(APPLE)
        if(TARGET ${target}_VST3)
            target_link_options(${target}_VST3 PRIVATE
                "-Wl,-exported_symbol,_GetPluginFactory" "-Wl,-exported_symbol,_bundleEntry" "-Wl,-exported_symbol,_bundleExit")
        endif()
        if(TARGET ${target}_AU)
            target_link_options(${target}_AU PRIVATE "-Wl,-exported_symbol,_*Factory")
        endif()
    endif()
endfunction()
