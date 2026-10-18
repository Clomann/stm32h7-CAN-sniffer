/*
 * Shadow of the lwIP port's arch/cc.h for the host build.
 *
 * - The port's LWIP_PLATFORM_ASSERT only prints and continues. In tests a
 *   failed lwIP assertion must fail the test instead.
 * - ethernetif.c asserts every RxBuff_t in RX_POOL is 32-byte aligned. On the
 *   target the linker script provides that (.Rx_PoolSection at 0x30000400);
 *   the attribute ethernetif.c puts on its redeclaration of the pool is not
 *   honoured by clang. Align lwIP's static memory arrays instead.
 */
#ifndef TEST_ETH_ARCH_CC_H
#define TEST_ETH_ARCH_CC_H

#include_next "arch/cc.h"

void test_eth_lwip_assert(const char *msg, int line, const char *file);

#undef LWIP_PLATFORM_ASSERT
#define LWIP_PLATFORM_ASSERT(x) test_eth_lwip_assert((x), __LINE__, __FILE__)

#define LWIP_DECLARE_MEMORY_ALIGNED(variable_name, size)                       \
    u8_t variable_name[LWIP_MEM_ALIGN_BUFFER(size)] __attribute__((aligned(32)))

#endif /* TEST_ETH_ARCH_CC_H */
