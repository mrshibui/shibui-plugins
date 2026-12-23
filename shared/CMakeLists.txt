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

# The arc of Dirigent and the way other plug-ins read it. Headers only.
add_library(shibui_conductor INTERFACE)
target_include_directories(shibui_conductor INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/conductor)

find_package(Threads REQUIRED)
add_executable(conductor_tests conductor/tests/ConductorTests.cpp)
target_link_libraries(conductor_tests PRIVATE shibui_conductor Threads::Threads)
add_test(NAME conductor COMMAND conductor_tests)
