#pragma once

#include "CommTypes.h"

/* Owns the Ethernet CommDriver. Init once, then poll from the task that owns
 * the network stack (Core0Task0 today). */
comm_status_t EthAbs_Init(void);
void EthAbs_Poll(void);
