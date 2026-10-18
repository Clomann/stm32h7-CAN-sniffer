add_library(test_flash_memory STATIC
    ${REPO_ROOT}/tests/common/flash_sim/TestFlashMemory.c
)
target_include_directories(test_flash_memory PUBLIC
    ${REPO_ROOT}/tests/common/flash_sim
)
