add_executable(WarWind main.cpp picker.cpp view.cpp artwork.cpp)
target_link_libraries(WarWind PRIVATE ww1_frontend ww2_frontend SDL3_ttf::SDL3_ttf)
target_compile_options(WarWind PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(APPLE)
    set_target_properties(WarWind PROPERTIES BUILD_RPATH "@executable_path;@executable_path/../Frameworks")
endif()
# Make the command line target usable directly from the build directory.
# The packaging script also stages these resources in the macOS bundle.
add_custom_command(TARGET WarWind POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../ww1/sdl3/MidiRender.java" "$<TARGET_FILE_DIR:WarWind>"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets/fonts" "$<TARGET_FILE_DIR:WarWind>/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets/ww2/lang" "$<TARGET_FILE_DIR:WarWind>/lang"
    VERBATIM)
if(TARGET ww2_smacker)
    add_custom_command(TARGET WarWind POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:ww2_smacker>" "$<TARGET_FILE_DIR:WarWind>" VERBATIM)
endif()
