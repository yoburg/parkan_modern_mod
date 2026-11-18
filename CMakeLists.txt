cmake_minimum_required(VERSION 3.20)
project(ParkanDecomp LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Бинарники игры 32-битные (x86); до фазы 6 собираем только Win32.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Требуется 32-битная (x86 / Win32) конфигурация сборки.")
endif()

# Папка для развёртывания собранных DLL рядом с игрой (.\run)
set(PARKAN_RUN_DIR "${CMAKE_SOURCE_DIR}/run" CACHE PATH "Папка рабочей копии игры")

add_subdirectory(src/winmm_proxy)
add_subdirectory(src/ddraw_emu)
add_subdirectory(src/nav32)
