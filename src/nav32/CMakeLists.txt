add_library(nav32 SHARED
    nav32.c
    iv32.c
    iv41.c
    rle8.c
    ../winmm_proxy/heap_unify.c
    nav32.def
)

set_target_properties(nav32 PROPERTIES
    OUTPUT_NAME "NAV32"
    PREFIX ""
)

target_link_libraries(nav32 PRIVATE user32 gdi32 winmm)

if(EXISTS "${PARKAN_RUN_DIR}")
    add_custom_command(TARGET nav32 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:nav32>
            "${PARKAN_RUN_DIR}/NAV32.DLL"
        COMMENT "Копирование NAV32.DLL в ${PARKAN_RUN_DIR}"
    )
endif()
