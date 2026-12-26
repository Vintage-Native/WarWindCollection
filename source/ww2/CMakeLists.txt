cmake_minimum_required(VERSION 3.22)
project(WarWindII VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Portable core library: ZERO OS UI or SDL dependencies.
add_library(ww2_core STATIC
    core/data_path.cpp
    core/executable.cpp
    core/resources.cpp
    core/graphics.cpp
    core/level.cpp
    core/entities.cpp
    core/world.cpp
    core/visibility.cpp
    core/regions.cpp
    core/cell_search.cpp
    core/path_setup.cpp
    core/audio.cpp
    core/unit_update.cpp
    core/combat.cpp
    core/area_damage.cpp
    core/spells.cpp
    core/unit_step.cpp
    core/standing_orders.cpp
    core/post.cpp
    core/orders.cpp
    core/animation_and_heroes.cpp
    core/economy.cpp
    core/buildings_part1.cpp
    core/buildings_part2.cpp
    core/triggers.cpp
    core/objectives.cpp
    core/cheats.cpp
    core/computer_player.cpp
    core/sprites.cpp
    core/cursor.cpp
    core/hud.cpp
    core/input.cpp
    core/end_of_mission.cpp
    core/extra_screens.cpp
    core/options_screens.cpp
    core/warsav.cpp
    core/hall_of_heroes.cpp
    core/hall_of_heroes_render.cpp
    core/netplay/protocol.cpp
    core/netplay/lobby.cpp
    core/netplay/session.cpp
    core/netplay/match_start.cpp
    core/netplay/loopback.cpp
    core/netplay/dialog.cpp
    core/netplay/lobby_dialog.cpp
    core/netplay/wizard.cpp
)
target_include_directories(ww2_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(ww2_core PRIVATE -Wall -Wextra -Wpedantic)

# Enhanced edition, portable part (core/enhanced/): also no SDL or OS UI.
# Shared code never links against it; see scripts/check-boundaries.py ww2.
add_library(ww2_enhanced_core STATIC
    core/enhanced/bitmap_font.cpp
    core/enhanced/catalog.cpp
    core/enhanced/stand_in.cpp
)
target_link_libraries(ww2_enhanced_core PUBLIC ww2_core)
target_compile_options(ww2_enhanced_core PRIVATE -Wall -Wextra -Wpedantic)

option(WW2_CORE_ONLY "Build the two portable War Wind II libraries" OFF)
if(WW2_CORE_ONLY)
    return()
endif()

if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 REQUIRED CONFIG)
endif()
if(NOT TARGET SDL3_ttf::SDL3_ttf)
    find_package(SDL3_ttf REQUIRED CONFIG)
endif()

# Enhanced edition, SDL3 part (sdl3/enhanced/). The shared front end reaches it
# only through the launcher hooks in sdl3/app_frontend.hpp and the
# CanvasObserver in sdl3/surface8.hpp; it uses the shared front end's symbols,
# which the executable provides at link time.
add_library(ww2_enhanced_sdl3 STATIC
    sdl3/enhanced/enhanced_app.cpp
    sdl3/enhanced/enhanced_render.cpp
    sdl3/enhanced/enhanced_verification.cpp
    sdl3/enhanced/enhanced_text.cpp
    sdl3/enhanced/enhanced_i18n.cpp
)
target_link_libraries(ww2_enhanced_sdl3 PUBLIC ww2_enhanced_core SDL3::SDL3 SDL3_ttf::SDL3_ttf)
target_compile_options(ww2_enhanced_sdl3 PRIVATE -Wall -Wextra -Wpedantic)

add_library(ww2_frontend STATIC
    sdl3/surface8.cpp
    sdl3/smacker_player.cpp
    sdl3/cinematic_playback.cpp
    sdl3/render_queue.cpp
    sdl3/keyboard_input.cpp
    sdl3/menus_and_dialogs.cpp
    sdl3/screens_sdl.cpp
    sdl3/hud_and_menus.cpp
    sdl3/net_udp.cpp
    sdl3/netplay_cli.cpp
    sdl3/dialog_view.cpp
    sdl3/netplay_ui.cpp
    sdl3/run.cpp
)

# Private dependencies keep ww2's include paths out of the dispatcher.
target_link_libraries(ww2_frontend PRIVATE ww2_enhanced_sdl3 PUBLIC SDL3::SDL3)
target_compile_options(ww2_frontend PRIVATE -Wall -Wextra -Wpedantic)

add_executable(WarWindII-SDL3 sdl3/main.cpp)
target_link_libraries(WarWindII-SDL3 PRIVATE ww2_frontend)
target_compile_options(WarWindII-SDL3 PRIVATE -Wall -Wextra -Wpedantic)

# Optional cinematic decoder. Its definition changes SmackerPlayer's class
# layout, so one imported target supplies both users with identical settings.
set(SMACKER_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../build/libsmacker" CACHE PATH "Local libsmacker prefix")
set(SMACKER_LIB "${SMACKER_ROOT}/lib/libsmacker${CMAKE_SHARED_LIBRARY_SUFFIX}")
if(EXISTS "${SMACKER_ROOT}/include/smacker.h" AND EXISTS "${SMACKER_LIB}")
    message(STATUS "War Wind II SMK cinematics enabled")
    add_library(ww2_smacker SHARED IMPORTED GLOBAL)
    set_target_properties(ww2_smacker PROPERTIES
        IMPORTED_LOCATION "${SMACKER_LIB}"
        INTERFACE_INCLUDE_DIRECTORIES "${SMACKER_ROOT}/include"
        INTERFACE_COMPILE_DEFINITIONS WW2_SMACKER=1)
    target_link_libraries(ww2_frontend PRIVATE ww2_smacker)
    target_link_libraries(ww2_enhanced_sdl3 PRIVATE ww2_smacker)
    if(APPLE)
        set_target_properties(WarWindII-SDL3 PROPERTIES BUILD_RPATH "@executable_path")
    endif()
    add_custom_command(TARGET WarWindII-SDL3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:ww2_smacker>" "$<TARGET_FILE_DIR:WarWindII-SDL3>" VERBATIM)
else()
    message(STATUS "War Wind II movies disabled. Run sh scripts/ww2/build-libsmacker.sh to enable them.")
endif()

# Optional existing diagnostics use the exact targets used by the game.
add_executable(ww2-map-refresh-audit EXCLUDE_FROM_ALL ../../checks/ww2/map-refresh-audit.cpp)
target_include_directories(ww2-map-refresh-audit PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ww2-map-refresh-audit PRIVATE ww2_frontend)
if(TARGET ww2_smacker)
    target_link_libraries(ww2-map-refresh-audit PRIVATE ww2_smacker)
endif()
add_executable(ww2-roof-probe EXCLUDE_FROM_ALL ../../scripts/ww2/probe_roof.cpp)
target_link_libraries(ww2-roof-probe PRIVATE ww2_core)
