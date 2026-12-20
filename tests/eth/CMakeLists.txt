# Host harness for the Ethernet/lwIP/HTTP stack.
#
# Production code from app/services/http, lwIP and the LAN8742 PHY driver is
# compiled unchanged, including EthAppPortApp.c, the application side of the
# web code's port. Only the ETH MAC (HAL_ETH_*), the tick, and the application
# and CAN driver functions EthAppPortApp.c calls are replaced by test code.

set(STM32H7_DIR ${REPO_ROOT}/libs/STM32_HAL/STM32H7)
set(LWIP_DIR    ${STM32H7_DIR}/Middlewares/Third_Party/LwIP)
set(HTTP_DIR    ${REPO_ROOT}/app/services/http)

# Same lwIP sources as the CM7 firmware (libs/CMakeLists.txt)
set(eth_lwip_SRCS
    ${LWIP_DIR}/src/core/ipv4/autoip.c
    ${LWIP_DIR}/src/core/ipv4/dhcp.c
    ${LWIP_DIR}/src/core/ipv4/etharp.c
    ${LWIP_DIR}/src/core/ipv4/icmp.c
    ${LWIP_DIR}/src/core/ipv4/igmp.c
    ${LWIP_DIR}/src/core/ipv4/ip4_addr.c
    ${LWIP_DIR}/src/core/ipv4/ip4_frag.c
    ${LWIP_DIR}/src/core/ipv4/ip4.c
    ${LWIP_DIR}/src/apps/mdns/mdns.c
    ${LWIP_DIR}/src/apps/http/httpd.c
    ${LWIP_DIR}/src/apps/http/fs.c
    ${LWIP_DIR}/src/netif/ethernet.c
    ${LWIP_DIR}/src/core/altcp_alloc.c
    ${LWIP_DIR}/src/core/altcp_tcp.c
    ${LWIP_DIR}/src/core/altcp.c
    ${LWIP_DIR}/src/core/def.c
    ${LWIP_DIR}/src/core/dns.c
    ${LWIP_DIR}/src/core/inet_chksum.c
    ${LWIP_DIR}/src/core/init.c
    ${LWIP_DIR}/src/core/ip.c
    ${LWIP_DIR}/src/core/mem.c
    ${LWIP_DIR}/src/core/memp.c
    ${LWIP_DIR}/src/core/netif.c
    ${LWIP_DIR}/src/core/pbuf.c
    ${LWIP_DIR}/src/core/raw.c
    ${LWIP_DIR}/src/core/stats.c
    ${LWIP_DIR}/src/core/sys.c
    ${LWIP_DIR}/src/core/tcp_in.c
    ${LWIP_DIR}/src/core/tcp_out.c
    ${LWIP_DIR}/src/core/tcp.c
    ${LWIP_DIR}/src/core/timeouts.c
    ${LWIP_DIR}/src/core/udp.c
    ${STM32H7_DIR}/Drivers/BSP/Components/lan8742/lan8742.c
)

# Vendored code: keep its warnings out of the test build, as the firmware does.
set_source_files_properties(${eth_lwip_SRCS} PROPERTIES COMPILE_OPTIONS "-w")

add_library(eth STATIC
    ${eth_lwip_SRCS}

    # Production code under test
    ${REPO_ROOT}/platform/drivers/eth/eth.c
    ${REPO_ROOT}/platform/drivers/EthAbs/EthAbs.c
    ${REPO_ROOT}/platform/drivers/comm/CommManager/CommManager.c
    ${REPO_ROOT}/platform/drivers/comm/Channel/Channel.c
    ${HTTP_DIR}/WebInterface.c
    ${HTTP_DIR}/src/app_ethernet.c
    ${HTTP_DIR}/src/app_mdns.c
    ${HTTP_DIR}/src/ethernetif.c
    ${HTTP_DIR}/src/fs_custom.c
    ${HTTP_DIR}/src/fs_custom_api.c
    ${HTTP_DIR}/src/fs_custom_form.c
    ${HTTP_DIR}/src/fs_custom_iap.c
    ${HTTP_DIR}/src/fs_custom_json.c
    ${HTTP_DIR}/src/fs_custom_logger.c
    ${HTTP_DIR}/src/fs_custom_logs.c
    ${HTTP_DIR}/src/httpd_cgi_ssi.c
    ${HTTP_DIR}/src/httpd_post.c
    ${HTTP_DIR}/src/httpd_settings.c
    ${HTTP_DIR}/src/lwip.c
    ${HTTP_DIR}/src/NetChunk.c
    ${HTTP_DIR}/src/NetMsg.c
    ${HTTP_DIR}/src/NetRequest.c
    ${HTTP_DIR}/src/EthAppPortNet.c
    ${HTTP_DIR}/src/tcp_echoserver.c
    ${REPO_ROOT}/app/cores/cm7/Src/EthAppPortApp.c
    ${REPO_ROOT}/app/services/config/SettingsHandler.c
    ${REPO_ROOT}/libs/coreJSON/source/core_json.c

    # Test doubles
    ${CMAKE_CURRENT_SOURCE_DIR}/stubs/fake_eth_hal.c
    ${CMAKE_CURRENT_SOURCE_DIR}/stubs/hal_stubs.c
    ${CMAKE_CURRENT_SOURCE_DIR}/stubs/app_stubs.c
    ${CMAKE_CURRENT_SOURCE_DIR}/stubs/comm_stubs.c
)

