cmake_minimum_required(VERSION 3.16)
project(fengyun4_support VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── 平台特定设置（必须在 add_library 之前） ──
if(WIN32)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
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

    set_target_properties(fengyun4_support PROPERTIES SUFFIX ".dll" PREFIX "")

    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${SATDUMP_ROOT}/bin/satdump/plugins"
        RUNTIME DESTINATION "${SATDUMP_ROOT}/bin/satdump/plugins"
    )

    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/pipelines/"
        DESTINATION "${SATDUMP_ROOT}/bin/satdump/pipelines"
        FILES_MATCHING PATTERN "*.json"
    )
else()
    # ── Linux: 查找 satdump_core 库和头文件 ──

    find_library(SATDUMP_CORE_LIB satdump_core
        PATHS /usr/local/lib /usr/lib /usr/lib/x86_64-linux-gnu /opt/satdump/lib
    )
    if(NOT SATDUMP_CORE_LIB)
        message(FATAL_ERROR "libsatdump_core.so not found. Install satdump or set CMAKE_LIBRARY_PATH")
    endif()
    message(STATUS "Found satdump_core: ${SATDUMP_CORE_LIB}")

    find_path(SATDUMP_CORE_INC "core/plugin.h"
        PATHS /usr/local/include /usr/include /opt/satdump/include
        PATH_SUFFIXES satdump
    )
    if(NOT SATDUMP_CORE_INC)
        message(FATAL_ERROR "satdump headers (core/plugin.h) not found. Install satdump-dev")
    endif()
    message(STATUS "SatDump headers: ${SATDUMP_CORE_INC}")

    target_include_directories(fengyun4_support PRIVATE ${SATDUMP_CORE_INC})

    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(VOLK QUIET volk)
        if(VOLK_FOUND)
            target_include_directories(fengyun4_support PRIVATE ${VOLK_INCLUDE_DIRS})
            target_link_libraries(fengyun4_support PRIVATE ${VOLK_LIBRARIES})
        endif()
        pkg_check_modules(NNG QUIET nng)
        if(NNG_FOUND)
            target_include_directories(fengyun4_support PRIVATE ${NNG_INCLUDE_DIRS})
        endif()
    endif()
    if(NOT VOLK_FOUND)
        find_path(VOLK_INC "volk.h"
            PATHS /usr/include /usr/local/include
            PATH_SUFFIXES volk
        )
        if(VOLK_INC)
            target_include_directories(fengyun4_support PRIVATE ${VOLK_INC})
        endif()
    endif()

    target_link_libraries(fengyun4_support PRIVATE ${SATDUMP_CORE_LIB})

    set_target_properties(fengyun4_support PROPERTIES
        PREFIX "lib"
        SUFFIX ".so"
    )

    get_filename_component(SATDUMP_ROOT "${SATDUMP_CORE_LIB}" DIRECTORY)
    get_filename_component(SATDUMP_ROOT "${SATDUMP_ROOT}" DIRECTORY)

    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
    )

    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/pipelines/"
        DESTINATION "${SATDUMP_ROOT}/share/satdump/pipelines"
        FILES_MATCHING PATTERN "*.json"
    )
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(fy4_filename_tests
        tests/fy4_filename_tests.cpp
        fy4/dat_decryptor.cpp
    )
    target_include_directories(fy4_filename_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    if(WIN32)
        target_include_directories(fy4_filename_tests PRIVATE
            "${SATDUMP_ROOT}/include"
            "${SATDUMP_ROOT}/include/satdump"
        )
        target_link_libraries(fy4_filename_tests PRIVATE "${SATDUMP_ROOT}/bin/satdump_core.lib")
    else()
        target_include_directories(fy4_filename_tests PRIVATE ${SATDUMP_CORE_INC})
        target_link_libraries(fy4_filename_tests PRIVATE ${SATDUMP_CORE_LIB})
    endif()

    add_test(NAME fy4_filename_tests COMMAND fy4_filename_tests)
    if(WIN32)
        set_tests_properties(fy4_filename_tests PROPERTIES
            ENVIRONMENT "PATH=${SATDUMP_ROOT}/bin;$ENV{PATH}"
        )

        # Make the test runnable from Visual Studio as well as through CTest.
        # CTest's ENVIRONMENT property is not applied by the VS debugger.
        set_property(TARGET fy4_filename_tests PROPERTY
            VS_DEBUGGER_ENVIRONMENT "PATH=${SATDUMP_ROOT}/bin;%PATH%"
        )
    endif()
endif()
