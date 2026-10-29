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

# gcov counters for all test targets; report with the "coverage" target
option(TESTS_ENABLE_COVERAGE "Build unit tests with gcov coverage counters" ON)
if(TESTS_ENABLE_COVERAGE)
    add_compile_options(--coverage)
    add_link_options(--coverage)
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

# Runs before any test (fixture, see add_unity_test): deletes old .gcda files
if(TESTS_ENABLE_COVERAGE)
    add_test(NAME COVERAGE_Reset
        COMMAND ${CMAKE_COMMAND} -DDIR=${CMAKE_BINARY_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/remove_gcda.cmake
    )
    set_tests_properties(COVERAGE_Reset PROPERTIES
        FIXTURES_SETUP coverage_reset
    )
endif()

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
add_subdirectory(channel)
add_subdirectory(spi)
add_subdirectory(app)
add_subdirectory(bootloader)
add_subdirectory(eth)

# --- Create a custom "test_all" build target ---
get_property(_unity_test_targets GLOBAL PROPERTY UNITY_TEST_TARGETS)
add_custom_target(tests DEPENDS ${_unity_test_targets})

# --- Coverage report of production code (run ctest first) ---
if(TESTS_ENABLE_COVERAGE)
    find_program(GCOVR_EXECUTABLE gcovr)
    if(GCOVR_EXECUTABLE)
        set(COVERAGE_DIR "${CMAKE_BINARY_DIR}/coverage")
        add_custom_target(coverage
            COMMAND ${CMAKE_COMMAND} -E make_directory ${COVERAGE_DIR}
            COMMAND ${GCOVR_EXECUTABLE}
                    --root ${REPO_ROOT}
                    --object-directory ${CMAKE_BINARY_DIR}
                    --filter ${REPO_ROOT}/app/
                    --filter ${REPO_ROOT}/platform/
                    --filter ${REPO_ROOT}/middleware/
                    --filter ${REPO_ROOT}/adapters/
                    --filter ${REPO_ROOT}/bootloader/
                    --html-details ${COVERAGE_DIR}/index.html
                    --txt ${COVERAGE_DIR}/coverage.txt
                    --print-summary
            WORKING_DIRECTORY ${REPO_ROOT}
            COMMENT "Writing coverage report to ${COVERAGE_DIR}"
            VERBATIM
        )
    else()
        message(STATUS "gcovr not found: coverage target not available")
    endif()
endif()
