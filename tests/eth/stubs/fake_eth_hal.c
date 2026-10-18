/*
 * Fake ETH MAC + MDIO, replacing stm32h7xx_hal_eth.c for the host build.
 *
 * The RX side follows the real HAL closely, because ethernetif.c depends on
 * its call sequence (RX_POOL accounting, RxAllocStatus recovery):
 *   - HAL_ETH_Start_IT() arms all ETH_RX_DESC_CNT descriptors, taking one
 *     buffer each via HAL_ETH_RxAllocateCallback() (ETH_UpdateDescriptor).
 *   - HAL_ETH_ReadData() walks descriptors released by the DMA, hands each
 *     buffer to HAL_ETH_RxLinkCallback(), then re-arms what it consumed.
 * Descriptors are a private array here instead of ETH_DMADescTypeDef: the real
 * descriptors store buffer addresses as uint32_t, which cannot hold a 64-bit
 * host pointer.
 *
 * TX completes immediately: HAL_ETH_Transmit_IT() copies the buffer chain
 * into the capture FIFO, HAL_ETH_ReleaseTxPacket() then frees every in-flight
 * packet through HAL_ETH_TxFreeCallback().
 *
 * The PHY is the real lan8742.c; only its MDIO registers are served here.
 */
#include <string.h>

#include "stm32h7xx_hal.h"
#include "lan8742.h"

#include "test_eth_wire.h"

#define FAKE_PHY_ADDR        0U
#define FAKE_TX_FIFO_DEPTH   64U
#define FAKE_RX_DESC_NEXT(i) (((i) + 1U) % ETH_RX_DESC_CNT)

typedef struct
{
    uint8_t *buff; /* attached buffer, NULL if allocation failed */
    bool dma_owned; /* armed: the DMA may write into it */
    bool first; /* written by the DMA: first buffer of a frame */
    bool last; /* written by the DMA: last buffer of a frame */
    uint32_t frame_len; /* total frame length, valid when last is set */
} FakeRxDescType;

typedef struct
{
    uint8_t data[TEST_ETH_MAX_FRAME_LEN];
    size_t len;
} FakeTxFrameType;

static struct
{
    bool link_up;

    /* RX ring */
    FakeRxDescType rx_desc[ETH_RX_DESC_CNT];
    uint32_t rx_desc_idx; /* next descriptor the driver reads */
    uint32_t rx_build_idx; /* next descriptor to (re-)arm */
    uint32_t rx_build_cnt; /* descriptors waiting to be (re-)armed */
    uint32_t rx_dma_idx; /* next descriptor the DMA writes */
    void *rx_start; /* frame being linked by HAL_ETH_RxLinkCallback */
    void *rx_end;
    uint32_t rx_data_len;
    uint32_t rx_pending; /* frames written, not yet read */
    uint32_t rx_dropped;

    /* TX */
    void *tx_inflight[ETH_TX_DESC_CNT];
    uint32_t tx_inflight_cnt;
    FakeTxFrameType tx_fifo[FAKE_TX_FIFO_DEPTH];
    uint32_t tx_head;
    uint32_t tx_count;

    ETH_MACConfigTypeDef mac_config;
    uint8_t mac_addr[6];
    uint32_t rx_buff_len;
} fake;

void test_eth_reset(void)
{
    bool link_up = fake.link_up;

    memset(&fake, 0, sizeof(fake));
    fake.link_up = link_up;
}

void test_eth_set_link(bool up)
{
    fake.link_up = up;
}

uint32_t test_eth_rx_pending(void)
{
    return fake.rx_pending;
}

uint32_t test_eth_rx_dropped(void)
{
    return fake.rx_dropped;
}

uint32_t test_eth_tx_pending(void)
{
    return fake.tx_count;
}

void test_eth_clear_tx(void)
{
    fake.tx_head  = 0U;
    fake.tx_count = 0U;
}

size_t test_eth_pop_tx_frame(uint8_t *buf, size_t cap)
{
    FakeTxFrameType *frame;
    size_t len;

    if (fake.tx_count == 0U)
    {
        return 0U;
    }

    frame = &fake.tx_fifo[fake.tx_head];
    len   = (frame->len < cap) ? frame->len : cap;
    memcpy(buf, frame->data, len);

    fake.tx_head = (fake.tx_head + 1U) % FAKE_TX_FIFO_DEPTH;
    fake.tx_count--;

    return frame->len;
}

/* ETH_UpdateDescriptor() of the real HAL. */
static void FakeEth_UpdateDescriptors(void)
{
    uint32_t idx   = fake.rx_build_idx;
    uint32_t count = fake.rx_build_cnt;
    bool alloc_ok  = true;

    while ((count > 0U) && alloc_ok)
    {
        FakeRxDescType *desc = &fake.rx_desc[idx];

        if (desc->buff == NULL)
        {
            uint8_t *buff = NULL;

            HAL_ETH_RxAllocateCallback(&buff);
            if (buff == NULL)
            {
                alloc_ok = false;
            }
            else
            {
                desc->buff = buff;
            }
        }

        if (alloc_ok)
        {
            desc->dma_owned = true;
            desc->first     = false;
            desc->last      = false;
            idx             = FAKE_RX_DESC_NEXT(idx);
            count--;
        }
    }

    if (fake.rx_build_cnt != count)
    {
        fake.rx_build_idx = idx;
        fake.rx_build_cnt = count;
    }
}

