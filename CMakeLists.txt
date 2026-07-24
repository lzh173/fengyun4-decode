cmake_minimum_required(VERSION 3.16)
project(fengyun4_support VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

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
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# ── SatDump 依赖查找 ──
if(WIN32)
    set(SATDUMP_ROOT "D:/satdump" CACHE PATH "SatDump install prefix")
    target_include_directories(fengyun4_support PRIVATE
        "${SATDUMP_ROOT}/include"
        "${SATDUMP_ROOT}/include/satdump"
    )
    target_link_libraries(fengyun4_support PRIVATE "${SATDUMP_ROOT}/bin/satdump_core.lib")

    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
    set_target_properties(fengyun4_support PROPERTIES SUFFIX ".dll" PREFIX "")

    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${SATDUMP_ROOT}/bin/satdump/plugins"
        RUNTIME DESTINATION "${SATDUMP_ROOT}/bin/satdump/plugins"
    )
else()
    # ── Linux: 查找 satdump_core 库和头文件 ──

    # 先用 find_library 查找 libsatdump_core.so
    find_library(SATDUMP_CORE_LIB satdump_core
        PATHS /usr/local/lib /usr/lib /usr/lib/x86_64-linux-gnu /opt/satdump/lib
    )
    if(NOT SATDUMP_CORE_LIB)
        message(FATAL_ERROR "libsatdump_core.so not found. Install satdump or set CMAKE_LIBRARY_PATH")
    endif()
    message(STATUS "Found satdump_core: ${SATDUMP_CORE_LIB}")

    # 查找头文件目录
    find_path(SATDUMP_CORE_INC "core/plugin.h"
        PATHS /usr/local/include /usr/include /opt/satdump/include
        PATH_SUFFIXES satdump
    )
    if(NOT SATDUMP_CORE_INC)
        message(FATAL_ERROR "satdump headers (core/plugin.h) not found. Install satdump-dev")
    endif()
    message(STATUS "SatDump headers: ${SATDUMP_CORE_INC}")

    target_include_directories(fengyun4_support PRIVATE
        ${SATDUMP_CORE_INC}
    )

    # 通过 pkg-config 查找 volk（satdump 的传递依赖）
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(VOLK QUIET volk)
        if(VOLK_FOUND)
            target_include_directories(fengyun4_support PRIVATE ${VOLK_INCLUDE_DIRS})
            target_link_libraries(fengyun4_support PRIVATE ${VOLK_LIBRARIES})
            message(STATUS "Found volk via pkg-config")
        endif()
        pkg_check_modules(NNG QUIET nng)
        if(NNG_FOUND)
            target_include_directories(fengyun4_support PRIVATE ${NNG_INCLUDE_DIRS})
            message(STATUS "Found nng via pkg-config")
        endif()
    endif()

    # 如果 volk 没通过 pkg-config 找到，直接搜索
    if(NOT VOLK_FOUND)
        find_path(VOLK_INC "volk.h"
            PATHS /usr/include /usr/local/include
            PATH_SUFFIXES volk
        )
        if(VOLK_INC)
            target_include_directories(fengyun4_support PRIVATE ${VOLK_INC})
            message(STATUS "Found volk headers: ${VOLK_INC}")
        endif()
    endif()

    target_link_libraries(fengyun4_support PRIVATE ${SATDUMP_CORE_LIB})

    set_target_properties(fengyun4_support PROPERTIES
        PREFIX "lib"
        SUFFIX ".so"
    )

    # 从库路径推导安装前缀
    get_filename_component(SATDUMP_ROOT "${SATDUMP_CORE_LIB}" DIRECTORY)
    get_filename_component(SATDUMP_ROOT "${SATDUMP_ROOT}" DIRECTORY)

    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
    )
endif()
