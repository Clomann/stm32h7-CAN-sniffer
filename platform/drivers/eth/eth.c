#include "eth.h"

#include "lwip.h"
#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "tcp_echoserver.h"
#include "ethernetif.h"
#include "app_ethernet.h"
#include "app_mdns.h"
#include "http_cgi_ssi.h"

static comm_status_t ETH_Init(CommDriver *drv)
{
    lwip_init();

    /* The netif lives in lwip.c; the driver instance points to it. */
    drv->instance = MX_LWIP_Init();

    tcp_echoserver_init();
    http_server_init();

    return COMM_SUCCESS;
}

static comm_status_t ETH_Send(CommDriver *drv, const void *msg)
{
    (void)drv;
    (void)msg;
    return COMM_ERROR;
}

static comm_status_t ETH_Read(CommDriver *drv, void *data, uint32_t RxFifo0ITs)
{
    (void)drv;
    (void)data;
    (void)RxFifo0ITs;
    return COMM_ERROR;
}

static comm_status_t ETH_Ioctl(CommDriver *drv, int cmd, void *argument)
{
    (void)drv;
    (void)cmd;
    (void)argument;
    return COMM_ERROR;
}

static CommInterface EthInterface = {
    .init  = ETH_Init,
    .send  = ETH_Send,
    .read  = ETH_Read,
    .ioctl = ETH_Ioctl,
};

comm_status_t ETH_CreateDriver(
    CommDriver *drv,
    const void *cfg,
    size_t cfg_size,
    uint8_t *tx,
    uint8_t *rx
)
{
    (void)cfg_size;

    drv->config        = (CommDriverConfigType *)cfg;
    drv->instance      = NULL;
    drv->interface     = &EthInterface;
    drv->protocol      = DRIVER_ETHERNET;
    drv->TxFrameBuffer = tx;
    drv->RxFrameBuffer = rx;
    drv->state         = DRIVER_STATE_INITIALIZED;

    return COMM_SUCCESS;
}

COMM_REGISTER_DRIVER(DRIVER_ETHERNET, ETH_CreateDriver);

void ETH_Poll(CommDriver *drv)
{
    struct netif *netif = (struct netif *)drv->instance;

    /* Read a received packet from the Ethernet buffers and send it
        to the lwIP for handling */
    ethernetif_input(netif);

    /* Handle timeouts */
    sys_check_timeouts();

#if LWIP_NETIF_LINK_CALLBACK
    Ethernet_Link_Periodic_Handle(netif);
#endif

#if LWIP_DHCP
    DHCP_Periodic_Handle(netif);
#endif

    app_mdns_poll(netif);
}