bool test_eth_inject_frame(const uint8_t *frame, size_t len)
{
    extern ETH_HandleTypeDef heth;
    uint32_t buffers;
    uint32_t idx;
    size_t offset = 0U;

    if ((heth.gState != HAL_ETH_STATE_STARTED) || (len == 0U))
    {
        fake.rx_dropped++;
        return false;
    }

    buffers = (uint32_t)((len + fake.rx_buff_len - 1U) / fake.rx_buff_len);

    /* The DMA needs a run of armed descriptors for the whole frame. */
    idx = fake.rx_dma_idx;
    for (uint32_t i = 0U; i < buffers; i++)
    {
        if (!fake.rx_desc[idx].dma_owned)
        {
            fake.rx_dropped++;
            return false;
        }
        idx = FAKE_RX_DESC_NEXT(idx);
    }

    for (uint32_t i = 0U; i < buffers; i++)
    {
        FakeRxDescType *desc = &fake.rx_desc[fake.rx_dma_idx];
        size_t chunk         = len - offset;

        if (chunk > fake.rx_buff_len)
        {
            chunk = fake.rx_buff_len;
        }

        memcpy(desc->buff, &frame[offset], chunk);
        offset += chunk;

        desc->dma_owned = false;
        desc->first     = (i == 0U);
        desc->last      = (i == (buffers - 1U));
        desc->frame_len = (uint32_t)len;

        fake.rx_dma_idx = FAKE_RX_DESC_NEXT(fake.rx_dma_idx);
    }

    fake.rx_pending++;

    /* What the ETH IRQ handler would do on RI. */
    HAL_ETH_RxCpltCallback(&heth);

    return true;
}

HAL_StatusTypeDef HAL_ETH_Init(ETH_HandleTypeDef *heth)
{
    /* The real HAL copies the MAC address into registers here; the pointer
     * (to a stack array in low_level_init) is not valid afterwards. */
    memcpy(fake.mac_addr, heth->Init.MACAddr, sizeof(fake.mac_addr));
    fake.rx_buff_len = heth->Init.RxBuffLen;

    memset(fake.rx_desc, 0, sizeof(fake.rx_desc));
    fake.rx_desc_idx  = 0U;
    fake.rx_build_idx = 0U;
    fake.rx_build_cnt = 0U;
    fake.rx_dma_idx   = 0U;

    heth->gState = HAL_ETH_STATE_READY;

    return HAL_OK;
}

HAL_StatusTypeDef HAL_ETH_Start_IT(ETH_HandleTypeDef *heth)
{
    if (heth->gState != HAL_ETH_STATE_READY)
    {
        return HAL_ERROR;
    }

    fake.rx_build_cnt = ETH_RX_DESC_CNT;
    FakeEth_UpdateDescriptors();

    heth->gState = HAL_ETH_STATE_STARTED;

    return HAL_OK;
}

HAL_StatusTypeDef HAL_ETH_Stop(ETH_HandleTypeDef *heth)
{
    if (heth->gState != HAL_ETH_STATE_STARTED)
    {
        return HAL_ERROR;
    }

    heth->gState = HAL_ETH_STATE_READY;

    return HAL_OK;
}

HAL_StatusTypeDef HAL_ETH_Stop_IT(ETH_HandleTypeDef *heth)
{
    return HAL_ETH_Stop(heth);
}

HAL_StatusTypeDef HAL_ETH_ReadData(ETH_HandleTypeDef *heth, void **pAppBuff)
{
    uint32_t idx          = fake.rx_desc_idx;
    uint32_t desc_cnt     = 0U;
    uint32_t desc_cnt_max = ETH_RX_DESC_CNT - fake.rx_build_cnt;
    bool data_ready       = false;

    if (pAppBuff == NULL)
    {
        return HAL_ERROR;
    }

    if (heth->gState != HAL_ETH_STATE_STARTED)
    {
        return HAL_ERROR;
    }

    while (!fake.rx_desc[idx].dma_owned && (desc_cnt < desc_cnt_max)
           && !data_ready)
    {
        FakeRxDescType *desc = &fake.rx_desc[idx];

        if (desc->first || (fake.rx_start != NULL))
        {
            uint32_t buff_len = fake.rx_buff_len;

            if (desc->first)
            {
                fake.rx_data_len = 0U;
            }

            if (desc->last)
            {
                buff_len   = desc->frame_len - fake.rx_data_len;
                data_ready = true;
            }

            HAL_ETH_RxLinkCallback(
                &fake.rx_start,
                &fake.rx_end,
                desc->buff,
                (uint16_t)buff_len
            );
            fake.rx_data_len += buff_len;
            desc->buff = NULL;
        }

        idx = FAKE_RX_DESC_NEXT(idx);
        desc_cnt++;
    }

    fake.rx_build_cnt += desc_cnt;
    if (fake.rx_build_cnt != 0U)
    {
        FakeEth_UpdateDescriptors();
    }

    fake.rx_desc_idx = idx;

    if (data_ready)
    {
        *pAppBuff     = fake.rx_start;
        fake.rx_start = NULL;
        fake.rx_pending--;
        return HAL_OK;
    }

    return HAL_ERROR;
}

