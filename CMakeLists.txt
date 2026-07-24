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
    set(SATDUMP_ROOT "/usr/local" CACHE STRING "SatDump install prefix")
    set(SATDUMP_INC "${SATDUMP_ROOT}/include")
    set(SATDUMP_LIB "${SATDUMP_ROOT}/lib/libsatdump_core.so")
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
    ${SATDUMP_INC}/satdump
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(fengyun4_support PRIVATE ${SATDUMP_LIB})

# ── 平台特定设置 ──
if(WIN32)
    # 导出所有符号供 PLUGIN_LOADER 使用
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    # 强制 Release CRT 以匹配 SatDump 核心（混用 Debug/Release CRT 会导致崩溃）
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
    # MSVC DLL 命名
    set_target_properties(fengyun4_support PROPERTIES SUFFIX ".dll" PREFIX "")
else()
    # Linux: 使用 GNU 风格命名 libfengyun4_support.so
    set_target_properties(fengyun4_support PROPERTIES
        PREFIX "lib"
        SUFFIX ".so"
    )
endif()

# ── 安装 ──
install(TARGETS fengyun4_support
    LIBRARY DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
    RUNTIME DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
)
