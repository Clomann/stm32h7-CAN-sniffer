add_library(spi STATIC
    ${REPO_ROOT}/tests/spi/stubs/SpiAbs.c
    ${REPO_ROOT}/platform/drivers/spi/spi.c
    ${REPO_ROOT}/tests/spi/stubs/Spi_Cmds.c
)

target_include_directories(spi PUBLIC
    ${REPO_ROOT}/app/cores/cm7/Inc
    ${REPO_ROOT}/platform/board/stm32h745/cm7/Inc
    ${REPO_ROOT}/platform/Common/Inc
    ${REPO_ROOT}/tests/spi/stubs
    ${REPO_ROOT}/platform/drivers
    ${REPO_ROOT}/platform/drivers/spi
    ${REPO_ROOT}/platform/drivers/comm/CommManager
    ${REPO_ROOT}/platform/drivers/comm/CommHandle
)

target_include_directories(spi SYSTEM PUBLIC
    ${REPO_ROOT}/libs/STM32_HAL/STM32H7/Drivers/STM32H7xx_HAL_Driver/Inc
    ${REPO_ROOT}/libs/STM32_HAL/STM32H7/Drivers/BSP/STM32H7xx_Nucleo
    ${REPO_ROOT}/libs/STM32_HAL/STM32H7/Drivers/CMSIS/Device/ST/STM32H7xx/Include/
    ${REPO_ROOT}/libs/STM32_HAL/STM32H7/Drivers/CMSIS/Core/Include/
)

target_link_libraries(spi PUBLIC test_target_cm7)

add_unity_test(NAME SPI_Test TARGET test_spi
    SOURCES test_spi.c
    LIBS    spi
)