HAL_StatusTypeDef
HAL_ETH_Transmit_IT(ETH_HandleTypeDef *heth, ETH_TxPacketConfig *pTxConfig)
{
    FakeTxFrameType *frame;
    uint32_t buffers = 0U;
    size_t len       = 0U;

    if (pTxConfig == NULL)
    {
        return HAL_ERROR;
    }

    if (heth->gState != HAL_ETH_STATE_STARTED)
    {
        return HAL_ERROR;
    }

    for (const ETH_BufferTypeDef *b = pTxConfig->TxBuffer; b != NULL;
         b                          = b->next)
    {
        buffers++;
    }

    /* ETH_Prepare_Tx_Descriptors() fails with BUSY without enough free
     * descriptors. */
    if ((fake.tx_inflight_cnt + buffers) > ETH_TX_DESC_CNT)
    {
        return HAL_ERROR;
    }

    if (fake.tx_count == FAKE_TX_FIFO_DEPTH)
    {
        /* Capture FIFO full: the test did not drain it. Let it fail loudly. */
        return HAL_ERROR;
    }

    frame = &fake.tx_fifo[(fake.tx_head + fake.tx_count) % FAKE_TX_FIFO_DEPTH];
    for (const ETH_BufferTypeDef *b = pTxConfig->TxBuffer; b != NULL;
         b                          = b->next)
    {
        if ((len + b->len) > sizeof(frame->data))
        {
            return HAL_ERROR;
        }
        memcpy(&frame->data[len], b->buffer, b->len);
        len += b->len;
    }

    if (len != pTxConfig->Length)
    {
        return HAL_ERROR;
    }

    frame->len = len;
    fake.tx_count++;

    fake.tx_inflight[fake.tx_inflight_cnt] = pTxConfig->pData;
    fake.tx_inflight_cnt++;

    return HAL_OK;
}

HAL_StatusTypeDef HAL_ETH_ReleaseTxPacket(ETH_HandleTypeDef *heth)
{
    (void)heth;

    for (uint32_t i = 0U; i < fake.tx_inflight_cnt; i++)
    {
        HAL_ETH_TxFreeCallback((uint32_t *)fake.tx_inflight[i]);
        fake.tx_inflight[i] = NULL;
    }
    fake.tx_inflight_cnt = 0U;

    return HAL_OK;
}

HAL_StatusTypeDef
HAL_ETH_GetMACConfig(ETH_HandleTypeDef *heth, ETH_MACConfigTypeDef *macconf)
{
    (void)heth;
    *macconf = fake.mac_config;
    return HAL_OK;
}

HAL_StatusTypeDef
HAL_ETH_SetMACConfig(ETH_HandleTypeDef *heth, ETH_MACConfigTypeDef *macconf)
{
    (void)heth;
    fake.mac_config = *macconf;
    return HAL_OK;
}

uint32_t HAL_ETH_GetDMAError(ETH_HandleTypeDef *heth)
{
    (void)heth;
    return 0U;
}

void HAL_ETH_SetMDIOClockRange(ETH_HandleTypeDef *heth)
{
    (void)heth;
}

/* LAN8742 registers: soft reset completes at once, auto-negotiation is on and
 * always settles at 100 Mbit/s full duplex while the link is up. */
HAL_StatusTypeDef HAL_ETH_ReadPHYRegister(
    ETH_HandleTypeDef *heth,
    uint32_t PHYAddr,
    uint32_t PHYReg,
    uint32_t *pRegValue
)
{
    (void)heth;

    if (PHYAddr != FAKE_PHY_ADDR)
    {
        return HAL_ERROR;
    }

    switch (PHYReg)
    {
    case LAN8742_SMR:
        *pRegValue = FAKE_PHY_ADDR;
        break;
    case LAN8742_BCR:
        *pRegValue = LAN8742_BCR_AUTONEGO_EN;
        break;
    case LAN8742_BSR:
        *pRegValue = fake.link_up ? LAN8742_BSR_LINK_STATUS : 0U;
        break;
    case LAN8742_PHYSCSR:
        *pRegValue =
            fake.link_up
                ? (LAN8742_PHYSCSR_AUTONEGO_DONE | LAN8742_PHYSCSR_100BTX_FD)
                : 0U;
        break;
    default:
        *pRegValue = 0U;
        break;
    }

    return HAL_OK;
}

HAL_StatusTypeDef HAL_ETH_WritePHYRegister(
    ETH_HandleTypeDef *heth,
    uint32_t PHYAddr,
    uint32_t PHYReg,
    uint32_t RegValue
)
{
    (void)heth;
    (void)PHYReg;
    (void)RegValue;

    return (PHYAddr == FAKE_PHY_ADDR) ? HAL_OK : HAL_ERROR;
}
