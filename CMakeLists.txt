cmake_minimum_required(VERSION 3.22)
# The version is written once, in include/aion2/version.hpp, which app.rc reads too.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/include/aion2/version.hpp" AION2_VERSION_DEFINES
     REGEX "^#define AION2_VERSION_(MAJOR|MINOR|PATCH) [0-9]+$")
foreach(part MAJOR MINOR PATCH)
    string(REGEX MATCH "AION2_VERSION_${part} ([0-9]+)" _match "${AION2_VERSION_DEFINES}")
    if(NOT _match)
        message(FATAL_ERROR "AION2_VERSION_${part} not found in include/aion2/version.hpp")
    endif()
    set(AION2_VERSION_${part} "${CMAKE_MATCH_1}")
endforeach()
project(aion2-combat-meter
        VERSION ${AION2_VERSION_MAJOR}.${AION2_VERSION_MINOR}.${AION2_VERSION_PATCH}
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Runtime executables together in bin/.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES})
    string(TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIG_UPPER)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIG_UPPER} "${CMAKE_BINARY_DIR}/bin/${OUTPUTCONFIG}")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${OUTPUTCONFIG_UPPER} "${CMAKE_BINARY_DIR}/lib/${OUTPUTCONFIG}")
endforeach()

option(BUILD_TESTS "Build the unit test runner" ON)

if(MSVC)
    add_compile_options(/permissive- /MP /utf-8 /wd4324)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
    # Static C/C++ runtime: no Visual C++ Redistributable to install.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Warnings as errors for every target of ours. Linked PRIVATE, so it never reaches
# the vendored ImGui.
add_library(aion2_warnings INTERFACE)
if(MSVC)
    target_compile_options(aion2_warnings INTERFACE /W4 /WX)