# stubs/ first: its shadow headers (core_cm7.h, arch/cc.h, freertos_interface.h,
# build_manifest.h) must win over the real ones further down the search path.
target_include_directories(eth PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/stubs
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${HTTP_DIR}
    ${HTTP_DIR}/inc
    ${HTTP_DIR}/src
    ${HTTP_DIR}/fs
    ${REPO_ROOT}/app/services/config
    ${REPO_ROOT}/app/services/logging
    ${REPO_ROOT}/app/services/storage
    ${REPO_ROOT}/adapters/fatfs_sd
    ${REPO_ROOT}/middleware/Sd
    ${REPO_ROOT}/app/services/iap
    ${REPO_ROOT}/app/services/iap/ingest
    ${REPO_ROOT}/app/cores/cm7/Inc
    ${REPO_ROOT}/platform/board/stm32h745/cm7/Inc
    ${REPO_ROOT}/platform/Common/Inc
    ${REPO_ROOT}/platform/drivers
    ${REPO_ROOT}/platform/drivers/fdcan
    ${REPO_ROOT}/platform/drivers/CanAbs
    ${REPO_ROOT}/platform/ports
    ${REPO_ROOT}/platform/drivers/eth
    ${REPO_ROOT}/platform/drivers/EthAbs
    ${REPO_ROOT}/platform/drivers/comm/CommManager
    ${REPO_ROOT}/platform/drivers/comm/CommHandle
    ${REPO_ROOT}/platform/drivers/comm/Channel
    ${REPO_ROOT}/middleware/freertos
    ${REPO_ROOT}/libs/coreJSON/source/include
    ${REPO_ROOT}/libs/ff15a/source
)

target_include_directories(eth SYSTEM PUBLIC
    ${STM32H7_DIR}/Drivers/STM32H7xx_HAL_Driver/Inc
    ${STM32H7_DIR}/Drivers/CMSIS/Device/ST/STM32H7xx/Include
    ${STM32H7_DIR}/Drivers/CMSIS/Include
    ${STM32H7_DIR}/Drivers/BSP/STM32H7xx_Nucleo
    ${STM32H7_DIR}/Drivers/BSP/Components/Common
    ${STM32H7_DIR}/Drivers/BSP/Components/lan8742
    ${LWIP_DIR}/src/include
    ${LWIP_DIR}/system
    ${LWIP_DIR}/src/include/lwip
    ${LWIP_DIR}/src/include/lwip/apps
)

# Firmware symbols that matter for this code (root CMakeLists.txt, symbols_SYMB).
# TARGET_STM32H7 stays undefined: memory_sections.h then drops the linker
# section attributes.
target_compile_definitions(eth PUBLIC
    LWIP_HEAP_SIZE=0x1afe8
    MAKEFS_SUPPORT_DEFLATE=1
    LWIP_HTTPD_SSI_BY_FILE_EXTENSION=1
)

# lwipopts.h sets MEM_ALIGNMENT 4, right for 32-bit pointers on the Cortex-M7.
# On the 64-bit host lwIP's pool and heap headers hold 8-byte pointers at
# 4-byte aligned addresses, which UBSan reports. That is a host artefact, so
# only the alignment check is dropped; all other sanitizer checks stay on.
if(TESTS_ENABLE_SANITIZERS)
    target_compile_options(eth PUBLIC -fno-sanitize=alignment)
endif()

target_link_libraries(eth PUBLIC test_target_cm7)
target_link_libraries(eth PRIVATE unity)

add_unity_test(NAME ETH_Test TARGET test_eth
    SOURCES
        test_eth.c
        eth_frames.c
        tcp_peer.c
    LIBS
        eth
)
