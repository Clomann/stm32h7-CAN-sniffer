#pragma once

#include <stddef.h>
#include <stdint.h>

#include "CommFactory.h"

/* Ethernet MAC + lwIP + HTTP server as one CommDriver (DRIVER_ETHERNET).
 * init brings up lwIP, the netif, the echo server and httpd; ETH_Poll() does
 * one round of RX, lwIP timers, link/DHCP handling and mDNS. send, read and
 * ioctl are not supported: traffic is started from the network side. */

comm_status_t ETH_CreateDriver(
    CommDriver *drv,
    const void *cfg,
    size_t cfg_size,
    uint8_t *tx,
    uint8_t *rx
) COMM_FACTORY_USED_ATTR;

void ETH_Poll(CommDriver *drv);
