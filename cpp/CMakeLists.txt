cmake_minimum_required(VERSION 3.16)
project(epson_print_conf_cpp VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(cmake/FetchDependencies.cmake)

add_library(epson_print_conf_lib
    src/snmp_client.cpp
    src/printer_config.cpp
    src/epson_printer.cpp
    src/status_parser.cpp
    src/util.cpp
    src/discovery.cpp
    src/escp2.cpp
    src/lpr_client.cpp
)

target_include_directories(epson_print_conf_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(epson_print_conf_lib
    PUBLIC
        nlohmann_json::nlohmann_json
)

if(WIN32)
    target_link_libraries(epson_print_conf_lib PUBLIC ws2_32)
endif()

target_compile_definitions(epson_print_conf_lib
    PRIVATE
        EPSON_DEFAULT_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/data/printer_config.json"
)

add_executable(epson_print_conf tools/main.cpp)
target_link_libraries(epson_print_conf PRIVATE epson_print_conf_lib)

add_executable(find_printers tools/find_printers_main.cpp)
target_link_libraries(find_printers PRIVATE epson_print_conf_lib)

install(TARGETS epson_print_conf find_printers RUNTIME DESTINATION bin)
install(FILES data/printer_config.json DESTINATION share/epson_print_conf)

# Optional Qt6 GUI
option(BUILD_GUI "Build the Qt6 graphical interface" ON)
if(BUILD_GUI)
    find_package(Qt6 QUIET COMPONENTS Widgets)
    if(Qt6_FOUND)
        set(CMAKE_AUTOMOC ON)
        add_executable(epson_print_conf_gui
            gui/gui_main.cpp
            gui/main_window.cpp
            gui/main_window.hpp
            gui/function_task.hpp
        )
        target_include_directories(epson_print_conf_gui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/gui)
        target_link_libraries(epson_print_conf_gui
            PRIVATE
                epson_print_conf_lib
                Qt6::Widgets
        )
        if(WIN32)
            set_target_properties(epson_print_conf_gui PROPERTIES WIN32_EXECUTABLE ON)
        endif()
        install(TARGETS epson_print_conf_gui RUNTIME DESTINATION bin)
    else()
        message(STATUS "Qt6 not found - skipping GUI build")
    endif()
endif()
