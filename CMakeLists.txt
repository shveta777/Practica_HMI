# Задаёт сборку HMI и подключает нужные библиотеки.

cmake_minimum_required(VERSION 3.18)

project(SvetaHMI VERSION 0.1.0 LANGUAGES CXX)

find_package(JPEG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
find_program(HMI_FFMPEG ffmpeg)
if(NOT HMI_FFMPEG)
    set(HMI_FFMPEG "ffmpeg")
endif()

add_executable(sveta-hmi
    src/main.cpp
    src/screens.cpp
    src/uart_handler.cpp
    src/display.cpp
    src/json_screen.cpp
    src/system_stats.cpp
)
set_target_properties(sveta-hmi PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS OFF
)
target_compile_definitions(sveta-hmi PRIVATE
    _DEFAULT_SOURCE
    HMI_VERSION="${PROJECT_VERSION}"
    HMI_FFMPEG="${HMI_FFMPEG}"
)
target_compile_options(sveta-hmi PRIVATE -Wall -Wextra -Wpedantic)
target_link_options(sveta-hmi PRIVATE "$<$<CONFIG:MinSizeRel>:LINKER:--strip-all>")
target_link_libraries(sveta-hmi PRIVATE JPEG::JPEG nlohmann_json::nlohmann_json PkgConfig::CAIRO PkgConfig::QRENCODE)
