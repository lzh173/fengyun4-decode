cmake_minimum_required(VERSION 3.22)
project(fengyun4_support VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
endif()

set(SRC
    main.cpp
    fy4/module_fy4_lrit_data_decoder.cpp
    fy4/module_fy4_lrit_data_decoder_proc.cpp
    fy4/data/segmented_decoder.cpp
    fy4/dat_decryptor.cpp
)

# SDK paths may be supplied by an external/Android build.  The Windows default
# remains compatible with the local SatDump installation.
if(WIN32)
    set(SATDUMP_ROOT "D:/satdump" CACHE PATH "SatDump install prefix")
endif()
set(SATDUMP_INCLUDE_DIR "" CACHE PATH "SatDump SDK include directory (contains core/plugin.h)")
set(SATDUMP_EXTRA_INCLUDE_DIRS "" CACHE STRING "Additional SatDump SDK dependency include directories")
set(SATDUMP_CORE_LIBRARY "" CACHE FILEPATH "SatDump core library")
set(SATDUMP_INTERFACE_LIBRARY "" CACHE FILEPATH "SatDump interface/UI library (Android)")

if(WIN32)
    if(NOT SATDUMP_INCLUDE_DIR)
        set(SATDUMP_INCLUDE_DIR "${SATDUMP_ROOT}/include/satdump")
    endif()
    if(NOT SATDUMP_CORE_LIBRARY)
        set(SATDUMP_CORE_LIBRARY "${SATDUMP_ROOT}/bin/satdump_core.lib")
    endif()
else()
    if(NOT SATDUMP_INCLUDE_DIR)
        unset(SATDUMP_INCLUDE_DIR CACHE)
        find_path(SATDUMP_INCLUDE_DIR core/plugin.h
            PATHS /usr/local/include /usr/include /opt/satdump/include
            PATH_SUFFIXES satdump
        )
    endif()
    if(NOT SATDUMP_CORE_LIBRARY)
        unset(SATDUMP_CORE_LIBRARY CACHE)
        find_library(SATDUMP_CORE_LIBRARY NAMES satdump_core
            PATHS /usr/local/lib /usr/lib /usr/lib/x86_64-linux-gnu /opt/satdump/lib
        )
    endif()
endif()

if(NOT SATDUMP_INCLUDE_DIR)
    message(FATAL_ERROR "SatDump headers (core/plugin.h) not found; set SATDUMP_INCLUDE_DIR")
endif()
if(NOT SATDUMP_CORE_LIBRARY)
    message(FATAL_ERROR "SatDump core library not found; set SATDUMP_CORE_LIBRARY")
endif()
message(STATUS "SatDump headers: ${SATDUMP_INCLUDE_DIR}")
message(STATUS "SatDump core library: ${SATDUMP_CORE_LIBRARY}")

if(NOT TARGET satdump_core)
    add_library(satdump_core UNKNOWN IMPORTED)
    set_target_properties(satdump_core PROPERTIES
        IMPORTED_LOCATION "${SATDUMP_CORE_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${SATDUMP_INCLUDE_DIR};${SATDUMP_INCLUDE_DIR}/..;${SATDUMP_EXTRA_INCLUDE_DIRS}"
    )
    if(UNIX AND NOT ANDROID)
        find_package(OpenCL REQUIRED)
        set_property(TARGET satdump_core PROPERTY INTERFACE_LINK_LIBRARIES OpenCL::OpenCL)
    endif()
endif()

add_library(fengyun4_support SHARED ${SRC})
target_include_directories(fengyun4_support PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    "${SATDUMP_INCLUDE_DIR}"
    "${SATDUMP_INCLUDE_DIR}/.."
    ${SATDUMP_EXTRA_INCLUDE_DIRS}
)
target_link_libraries(fengyun4_support PRIVATE satdump_core)

# The Android package ships a real UI/interface library.  Never search host
# pkg-config metadata for it; link only the explicitly selected library.
if(ANDROID)
    if(TARGET satdump_interface)
        target_link_libraries(fengyun4_support PRIVATE satdump_interface)
    elseif(SATDUMP_INTERFACE_LIBRARY)
        target_link_libraries(fengyun4_support PRIVATE "${SATDUMP_INTERFACE_LIBRARY}")
    endif()
endif()

if(WIN32)
    set_target_properties(fengyun4_support PROPERTIES SUFFIX ".dll" PREFIX "")
    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
        RUNTIME DESTINATION "${SATDUMP_ROOT}/lib/satdump/plugins"
    )
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/pipelines/"
        DESTINATION "${SATDUMP_ROOT}/bin/satdump/pipelines"
        FILES_MATCHING PATTERN "*.json"
    )
else()
    set_target_properties(fengyun4_support PROPERTIES PREFIX "lib" SUFFIX ".so")
    include(GNUInstallDirs)
    install(TARGETS fengyun4_support
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/satdump/plugins"
    )
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/pipelines/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/satdump/pipelines"
        FILES_MATCHING PATTERN "*.json"
    )
endif()

# Host-only optional dependencies are deliberately not queried for Android.
if(NOT ANDROID AND UNIX)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(VOLK QUIET volk)
        if(VOLK_FOUND)
            target_include_directories(fengyun4_support PRIVATE ${VOLK_INCLUDE_DIRS})
            target_link_libraries(fengyun4_support PRIVATE ${VOLK_LIBRARIES})
        endif()
    endif()
endif()

include(CTest)
# Tests require a runnable host and are disabled for cross compilation.
if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_executable(fy4_filename_tests
        tests/fy4_filename_tests.cpp
        fy4/dat_decryptor.cpp
    )
    target_include_directories(fy4_filename_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        "${SATDUMP_INCLUDE_DIR}"
        "${SATDUMP_INCLUDE_DIR}/.."
        ${SATDUMP_EXTRA_INCLUDE_DIRS}
    )
    target_link_libraries(fy4_filename_tests PRIVATE satdump_core)

    add_test(NAME fy4_filename_tests COMMAND fy4_filename_tests)
    if(WIN32)
        set_property(TEST fy4_filename_tests PROPERTY
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SATDUMP_ROOT}/bin"
        )
        set_property(TARGET fy4_filename_tests PROPERTY
            VS_DEBUGGER_ENVIRONMENT "PATH=${SATDUMP_ROOT}/bin;%PATH%"
        )
    endif()
endif()
