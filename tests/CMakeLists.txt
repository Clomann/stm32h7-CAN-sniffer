cmake_minimum_required(VERSION 3.16)
project(UnitTests C)

set(FETCHCONTENT_BASE_DIR "${CMAKE_BINARY_DIR}/_deps")  # persistent folder

# Resolve repo root one level up from tests/
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
message(STATUS "Repo root: ${REPO_ROOT}")

include(${REPO_ROOT}/cmake/mcuboot_signing.cmake)
include(${REPO_ROOT}/cmake/mcuboot_keys.cmake)
mcuboot_keys_init(ROOT_DIR ${REPO_ROOT})

add_compile_options(-O0 -g3 -Wall -Wextra)

# AddressSanitizer + UndefinedBehaviorSanitizer for all test targets
option(TESTS_ENABLE_SANITIZERS "Build unit tests with ASan and UBSan" ON)
if(TESTS_ENABLE_SANITIZERS)
    add_compile_options(
        -fsanitize=address,undefined
        -fno-sanitize-recover=undefined
        -fno-omit-frame-pointer
    )
    add_link_options(-fsanitize=address,undefined)
endif()

# Fetch Unity only if we are building tests
include(FetchContent)
FetchContent_Declare(
    Unity
    GIT_REPOSITORY https://github.com/ThrowTheSwitch/Unity.git
    GIT_TAG        2b67b99a4a87db87ff8c28a3b7e405c3e56d65f0 # v2.7.0-14
)
FetchContent_MakeAvailable(Unity)

# Low weight ring buffer (lwrb) fetch
FetchContent_Declare(
    lwrb
    GIT_REPOSITORY https://github.com/MaJerle/lwrb.git
    GIT_TAG        v3.3.0
)
FetchContent_MakeAvailable(lwrb)

# Build mbedTLS for MCUboot unit tests (no programs/tests needed)
set(BOOTLOADER_MBEDTLS_CONFIG "${REPO_ROOT}/bootloader/mbedtls_config.h")
set(MBEDTLS_CONFIG_FILE "${BOOTLOADER_MBEDTLS_CONFIG}"
    CACHE FILEPATH "Mbed TLS config file" FORCE)
set(BOOTLOADER_MBEDTLS_DEFS
    MBEDTLS_PLATFORM_MS_TIME_ALT
    MBEDTLS_CONFIG_FILE=\"${MBEDTLS_CONFIG_FILE}\"
)

set(ENABLE_TESTING OFF CACHE BOOL "Disable mbedTLS tests" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "Disable mbedTLS programs" FORCE)
add_subdirectory(${REPO_ROOT}/libs/mbedtls ${CMAKE_BINARY_DIR}/mbedtls)

foreach(_mbedtls_target mbedcrypto mbedx509 mbedtls)
    if(TARGET ${_mbedtls_target})
        target_compile_definitions(${_mbedtls_target} PUBLIC ${BOOTLOADER_MBEDTLS_DEFS})
        target_include_directories(${_mbedtls_target} PUBLIC ${REPO_ROOT}/bootloader)
    endif()
endforeach()

enable_testing()
set(CTEST_OUTPUT_ON_FAILURE ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/UnityTest.cmake)

# Compile definitions for code built as if for the CM7 target
add_library(test_target_cm7 INTERFACE)
target_compile_definitions(test_target_cm7 INTERFACE
    "STM32H745xx"
    "USE_HAL_DRIVER"
    "CORE_CM7"
    "NO_SYS=1"
    "USE_STM32H7XX_NUCLEO_144_MB1363"
    "FDCAN_MODE_DEFAULT=FDCAN_MODE_NORMAL"
    "UNIT_TEST"
)

add_subdirectory(common)
add_subdirectory(fdcan)
add_subdirectory(buffer)
add_subdirectory(spi)
add_subdirectory(app)
add_subdirectory(bootloader)
add_subdirectory(eth)

# --- Create a custom "test_all" build target ---
get_property(_unity_test_targets GLOBAL PROPERTY UNITY_TEST_TARGETS)
add_custom_target(tests DEPENDS ${_unity_test_targets})
