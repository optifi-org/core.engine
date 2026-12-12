# Copyright (c) 2024-2026 OptiFi Organization and Authorized Contributors. All Rights Reserved.
# Proprietary and Confidential. Restricted to OptiFi Organization and authorized contributors only.
# External AI/ML training, scraping, or model ingestion is strictly prohibited. See LICENSE.

cmake_minimum_required(VERSION 3.10)
project(optifi-core-engine)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# --- Robust Platform Detection ---
if(WIN32 OR MINGW OR MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Windows" OR MSYS)
    set(OPTIFI_WINDOWS TRUE)
    message(STATUS "[CONF] Target Platform: Windows")
else()
    set(OPTIFI_WINDOWS FALSE)
    message(STATUS "[CONF] Target Platform: Linux")
endif()

# --- Common Engine Sources (No main.cpp) ---
set(COMMON_LIB_SOURCES
    common/src/engine/bridge_engine.cpp
    common/src/hardware/mock_hardware.cpp
    common/src/hardware/usb_hardware.cpp
    common/src/ipc/ipc_protocol.cpp
    common/src/network/packet_processor.cpp
    common/src/protocol/opti_protocol.cpp
    common/src/telemetry/oflog_writer.cpp
    common/src/telemetry/profiler.cpp
)

# --- Platform-Specific Sources ---
if(OPTIFI_WINDOWS)
    set(PLATFORM_SOURCES
        platform/windows/src/ethernet_frame_shim.cpp
        platform/windows/src/windows_adapter.cpp
        platform/windows/src/windows_factory.cpp
        platform/windows/src/windows_ipc_server.cpp
        platform/windows/src/windows_platform_utils.cpp
        platform/windows/src/wintun_api.cpp
    )
    set(PLATFORM_INCLUDE_DIRS
        platform/windows/include
    )
    add_definitions(-D_WIN32_WINNT=0x0600 -DWIN32_LEAN_AND_MEAN)
else()
    set(PLATFORM_SOURCES
        platform/linux/src/linux_adapter.cpp
        platform/linux/src/linux_factory.cpp
        platform/linux/src/linux_ipc_server.cpp
        platform/linux/src/linux_platform_utils.cpp
    )
    set(PLATFORM_INCLUDE_DIRS
        platform/linux/include
    )
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
endif()

# --- Dependency: libusb ---
if(NOT OPTIFI_WINDOWS)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBUSB REQUIRED libusb-1.0)
    set(LIBUSB_INC ${LIBUSB_INCLUDE_DIRS})
else()
    set(LIBUSB_INC "")
    set(LIBUSB_LIB_DIRS "")
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(LIBUSB QUIET libusb-1.0)
    endif()

    if(LIBUSB_FOUND)
        foreach(dir IN LISTS LIBUSB_INCLUDE_DIRS)
            list(APPEND LIBUSB_INC "${dir}")
            get_filename_component(parent_dir "${dir}" DIRECTORY)
            list(APPEND LIBUSB_INC "${parent_dir}")
        endforeach()
        set(LIBUSB_LIB_DIRS ${LIBUSB_LIBRARY_DIRS})
    endif()

    find_path(LIBUSB_INCLUDE_DIR
        NAMES libusb-1.0/libusb.h libusb.h
        HINTS ENV MINGW_PREFIX
        PATH_SUFFIXES include include/libusb-1.0
    )
    if(LIBUSB_INCLUDE_DIR)
        list(APPEND LIBUSB_INC "${LIBUSB_INCLUDE_DIR}")
    endif()

    find_library(LIBUSB_LIBRARY
        NAMES usb-1.0 libusb-1.0
        HINTS ENV MINGW_PREFIX ${LIBUSB_LIB_DIRS}
        PATH_SUFFIXES lib bin
    )
endif()

# --- Optional Build-Time Overrides (injected by infra/forge) ---
if(OPTIFI_BUILD_SERIES)
    add_compile_definitions(OPTIFI_BUILD_SERIES_STR="${OPTIFI_BUILD_SERIES}")
