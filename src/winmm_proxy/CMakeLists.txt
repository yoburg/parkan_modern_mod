add_library(winmm_proxy SHARED
    winmm_proxy.c
    winmm_forwards.c
    heap_unify.c
    audio_engine.c
    mci_cd_emu.c
    winmm_proxy.def
)

set_target_properties(winmm_proxy PROPERTIES
    OUTPUT_NAME "winmm"
    PREFIX ""
)

target_link_libraries(winmm_proxy PRIVATE user32)

if(EXISTS "${PARKAN_RUN_DIR}")
    add_custom_command(TARGET winmm_proxy POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:winmm_proxy>
            "${PARKAN_RUN_DIR}/winmm.dll"
        COMMENT "Копирование winmm.dll в ${PARKAN_RUN_DIR}"
    )
endif()
