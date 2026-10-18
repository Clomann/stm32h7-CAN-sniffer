/*
 * HAL, CMSIS-adjacent and linker-provided symbols the network code needs on
 * the host, apart from the ETH MAC itself (fake_eth_hal.c).
 */
#include <stdio.h>

#include <sanitizer/common_interface_defs.h>

#include "unity.h"

#include "main.h"
#include "lwipopts.h"

#include "test_eth_wire.h"

/* The firmware linker script reserves LWIP_HEAP_SIZE bytes in RAM_D2 and
 * exports its bounds. lwIP places the heap control blocks at both ends, so
 * leave room past MEM_SIZE. */
uint8_t __lwip_heap_start[LWIP_HEAP_SIZE + 64U] __attribute__((aligned(32)));
uint8_t __lwip_heap_end[1];

static uint32_t TestTick;
static bool TestTickFreeRunning;

uint32_t HAL_GetTick(void)
{
    if (TestTickFreeRunning)
    {
        TestTick++;
    }
    return TestTick;
}

void HAL_Delay(uint32_t Delay)
{
    TestTick += Delay;
}

uint32_t test_eth_tick(void)
{
    return TestTick;
}

void test_eth_tick_advance(uint32_t ms)
{
    TestTick += ms;
}

void test_eth_tick_free_running(bool enable)
{
    TestTickFreeRunning = enable;
}

void HAL_GPIO_Init(GPIO_TypeDef *GPIOx, GPIO_InitTypeDef *GPIO_Init)
{
    (void)GPIOx;
    (void)GPIO_Init;
}

void HAL_GPIO_DeInit(GPIO_TypeDef *GPIOx, uint32_t GPIO_Pin)
{
    (void)GPIOx;
    (void)GPIO_Pin;
}

void HAL_NVIC_SetPriority(
    IRQn_Type IRQn,
    uint32_t PreemptPriority,
    uint32_t SubPriority
)
{
    (void)IRQn;
    (void)PreemptPriority;
    (void)SubPriority;
}

void HAL_NVIC_EnableIRQ(IRQn_Type IRQn)
{
    (void)IRQn;
}

void HAL_NVIC_DisableIRQ(IRQn_Type IRQn)
{
    (void)IRQn;
}

void Error_Handler(void)
{
    TEST_FAIL_MESSAGE("Error_Handler() called");
}

void test_eth_lwip_assert(const char *msg, int line, const char *file)
{
    char text[256];

    (void)snprintf(
        text,
        sizeof(text),
        "lwIP assert \"%s\" at %s:%d",
        msg,
        file,
        line
    );
    __sanitizer_print_stack_trace();
    TEST_FAIL_MESSAGE(text);
}