endif()
if(OPTIFI_STATIC_IP_OVERRIDE)
    add_compile_definitions(OPTIFI_STATIC_IP_OVERRIDE="${OPTIFI_STATIC_IP_OVERRIDE}")
endif()
if(OPTIFI_GATEWAY_IP_OVERRIDE)
    add_compile_definitions(OPTIFI_GATEWAY_IP_OVERRIDE="${OPTIFI_GATEWAY_IP_OVERRIDE}")
endif()
if(OPTIFI_USB_VID_OVERRIDE)
    add_compile_definitions(OPTIFI_USB_VID_OVERRIDE=${OPTIFI_USB_VID_OVERRIDE})
endif()
if(OPTIFI_USB_PID_OVERRIDE)
    add_compile_definitions(OPTIFI_USB_PID_OVERRIDE=${OPTIFI_USB_PID_OVERRIDE})
endif()
if(DEFINED OPTIFI_DEFAULT_DIAG_TRACE)
    add_compile_definitions(OPTIFI_DEFAULT_DIAG_TRACE=${OPTIFI_DEFAULT_DIAG_TRACE})
endif()

# --- Core Static Library ---
add_library(optifi_core_lib STATIC ${COMMON_LIB_SOURCES} ${PLATFORM_SOURCES})
target_include_directories(optifi_core_lib
    PUBLIC
        common/include
        ${PLATFORM_INCLUDE_DIRS}
        ${LIBUSB_INC}
)
if(OPTIFI_WINDOWS)
    target_include_directories(optifi_core_lib SYSTEM PUBLIC third-party/wintun)
endif()

if(MSVC)
    target_compile_options(optifi_core_lib PRIVATE /W4)
else()
    target_compile_options(optifi_core_lib PRIVATE -Wall -Wextra -Werror)
endif()

if(OPTIFI_WINDOWS)
    if(LIBUSB_LIBRARY)
        target_link_libraries(optifi_core_lib PUBLIC "${LIBUSB_LIBRARY}" ws2_32)
    else()
        if(LIBUSB_LIB_DIRS)
            target_link_directories(optifi_core_lib PUBLIC ${LIBUSB_LIB_DIRS})
        endif()
        target_link_libraries(optifi_core_lib PUBLIC usb-1.0 ws2_32)
    endif()
else()
    target_link_libraries(optifi_core_lib PUBLIC ${LIBUSB_LIBRARIES} Threads::Threads)
endif()

# --- Standalone Zero-Dependency ESP32-S3 ROM Flasher Library ---
add_library(optifi_flash_lib STATIC common/src/flash/esp_rom_flasher.cpp)
target_include_directories(optifi_flash_lib PUBLIC common/include)
if(OPTIFI_WINDOWS)
    target_link_libraries(optifi_flash_lib PUBLIC advapi32)
endif()
if(MSVC)
    target_compile_options(optifi_flash_lib PRIVATE /W4)
else()
    target_compile_options(optifi_flash_lib PRIVATE -Wall -Wextra -Werror)
endif()

# --- Executables ---
add_executable(optifi-core-engine common/src/main.cpp)
target_link_libraries(optifi-core-engine PRIVATE optifi_core_lib)

add_executable(optifi-flash common/src/flash/flash_main.cpp)
target_link_libraries(optifi-flash PRIVATE optifi_flash_lib)

# --- Unit Tests ---
enable_testing()
add_executable(optifi_tests tests/test_core_engine.cpp)
target_link_libraries(optifi_tests PRIVATE optifi_core_lib optifi_flash_lib)
add_test(NAME optifi_core_tests COMMAND optifi_tests)

if(MINGW)
    set(OPTIFI_MINGW_STATIC_FLAGS
        -static-libgcc
        -static-libstdc++
        -Wl,-Bstatic,--whole-archive
        -lwinpthread
        -Wl,--no-whole-archive,-Bdynamic
    )
    target_link_options(optifi-core-engine PRIVATE ${OPTIFI_MINGW_STATIC_FLAGS})
    target_link_options(optifi-flash PRIVATE -static ${OPTIFI_MINGW_STATIC_FLAGS})
    target_link_options(optifi_tests PRIVATE ${OPTIFI_MINGW_STATIC_FLAGS})
endif()
