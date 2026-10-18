/*
 * Test-side view of the fake Ethernet MAC/PHY (fake_eth_hal.c) and the fake
 * tick (hal_stubs.c).
 *
 * The fake replaces stm32h7xx_hal_eth.c below ethernetif.c. Frames the test
 * injects land in the RX descriptor ring as if written by the ETH DMA; frames
 * the stack transmits are captured in a FIFO the test pops from.
 */
#ifndef TEST_ETH_WIRE_H
#define TEST_ETH_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Largest frame the capture FIFO stores (Ethernet header + 1500 B payload). */
#define TEST_ETH_MAX_FRAME_LEN 1536U

/* Puts MAC, PHY and capture FIFO back to power-on state. Link stays as set. */
void test_eth_reset(void);

/* PHY link state as reported through the faked MDIO registers. */
void test_eth_set_link(bool up);

/*
 * DMA side of reception: copies the frame into the next DMA-owned RX
 * descriptor(s) and raises the RX interrupt callback.
 * Returns false if the MAC is stopped or no descriptor is available (the
 * frame is dropped, as the real DMA would on RBU).
 */
bool test_eth_inject_frame(const uint8_t *frame, size_t len);

/* Frames written by the DMA that the driver has not read yet. */
uint32_t test_eth_rx_pending(void);

/* Frames dropped because the MAC was stopped or the RX ring was full. */
uint32_t test_eth_rx_dropped(void);

/* Pops the oldest transmitted frame into buf. Returns its length, 0 if none. */
size_t test_eth_pop_tx_frame(uint8_t *buf, size_t cap);

/* Number of transmitted frames waiting in the capture FIFO. */
uint32_t test_eth_tx_pending(void);

/* Drops all captured frames. */
void test_eth_clear_tx(void);

/* Fake HAL_GetTick(). */
uint32_t test_eth_tick(void);
void test_eth_tick_advance(uint32_t ms);
/*
 * Free-running mode: every HAL_GetTick() call advances the tick by 1 ms.
 * Needed while code busy-waits on the tick (LAN8742_Init waits 2 s).
 */
void test_eth_tick_free_running(bool enable);

#endif /* TEST_ETH_WIRE_H */
