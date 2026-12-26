add_library(ddraw_emu SHARED
    ddraw_emu.c
    game_ver.c
    compat_fix.c
    cursor_fix.c
    crash_diag.c
    video_config.c
    difficulty.c
    gameplay_fixes.c
    cockpit_16x9.c
    space_hires.c
    controls_config.c
    controls_hints.c
    energy_wheel.c
    autosave.c
    walk3d_16x9.c
    walk3d_hires.c
    walk3d_wall_slide.c
    walk3d_door_fix.c
    ngi_fade_fix.c
    ngi_d3d9.c
    ngi_3d_bridge.c
    frame_interp.c
    settings_menu.c
    winmm_fallback.c
    ../winmm_proxy/audio_engine.c
    ../winmm_proxy/mci_cd_emu.c
    ddraw_emu.def
)

set_target_properties(ddraw_emu PROPERTIES
    OUTPUT_NAME "ddraw"
    PREFIX ""
)

target_link_libraries(ddraw_emu PRIVATE user32 gdi32 advapi32)

if(EXISTS "${PARKAN_RUN_DIR}")
    add_custom_command(TARGET ddraw_emu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:ddraw_emu>
            "${PARKAN_RUN_DIR}/ddraw.dll"
        COMMENT "Копирование ddraw.dll в ${PARKAN_RUN_DIR}"
    )
endif()
