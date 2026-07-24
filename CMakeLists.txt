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
    # ── Linux: 使用 pkg-config 查找 satdump_core 及其传递依赖 ──
    find_package(PkgConfig REQUIRED)

    pkg_check_modules(SATDUMP REQUIRED satdump_core)

    target_include_directories(fengyun4_support PRIVATE
        ${SATDUMP_INCLUDE_DIRS}
    )

    # 解析 CFLAGS 中的 -I 路径（覆盖依赖如 volk、nng）
    foreach(flag ${SATDUMP_CFLAGS_OTHER})
        if(flag MATCHES "^-I(.+)")
            target_include_directories(fengyun4_support PRIVATE "${CMAKE_MATCH_1}")
        endif()
    endforeach()

    target_link_libraries(fengyun4_support PRIVATE ${SATDUMP_LIBRARIES})

    set_target_properties(fengyun4_support PROPERTIES
        PREFIX "lib"
        SUFFIX ".so"
    )

    # 从库路径推导安装前缀
    foreach(lib ${SATDUMP_LIBRARIES})
        get_filename_component(SATDUMP_ROOT "${lib}" DIRECTORY)
        get_filename_component(SATDUMP_ROOT "${SATDUMP_ROOT}" DIRECTORY)
        break()
    endforeach()

    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
    )
endif()
