add_library(ddraw_emu SHARED
    ddraw_emu.c
    cursor_fix.c
    crash_diag.c
    video_config.c
    difficulty.c
    walk3d_wall_slide.c
    ngi_fade_fix.c
    settings_menu.c
    ddraw_emu.def
)

set_target_properties(ddraw_emu PROPERTIES
    OUTPUT_NAME "ddraw"
    PREFIX ""
)

target_link_libraries(ddraw_emu PRIVATE user32 gdi32)

if(EXISTS "${PARKAN_RUN_DIR}")
    add_custom_command(TARGET ddraw_emu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:ddraw_emu>
            "${PARKAN_RUN_DIR}/ddraw.dll"
        COMMENT "Копирование ddraw.dll в ${PARKAN_RUN_DIR}"
    )
endif()
