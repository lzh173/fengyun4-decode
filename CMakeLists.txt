cmake_minimum_required(VERSION 3.16)
project(fengyun4_support VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── SatDump 安装路径（可通过 -DSATDUMP_ROOT=... 覆盖） ──
if(WIN32)
    set(SATDUMP_ROOT "D:/satdump" CACHE STRING "SatDump install prefix")
    set(SATDUMP_INC "${SATDUMP_ROOT}/include")
    set(SATDUMP_LIB "${SATDUMP_ROOT}/bin/satdump_core.lib")
else()
    # ── Linux: 通过多种方式查找 SatDump ──

    # 1) pkg-config
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(SATDUMP_PC QUIET satdump_core)
        if(SATDUMP_PC_FOUND)
            set(SATDUMP_INC "${SATDUMP_PC_INCLUDE_DIRS}")
            # pkg_check_modules 提供 SATDUMP_PC_LINK_LIBRARIES（含路径的库列表）
            set(SATDUMP_LIB "${SATDUMP_PC_LINK_LIBRARIES}")
            message(STATUS "Found satdump via pkg-config: ${SATDUMP_PC_LIBRARIES}")
        endif()
    endif()

    # 2) 查找库文件
    if(NOT SATDUMP_LIB)
        find_library(SATDUMP_LIB NAMES satdump_core
            PATHS /usr/local/lib /usr/lib /usr/lib/x86_64-linux-gnu /opt/satdump/lib
        )
        if(SATDUMP_LIB)
            get_filename_component(SATDUMP_LIB_DIR ${SATDUMP_LIB} DIRECTORY)
            message(STATUS "Found satdump_core: ${SATDUMP_LIB}")
        endif()
    endif()

    # 3) 查找头文件目录
    find_path(SATDUMP_INC "core/plugin.h"
        PATHS /usr/local/include /usr/include /opt/satdump/include
        PATH_SUFFIXES satdump
    )
    if(NOT SATDUMP_INC)
        message(FATAL_ERROR "satdump headers not found. Install satdump-dev or set -DSATDUMP_ROOT=...")
    endif()
    # find_path with PATH_SUFFIXES=satdump returns e.g. /usr/include/satdump
    # This means #include "core/plugin.h" resolves to /usr/include/satdump/core/plugin.h
    message(STATUS "SatDump headers: ${SATDUMP_INC}")

    if(NOT SATDUMP_LIB)
        message(FATAL_ERROR "satdump_core library not found. Install satdump or set -DSATDUMP_ROOT=...")
    endif()

    # 从库路径推导安装前缀
    get_filename_component(SATDUMP_LIB_DIR "${SATDUMP_LIB}" DIRECTORY)
    get_filename_component(SATDUMP_LIB_DIR "${SATDUMP_LIB_DIR}" DIRECTORY)
    set(SATDUMP_ROOT "${SATDUMP_LIB_DIR}" CACHE STRING "SatDump install prefix")
endif()

# ── 源文件 ──
set(SRC
    main.cpp
    fy4/module_fy4_lrit_data_decoder.cpp
    fy4/module_fy4_lrit_data_decoder_proc.cpp
    fy4/data/segmented_decoder.cpp
    fy4/dat_decryptor.cpp
)

add_library(fengyun4_support SHARED ${SRC})

target_include_directories(fengyun4_support PRIVATE
    ${SATDUMP_INC}
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(fengyun4_support PRIVATE ${SATDUMP_LIB})

# ── 平台特定设置 ──
if(WIN32)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
    set_target_properties(fengyun4_support PROPERTIES SUFFIX ".dll" PREFIX "")
else()
    set_target_properties(fengyun4_support PROPERTIES
        PREFIX "lib"
        SUFFIX ".so"
    )
endif()

# ── 安装 ──
if(WIN32)
    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${SATDUMP_ROOT}/bin/satdump/plugins"
        RUNTIME DESTINATION "${SATDUMP_ROOT}/bin/satdump/plugins"
    )
else()
    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
    )
endif()
