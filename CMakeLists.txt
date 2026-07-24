cmake_minimum_required(VERSION 3.16)
project(fengyun4_support VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Export all symbols on MSVC (required for PLUGIN_LOADER extern "C" loader())
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)

# Force Release CRT to match SatDump core (mixing Debug/Release CRT = crash)
if(WIN32)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
endif()

# ── SatDump 安装路径 ──
if(WIN32)
    set(SATDUMP_ROOT "D:/satdump")
    set(SATDUMP_INC "${SATDUMP_ROOT}/include")
    set(SATDUMP_LIB "${SATDUMP_ROOT}/bin/satdump_core.lib")
else()
    set(SATDUMP_ROOT "/usr/local")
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

# ── MSVC DLL 命名 ──
if(WIN32)
    set_target_properties(fengyun4_support PROPERTIES SUFFIX ".dll" PREFIX "")
endif()

# ── 安装 ──
install(TARGETS fengyun4_support
    LIBRARY DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
    RUNTIME DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
)
