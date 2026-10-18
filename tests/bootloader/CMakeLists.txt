set(mcuboot_bootutil_SRCS
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/boot_record.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/bootutil_area.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/bootutil_find_key.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/bootutil_img_hash.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/bootutil_img_security_cnt.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/bootutil_loader.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/bootutil_misc.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/bootutil_public.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/caps.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/ed25519_psa.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/encrypted.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/fault_injection_hardening_delay_rng_mbedtls.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/fault_injection_hardening.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/image_ecdsa.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/image_ed25519.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/image_rsa.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/image_validate.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/loader.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/ram_load.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/swap_misc.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/swap_move.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/swap_offset.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/swap_scratch.c
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src/tlv.c
)

add_library(mcuboot_bootutil STATIC
    ${mcuboot_bootutil_SRCS}
)

target_include_directories(mcuboot_bootutil PUBLIC
    ${REPO_ROOT}/tests/bootloader
    ${REPO_ROOT}/bootloader
    ${REPO_ROOT}/bootloader/flash_map_backend
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/include
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/include/bootutil
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/include/bootutil/crypto
    ${REPO_ROOT}/libs/mcuboot/boot/bootutil/src
)

target_link_libraries(mcuboot_bootutil PUBLIC mbedcrypto)
set(BOOTLOADER_TEST_COMPILE_DEFS ${BOOTLOADER_MBEDTLS_DEFS})
mcuboot_keys_append_compile_defs(BOOTLOADER_TEST_COMPILE_DEFS)
target_compile_definitions(mcuboot_bootutil PUBLIC ${BOOTLOADER_TEST_COMPILE_DEFS})

set(BOOTLOADER_TEST_ELF "${REPO_ROOT}/_bin/Release/SPI_FullDuplex_ComDMA_CM7_app.elf")
set(BOOTLOADER_TEST_BIN "${CMAKE_BINARY_DIR}/SPI_FullDuplex_ComDMA_CM7_app.bin")
set(BOOTLOADER_TEST_SIGNED_BIN "${CMAKE_BINARY_DIR}/SPI_FullDuplex_ComDMA_CM7_app-signed.bin")
set(BOOTLOADER_TEST_SIGNED_ENCRYPTED_BIN "${CMAKE_BINARY_DIR}/SPI_FullDuplex_ComDMA_CM7_app-signed-encrypted.bin")
set(BOOTLOADER_TEST_MARKERS_H "${CMAKE_BINARY_DIR}/image_test_markers.h")
set(BOOTLOADER_TEST_IMGTOOL "${REPO_ROOT}/libs/mcuboot/scripts/imgtool.py")
set(BOOTLOADER_TEST_LOG_PATH "${REPO_ROOT}/tests/build/bootloader_test.log")
set(BOOTLOADER_TEST_GEN_KEYS_DIR "${CMAKE_BINARY_DIR}/generated/keys")
set(BOOTLOADER_TEST_SIGN_KEY_C "${BOOTLOADER_TEST_GEN_KEYS_DIR}/autogen_sign_pub.c")
set(BOOTLOADER_TEST_ENC_KEY_C "${BOOTLOADER_TEST_GEN_KEYS_DIR}/autogen_enc_priv.c")

add_unity_test(NAME BOOTLOADER_Test TARGET test_bootloader
    SOURCES
        ${REPO_ROOT}/tests/bootloader/test_bootloader.c
        ${REPO_ROOT}/tests/bootloader/logging_stub.c
        ${REPO_ROOT}/tests/bootloader/boot_platform_stub.c
        ${REPO_ROOT}/tests/bootloader/bootloader_test_stubs.c
        ${REPO_ROOT}/tests/bootloader/hal_flash_stubs.c
        ${REPO_ROOT}/tests/bootloader/flash_write_wrapper.c
        ${REPO_ROOT}/bootloader/hal/bootloader_flash.c
        ${REPO_ROOT}/platform/drivers/flash/flash.c
        ${REPO_ROOT}/platform/Common/Src/FwUpdateHandoff.c
        ${REPO_ROOT}/bootloader/bootloader.c
        ${REPO_ROOT}/bootloader/mcuboot_port.c
    LIBS
        mcuboot_bootutil
        test_flash_memory
    INCLUDES
        ${CMAKE_BINARY_DIR}
        ${REPO_ROOT}/tests/common/flash_sim
        ${REPO_ROOT}/tests/bootloader
        ${REPO_ROOT}/bootloader/mcuboot_config
        ${REPO_ROOT}/bootloader
        ${REPO_ROOT}/bootloader/flash_map_backend
        ${REPO_ROOT}/platform/Common/Inc
    DEFINES
        ${BOOTLOADER_TEST_COMPILE_DEFS}
        IMAGE_TEST_SIGNED_BIN_PATH="${BOOTLOADER_TEST_SIGNED_BIN}"
        IMAGE_TEST_SIGNED_ENCRYPTED_BIN_PATH="${BOOTLOADER_TEST_SIGNED_ENCRYPTED_BIN}"
        IMAGE_TEST_LOG_PATH="${BOOTLOADER_TEST_LOG_PATH}"
)

