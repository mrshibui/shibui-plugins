juce_add_binary_data(shibui_fonts
    HEADER_NAME ShibuiFonts.h
    NAMESPACE   ShibuiFonts
    SOURCES     fonts/Michroma-Regular.ttf
                fonts/JetBrainsMono-Medium.ttf)
set_target_properties(shibui_fonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Interface library: the sources are compiled into each plug-in, with that plug-in's JUCE settings.
add_library(shibui_ui INTERFACE)
target_sources(shibui_ui INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/ui/ShibuiLookAndFeel.cpp)
target_include_directories(shibui_ui INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/ui ${CMAKE_CURRENT_SOURCE_DIR}/midi)
target_link_libraries(shibui_ui INTERFACE shibui_fonts)

# The correction of Logic's first notes (midi/LogicStart.h).
juce_add_console_app(logic_start_tests PRODUCT_NAME logic_start_tests)
target_sources(logic_start_tests PRIVATE midi/tests/LogicStartTests.cpp)
target_include_directories(logic_start_tests PRIVATE midi)
target_compile_definitions(logic_start_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(logic_start_tests PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME logic_start COMMAND logic_start_tests)

# The arc of Dirigent and the way other plug-ins read it. Headers only.
add_library(shibui_conductor INTERFACE)
target_include_directories(shibui_conductor INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/conductor)

find_package(Threads REQUIRED)
add_executable(conductor_tests conductor/tests/ConductorTests.cpp)
target_link_libraries(conductor_tests PRIVATE shibui_conductor Threads::Threads)
add_test(NAME conductor COMMAND conductor_tests)