else()
    target_compile_options(aion2_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()

if(WIN32)
    set(AION2_WINDOWS ON)
else()
    set(AION2_WINDOWS OFF)
endif()

find_package(Threads REQUIRED)

# -----------------------------------------------------------------------------
# Layers (AGENTS.md): common <- capture, protocol <- game <- each plugin
# (plugins/combat_meter, plugins/auras, plugins/ping, plugins/combat_power, plugins/pets) <- pipeline <- app. Each
# publishes only its own include root, so an #include across the layering does not
# compile, and no plugin links another.
# -----------------------------------------------------------------------------
file(GLOB_RECURSE AION2_COMMON_SOURCES CONFIGURE_DEPENDS src/common/src/*.cpp)
add_library(aion2_common STATIC ${AION2_COMMON_SOURCES})
target_include_directories(aion2_common PUBLIC include src/common/include)
target_link_libraries(aion2_common PUBLIC Threads::Threads PRIVATE aion2_warnings)
if(AION2_WINDOWS)
    # winhttp: the updater's requests to GitHub (os/http_client.cpp), the only network access.
    target_link_libraries(aion2_common PUBLIC shell32 winhttp)
endif()

file(GLOB_RECURSE AION2_CAPTURE_SOURCES CONFIGURE_DEPENDS src/capture/src/*.cpp)
add_library(aion2_capture STATIC ${AION2_CAPTURE_SOURCES})
target_include_directories(aion2_capture PUBLIC src/capture/include)
target_link_libraries(aion2_capture PUBLIC aion2_common PRIVATE aion2_warnings)
if(AION2_WINDOWS)
    # The TCP table and the process snapshot. Npcap's wpcap.dll is loaded at run
    # time, never linked.
    target_link_libraries(aion2_capture PUBLIC iphlpapi ws2_32)
endif()

file(GLOB AION2_PROTOCOL_SOURCES CONFIGURE_DEPENDS src/protocol/src/*.cpp)
add_library(aion2_protocol STATIC ${AION2_PROTOCOL_SOURCES})
target_include_directories(aion2_protocol PUBLIC src/protocol/include)
target_link_libraries(aion2_protocol PUBLIC aion2_common PRIVATE aion2_warnings)

file(GLOB AION2_GAME_SOURCES CONFIGURE_DEPENDS src/game/src/*.cpp)
add_library(aion2_game STATIC ${AION2_GAME_SOURCES})
target_include_directories(aion2_game PUBLIC src/game/include)
target_link_libraries(aion2_game PUBLIC aion2_protocol PRIVATE aion2_warnings)

file(GLOB AION2_METER_SOURCES CONFIGURE_DEPENDS plugins/combat_meter/src/*.cpp)
add_library(aion2_meter STATIC ${AION2_METER_SOURCES})
target_include_directories(aion2_meter PUBLIC plugins/combat_meter/include)
target_link_libraries(aion2_meter PUBLIC aion2_game PRIVATE aion2_warnings)

file(GLOB AION2_AURAS_SOURCES CONFIGURE_DEPENDS plugins/auras/src/*.cpp)
add_library(aion2_auras STATIC ${AION2_AURAS_SOURCES})
target_include_directories(aion2_auras PUBLIC plugins/auras/include)
target_link_libraries(aion2_auras PUBLIC aion2_game PRIVATE aion2_warnings)

file(GLOB AION2_PING_SOURCES CONFIGURE_DEPENDS plugins/ping/src/*.cpp)
add_library(aion2_ping STATIC ${AION2_PING_SOURCES})
target_include_directories(aion2_ping PUBLIC plugins/ping/include)
target_link_libraries(aion2_ping PUBLIC aion2_game PRIVATE aion2_warnings)

file(GLOB AION2_COMBAT_POWER_SOURCES CONFIGURE_DEPENDS plugins/combat_power/src/*.cpp)
add_library(aion2_combat_power STATIC ${AION2_COMBAT_POWER_SOURCES})
target_include_directories(aion2_combat_power PUBLIC plugins/combat_power/include)
target_link_libraries(aion2_combat_power PUBLIC aion2_game PRIVATE aion2_warnings)

file(GLOB AION2_PVP_SOURCES CONFIGURE_DEPENDS plugins/pvp/src/*.cpp)
add_library(aion2_pvp STATIC ${AION2_PVP_SOURCES})
target_include_directories(aion2_pvp PUBLIC plugins/pvp/include)
target_link_libraries(aion2_pvp PUBLIC aion2_game PRIVATE aion2_warnings)

file(GLOB AION2_PETS_SOURCES CONFIGURE_DEPENDS plugins/pets/src/*.cpp)
add_library(aion2_pets STATIC ${AION2_PETS_SOURCES})
target_include_directories(aion2_pets PUBLIC plugins/pets/include)
target_link_libraries(aion2_pets PUBLIC aion2_game PRIVATE aion2_warnings)

file(GLOB AION2_VITALS_SOURCES CONFIGURE_DEPENDS plugins/vitals/src/*.cpp)
add_library(aion2_vitals STATIC ${AION2_VITALS_SOURCES})
target_include_directories(aion2_vitals PUBLIC plugins/vitals/include)
target_link_libraries(aion2_vitals PUBLIC aion2_game PRIVATE aion2_warnings)

file(GLOB AION2_PIPELINE_SOURCES CONFIGURE_DEPENDS src/pipeline/src/*.cpp)
add_library(aion2_pipeline STATIC ${AION2_PIPELINE_SOURCES})
target_include_directories(aion2_pipeline PUBLIC src/pipeline/include)
target_link_libraries(aion2_pipeline PUBLIC aion2_capture aion2_meter aion2_auras aion2_ping aion2_combat_power aion2_pvp aion2_pets aion2_vitals
                      PRIVATE aion2_warnings)

# Dear ImGui with its Win32 and DX11 backends: Windows only. Its headers are SYSTEM
# includes, so our warnings-as-errors leaves them alone.
if(AION2_WINDOWS)
    add_library(imgui STATIC
        src/third_party/imgui/imgui.cpp
        src/third_party/imgui/imgui_draw.cpp
        src/third_party/imgui/imgui_tables.cpp
        src/third_party/imgui/imgui_widgets.cpp
        src/third_party/imgui/backends/imgui_impl_win32.cpp
        src/third_party/imgui/backends/imgui_impl_dx11.cpp
    )
    target_include_directories(imgui SYSTEM PUBLIC src/third_party/imgui)
    target_compile_definitions(imgui PUBLIC IMGUI_IMPL_WIN32_DISABLE_GAMEPAD)
    if(MSVC)
        target_compile_options(imgui PRIVATE /W3 /wd4244 /wd4267)
    endif()
endif()

# The app less its wWinMain and windows: what the tests link. src/app/src/ui holds the
# desktop window's pages, which draw only where ImGui is built.
file(GLOB AION2_APP_SOURCES CONFIGURE_DEPENDS src/app/src/*.cpp src/app/src/ui/*.cpp)
add_library(aion2_app_core STATIC ${AION2_APP_SOURCES})
target_include_directories(aion2_app_core PUBLIC src/app/include)
target_link_libraries(aion2_app_core PUBLIC aion2_pipeline PRIVATE aion2_warnings)
if(AION2_WINDOWS)
    target_link_libraries(aion2_app_core PUBLIC imgui)
endif()

# aion2meter-replay: every platform.
file(GLOB AION2_REPLAY_SOURCES CONFIGURE_DEPENDS tools/replay/*.cpp)
add_executable(aion2meter-replay ${AION2_REPLAY_SOURCES})
target_link_libraries(aion2meter-replay PRIVATE aion2_pipeline aion2_warnings)

if(BUILD_TESTS)
    enable_testing()
    file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
    add_executable(aion2_test_runner ${TEST_SOURCES})
    target_include_directories(aion2_test_runner PRIVATE tests)
    target_link_libraries(aion2_test_runner PRIVATE aion2_app_core aion2_warnings)
    add_test(NAME AllTests COMMAND aion2_test_runner)

    add_executable(aion2meter-synth tools/synth/main.cpp)
    target_include_directories(aion2meter-synth PRIVATE tests)
    target_link_libraries(aion2meter-synth PRIVATE aion2_pipeline aion2_warnings)
endif()

if(AION2_WINDOWS)
    add_executable(aion2-combat-meter WIN32
        src/app/src/win32/main.cpp
        src/app/src/win32/app_window.cpp
        src/app/src/win32/overlay_window.cpp
        src/app/src/win32/screen_text.cpp
        src/app/src/win32/text_recognizer.cpp
        src/app/resources/app.rc
    )
    # The target keeps upstream's name, for merges; what it builds is ours.
    set_target_properties(aion2-combat-meter PROPERTIES OUTPUT_NAME daeva-stats)
    target_link_libraries(aion2-combat-meter PRIVATE aion2_app_core aion2_warnings d3d11 dxgi dwmapi runtimeobject)
    if(MSVC)
        # app.rc embeds app.manifest; the linker must not add a second one.
        target_link_options(aion2-combat-meter PRIVATE "/MANIFEST:NO")
    else()
        # wWinMain, from mingw's startup code.
        target_link_options(aion2-combat-meter PRIVATE -municode)
        target_link_libraries(aion2-combat-meter PRIVATE d3dcompiler)
    endif()

    if(BUILD_TESTS)
        # Reads a drawn shop at every window size, with Windows' own recognition.
        add_executable(shop_sizes tools/shop_sizes/main.cpp src/app/src/win32/screen_text.cpp
                       src/app/src/win32/text_recognizer.cpp)
        target_link_libraries(shop_sizes PRIVATE aion2_app_core aion2_warnings runtimeobject)
    endif()

    # The release zip holds the meter and its licences. The replay tool is its own release asset
    # (ci.yml), outside the zip and the updater; the docs live in the repository.
    install(TARGETS aion2-combat-meter RUNTIME DESTINATION .)
    install(FILES packaging/LICENSES.txt DESTINATION .)
endif()

# -----------------------------------------------------------------------------
# Packaging (CPack): the release zip, the meter's exe at its root. Every installed
# copy's updater looks for this name with that exe at the root (RELEASE_ASSET_NAME
# and UPDATE_FILES in src/app/include/app/update_check.hpp).
# -----------------------------------------------------------------------------
set(CPACK_PACKAGE_NAME "daeva-stats")
set(CPACK_PACKAGE_VENDOR "Daeva Stats")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Daeva Stats addon - passive AION 2 combat meter with overlays")
set(CPACK_PACKAGE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(CPACK_PACKAGE_VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(CPACK_PACKAGE_VERSION_PATCH ${PROJECT_VERSION_PATCH})
set(CPACK_GENERATOR "ZIP")
set(CPACK_PACKAGE_FILE_NAME "daeva-stats-windows-x64")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)
include(CPack)