find_program(BOOTLOADER_TEST_PYTHON_EXE NAMES python3 python py)
mcuboot_keys_generate_sources(
    GENERATE_DIR ${BOOTLOADER_TEST_GEN_KEYS_DIR}
    SIGN_OUT ${BOOTLOADER_TEST_SIGN_KEY_C}
    ENC_OUT ${BOOTLOADER_TEST_ENC_KEY_C}
    PYTHON ${BOOTLOADER_TEST_PYTHON_EXE}
    IMGTOOL ${BOOTLOADER_TEST_IMGTOOL}
)

set(_bootloader_key_sources
    ${REPO_ROOT}/bootloader/mcuboot_config/keys.c
)
mcuboot_keys_append_generated_sources(
    _bootloader_key_sources
    ${BOOTLOADER_TEST_SIGN_KEY_C}
    ${BOOTLOADER_TEST_ENC_KEY_C}
)
target_sources(test_bootloader PRIVATE ${_bootloader_key_sources})

add_custom_command(
    OUTPUT ${BOOTLOADER_TEST_MARKERS_H}
    COMMAND ${CMAKE_COMMAND}
            -DELF=${BOOTLOADER_TEST_ELF}
            -DOUT=${BOOTLOADER_TEST_MARKERS_H}
            -P ${REPO_ROOT}/tests/cmake/gen_image_markers.cmake
    DEPENDS ${BOOTLOADER_TEST_ELF}
    COMMENT "Generating image markers header from ${BOOTLOADER_TEST_ELF}"
    VERBATIM
)

add_custom_command(
    OUTPUT ${BOOTLOADER_TEST_BIN}
    COMMAND ${CMAKE_OBJCOPY} -O binary ${BOOTLOADER_TEST_ELF} ${BOOTLOADER_TEST_BIN}
    DEPENDS ${BOOTLOADER_TEST_ELF}
    COMMENT "Generating bootloader test app bin from ${BOOTLOADER_TEST_ELF}"
    VERBATIM
)

set(_bootloader_test_sign_common_args
    INPUT ${BOOTLOADER_TEST_BIN}
    IMGTOOL ${BOOTLOADER_TEST_IMGTOOL}
    HEADER_SIZE 0x400
    ALIGN 4
    SLOT_SIZE 0x60000
    VERSION 0.4.0
    OVERWRITE_ONLY
    REQUIRE_CLICK
    DEPENDS ${BOOTLOADER_TEST_BIN} ${BOOTLOADER_TEST_IMGTOOL}
    COMMENT "Signing bootloader test image ${BOOTLOADER_TEST_BIN}"
)

set(_bootloader_test_sign_plain_args
    ${_bootloader_test_sign_common_args}
    OUTPUT ${BOOTLOADER_TEST_SIGNED_BIN}
)
mcuboot_keys_append_signing_key_arg(_bootloader_test_sign_plain_args)
mcuboot_add_imgtool_sign_command(${_bootloader_test_sign_plain_args})

set(_bootloader_test_sign_encrypted_args
    ${_bootloader_test_sign_common_args}
    OUTPUT ${BOOTLOADER_TEST_SIGNED_ENCRYPTED_BIN}
)
mcuboot_keys_append_signing_key_arg(_bootloader_test_sign_encrypted_args)
mcuboot_keys_append_encryption_pubkey_arg(_bootloader_test_sign_encrypted_args)
mcuboot_add_imgtool_sign_command(${_bootloader_test_sign_encrypted_args})

add_custom_target(
    bootloader_test_image_artifacts
    DEPENDS
        ${BOOTLOADER_TEST_MARKERS_H}
        ${BOOTLOADER_TEST_SIGNED_BIN}
        ${BOOTLOADER_TEST_SIGNED_ENCRYPTED_BIN}
)

add_dependencies(test_bootloader bootloader_test_image_artifacts)

# Source file properties are directory-scoped: this must stay in the same
# CMakeLists.txt as test_bootloader, or the override is silently dropped.
set_source_files_properties(
    ${REPO_ROOT}/platform/drivers/flash/flash.c
    PROPERTIES
    COMPILE_DEFINITIONS "Flash_Write=Flash_Write_impl"
    COMPILE_OPTIONS "-include;${REPO_ROOT}/tests/bootloader/memcpy_override.h"
)
