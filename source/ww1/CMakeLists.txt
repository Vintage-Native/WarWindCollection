cmake_minimum_required(VERSION 3.22)
project(WarWind VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(WW1_WARNINGS -Wall -Wextra -Wpedantic -Werror)

# Portable core: game rules, loaders, state. No SDL and no OS UI headers
# (scripts/check-boundaries.py ww1 enforces it).
add_library(ww1_core STATIC
    core/boarding.cpp
    core/carry_over.cpp
    core/cars.cpp
    core/cell_chains.cpp
    core/draw.cpp
    core/dialog.cpp
    core/setup.cpp
    core/lobby_maps.cpp
    core/lobby.cpp
    core/setup_window.cpp
    core/exe.cpp
    core/format.cpp
    core/graphics.cpp
    core/level.cpp
    core/ai_block.cpp
    core/heap.cpp
    core/lists.cpp
    core/script.cpp
    core/trigger_tick.cpp
    core/script_cases.cpp
    core/script_frame.cpp
    core/mission_begin.cpp
    core/main_menu.cpp
    core/startup.cpp
    core/credits.cpp
    core/campaign_options.cpp
    core/help.cpp
    core/save.cpp
    core/briefing.cpp
    core/game_entry.cpp
    core/objectives.cpp
    core/unit_tick.cpp
    core/spells.cpp
    core/world_draw.cpp
    core/ai_tick.cpp
    core/sight.cpp
    core/route_overlay.cpp
    core/unit_route.cpp
    core/route_solver.cpp
    core/hud.cpp
    core/activity_panel.cpp
    core/command_row.cpp
    core/mission_start.cpp
    core/mission_startup.cpp
    core/notice.cpp
    core/timer.cpp
    core/effects.cpp
    core/pass_maps.cpp
    core/region_map.cpp
    core/passability.cpp
    core/resources.cpp
    core/text.cpp
    core/things.cpp
    core/verify.cpp
    core/walk_cost.cpp
)
target_include_directories(ww1_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(ww1_core PRIVATE ${WW1_WARNINGS})

# The SDL3 front end is optional, so a core-only build works without SDL:
# cmake -S . -B build/core -DWW1_CORE_ONLY=ON
option(WW1_CORE_ONLY "Build only ww1_core" OFF)
if(NOT WW1_CORE_ONLY)
    if(NOT TARGET SDL3::SDL3)
        find_package(SDL3 REQUIRED CONFIG)
        find_package(SDL3_ttf QUIET CONFIG)
    endif()
    add_library(ww1_frontend STATIC
        sdl3/run.cpp
        sdl3/data_path.cpp
        sdl3/setup_dialog.cpp
        sdl3/setup_input.cpp
        sdl3/setup_view.cpp
        sdl3/setup_files.cpp
        sdl3/verify_setup.cpp
        sdl3/verify_application.cpp
        sdl3/cinepak.cpp
        sdl3/verify_movies.cpp
        sdl3/movie_captions.cpp
        sdl3/movie_clock.cpp
        sdl3/movie_input.cpp
        sdl3/movie_audio.cpp
        sdl3/movie_player.cpp
        sdl3/music_stream.cpp
        sdl3/effects_mixer.cpp
        sdl3/verify_effects.cpp
        sdl3/midi.cpp
    )
    target_link_libraries(ww1_frontend PRIVATE ww1_core PUBLIC SDL3::SDL3)
    if(TARGET SDL3_ttf::SDL3_ttf)
        target_link_libraries(ww1_frontend PRIVATE SDL3_ttf::SDL3_ttf)
        target_compile_definitions(ww1_frontend PRIVATE WW1_USE_TTF=1)
    endif()
    target_compile_options(ww1_frontend PRIVATE ${WW1_WARNINGS})

    add_executable(WarWind-SDL3 sdl3/main.cpp)
    target_link_libraries(WarWind-SDL3 PRIVATE ww1_frontend)
    target_compile_options(WarWind-SDL3 PRIVATE ${WW1_WARNINGS})
    add_custom_command(TARGET WarWind-SDL3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/sdl3/MidiRender.java"
            "$<TARGET_FILE_DIR:WarWind-SDL3>/MidiRender.java" VERBATIM)
endif()
