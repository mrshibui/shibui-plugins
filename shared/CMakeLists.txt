juce_add_binary_data(shibui_fonts
    HEADER_NAME ShibuiFonts.h
    NAMESPACE   ShibuiFonts
    SOURCES     fonts/Michroma-Regular.ttf
                fonts/JetBrainsMono-Medium.ttf)
set_target_properties(shibui_fonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Interface library: the sources are compiled into each plug-in, with that plug-in's JUCE settings.
add_library(shibui_ui INTERFACE)
target_sources(shibui_ui INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/ui/ShibuiLookAndFeel.cpp)
target_include_directories(shibui_ui INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/ui)
target_link_libraries(shibui_ui INTERFACE shibui_fonts)
