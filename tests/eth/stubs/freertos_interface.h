/*
 * Shadow of middleware/freertos/freertos_interface.h for the host build.
 *
 * main.h includes it; the network code itself uses no FreeRTOS API (it runs
 * NO_SYS). Only FreeRTOSConfig.h is needed, for the IRQ priorities in
 * nvic_irg_config.h.
 */
#pragma once

#include "FreeRTOSConfig.h"
