# ===== app =====

add_library(app STATIC
    ${REPO_ROOT}/tests/app/CanLogManager/test_CanLogManager.c
    ${REPO_ROOT}/tests/app/CanLogManager/stubs/CanAbs.c
    ${REPO_ROOT}/tests/app/CanLogManager/stubs/fs_custom.c
    ${REPO_ROOT}/tests/app/CanLogManager/stubs/fdcan_msg_port.c
    ${REPO_ROOT}/tests/app/CanLogManager/stubs/ff.c
    ${REPO_ROOT}/tests/app/CanLogManager/stubs/FileHandler.c
    ${REPO_ROOT}/tests/app/CanLogManager/stubs/instrumentation.c
    ${REPO_ROOT}/tests/app/Common/test_ErrorRecorder.c
    ${REPO_ROOT}/tests/app/Common/test_SequenceChecker.c
    ${REPO_ROOT}/app/services/logging/CanLogBuffer.c
    ${REPO_ROOT}/app/services/logging/CanLogManager.c
    ${REPO_ROOT}/app/services/logging/ErrorRecorder.c
    ${REPO_ROOT}/app/services/logging/RuntimeChecks.c
    ${REPO_ROOT}/platform/Common/Src/SequenceChecker.c
    ${REPO_ROOT}/libs/coreJSON/source/core_json.c
)

target_include_directories(app PUBLIC
    ${REPO_ROOT}/tests/app/CanLogManager/stubs/
    ${REPO_ROOT}/tests/app/CanLogManager
    ${REPO_ROOT}/tests/app/Common
    ${REPO_ROOT}/tests/app
    ${REPO_ROOT}/app/services/config
    ${REPO_ROOT}/app/services/logging
    ${REPO_ROOT}/app/services/storage
    ${REPO_ROOT}/platform/Common/Inc
    ${REPO_ROOT}/app/cores/cm7/Inc
    ${REPO_ROOT}/platform/board/stm32h745/cm7/Inc
    ${REPO_ROOT}/libs/ff15a/source
    ${REPO_ROOT}/platform/drivers
    ${REPO_ROOT}/platform/drivers/CanAbs
    ${REPO_ROOT}/platform/drivers/comm/CommManager
    ${REPO_ROOT}/platform/drivers/comm/CommHandle
    ${REPO_ROOT}/platform/ports
    ${REPO_ROOT}/app/services/http/inc
    ${REPO_ROOT}/libs/coreJSON/source/include
)

target_link_libraries(app PRIVATE unity lwrb)
target_link_libraries(app PUBLIC test_target_cm7)

add_unity_test(NAME APP_Test TARGET test_app
    SOURCES test_app.c
    LIBS    app
)

# ===== iap =====

add_unity_test(NAME IAP_Test TARGET test_iap
    SOURCES
        ${REPO_ROOT}/tests/app/InAppProgramming/test_iap.c
        ${REPO_ROOT}/tests/app/InAppProgramming/stubs/RamFlashSim.c
        ${REPO_ROOT}/app/services/iap/ingest/UpdateIngestPipeline.c
        ${REPO_ROOT}/app/services/iap/ingest/IapIngestAdapter.c
        ${REPO_ROOT}/app/services/iap/IapWriter.c
        ${REPO_ROOT}/app/services/iap/ingest/UpdateIngestRegistry.c
    LIBS
        test_flash_memory
    INCLUDES
        ${REPO_ROOT}/tests/app/InAppProgramming/stubs
        ${REPO_ROOT}/tests/common/flash_sim
        ${REPO_ROOT}/app/services/iap
        ${REPO_ROOT}/app/services/iap/ingest
        ${REPO_ROOT}/platform/drivers/flash
    DEFINES
        IAP_TEST_IMAGE_PATH="${REPO_ROOT}/tests/app/InAppProgramming/artifacts/SPI_FullDuplex_ComDMA_CM7_app-signed-encrypted-padded.bin"
)
