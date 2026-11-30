cmake_minimum_required(VERSION 3.16)
project(weatherscreen C CXX)

# Host build only: the portable core, the laptop config tool, and their tests.
# The ESP32 firmware is built by PlatformIO (see the Makefile) and compiles the
# same core/ sources.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra")

add_library(wscore STATIC
    core/src/alerts.cpp
    core/src/battery.cpp
    core/src/config.cpp
    core/src/diagnostics.cpp
    core/src/geocode.cpp
    core/src/indoor.cpp
    core/src/power.cpp
    core/src/settings.cpp
    core/src/weather.cpp)
target_include_directories(wscore PUBLIC core/include third-party/ArduinoJson)

add_executable(ws-config tools/ws-config/main.cpp)
target_link_libraries(ws-config wscore)

enable_testing()
foreach(t config weather power alerts settings geocode diagnostics indoor battery)
    add_executable(${t}_test test/${t}_test.cpp)
    target_link_libraries(${t}_test wscore)
    target_compile_definitions(${t}_test PRIVATE FIXTURE_DIR="${CMAKE_SOURCE_DIR}/test/fixtures" REPO_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME ${t} COMMAND ${t}_test)
endforeach()

# ── LVGL UI host preview (opt-in: needs network to fetch LVGL) ────────────────
# `make preview` renders each view of the fixture forecast to an image and exercises tap/swipe
# navigation with the same ui/ code the firmware runs.
option(WS_UI_PREVIEW "Build the LVGL UI host preview" OFF)
if(WS_UI_PREVIEW)
    include(FetchContent)
    # SOURCE_SUBDIR points at a directory with no CMakeLists, so only the sources are fetched
    # and we build the subset we need ourselves.
    FetchContent_Declare(lvgl
        GIT_REPOSITORY https://github.com/lvgl/lvgl.git
        GIT_TAG v8.4.0
        GIT_SHALLOW TRUE
        SOURCE_SUBDIR no-cmake)
    FetchContent_MakeAvailable(lvgl)

    file(GLOB_RECURSE LVGL_SOURCES ${lvgl_SOURCE_DIR}/src/*.c)
    add_library(lvgl_host STATIC ${LVGL_SOURCES})
    target_include_directories(lvgl_host PUBLIC ${lvgl_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/ui)
    target_compile_definitions(lvgl_host PUBLIC LV_CONF_INCLUDE_SIMPLE WS_HOST)
    target_compile_options(lvgl_host PRIVATE -w)

    add_library(wsui STATIC ui/src/ui.cpp)
    target_include_directories(wsui PUBLIC ui/include)
    target_link_libraries(wsui PUBLIC wscore lvgl_host)

    add_executable(ws-ui-preview ui/preview/main.cpp)
    target_link_libraries(ws-ui-preview wsui)
endif()
