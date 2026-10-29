set(DRIVERS_BASE ${CMAKE_CURRENT_LIST_DIR})

# Sources
list(APPEND sources_SRCS
    ${CMAKE_CURRENT_LIST_DIR}/flash/flash.c
    ${CMAKE_CURRENT_LIST_DIR}/spi/spi.c
    ${CMAKE_CURRENT_LIST_DIR}/spi/Spi_Cmds.c
    ${CMAKE_CURRENT_LIST_DIR}/SpiAbs/SpiAbs.c
    ${CMAKE_CURRENT_LIST_DIR}/SpiAbs/SpiAbsHooks.c
    ${CMAKE_CURRENT_LIST_DIR}/CanAbs/CanAbs.c 
    ${CMAKE_CURRENT_LIST_DIR}/eth/eth.c
    ${CMAKE_CURRENT_LIST_DIR}/EthAbs/EthAbs.c
    ${CMAKE_CURRENT_LIST_DIR}/comm/CommManager/CommManager.c 
    ${CMAKE_CURRENT_LIST_DIR}/comm/CommManager/CommFactory.c 
    ${CMAKE_CURRENT_LIST_DIR}/comm/Channel/Channel.c
    ${CMAKE_CURRENT_LIST_DIR}/fdcan/fdcan.c
    ${CMAKE_CURRENT_LIST_DIR}/fdcan/fdcan_utils.c
    ${CMAKE_CURRENT_LIST_DIR}/timer/timer.c
    ${CMAKE_CURRENT_LIST_DIR}/gpio/gpio.c
)

# Include directories
list(APPEND include_path_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/
    ${CMAKE_CURRENT_LIST_DIR}/flash
    ${CMAKE_CURRENT_LIST_DIR}/spi
    ${CMAKE_CURRENT_LIST_DIR}/SpiAbs
    ${CMAKE_CURRENT_LIST_DIR}/CanAbs
    ${CMAKE_CURRENT_LIST_DIR}/eth
    ${CMAKE_CURRENT_LIST_DIR}/EthAbs
    ${CMAKE_CURRENT_LIST_DIR}/comm/CommHandle
    ${CMAKE_CURRENT_LIST_DIR}/comm/CommManager
    ${CMAKE_CURRENT_LIST_DIR}/comm/Channel
    ${CMAKE_CURRENT_LIST_DIR}/fdcan
    ${CMAKE_CURRENT_LIST_DIR}/timer
    ${CMAKE_CURRENT_LIST_DIR}/gpio
)

# Send the final list to the parent scope
set(sources_SRCS "${sources_SRCS}" PARENT_SCOPE)
set(include_path_DIRS "${include_path_DIRS}" PARENT_SCOPE)
