add_library(fdcan STATIC
    ${REPO_ROOT}/platform/drivers/fdcan/fdcan_utils.c
)

target_include_directories(fdcan PUBLIC
    ${REPO_ROOT}/platform/drivers
    ${REPO_ROOT}/platform/drivers/fdcan
)

add_unity_test(NAME FDCAN_Test TARGET test_fdcan
    SOURCES test_fdcan.c
    LIBS    fdcan
)
