/*
 * COMM_REGISTER_DRIVER is empty under UNIT_TEST (there is no comm_factory
 * linker section on the host), so the factory lookup is replaced: it knows
 * only the Ethernet driver. EthAbs_Init() still goes through the real
 * CommManager_Init().
 */
#include <stddef.h>

#include "CommFactory.h"
#include "eth.h"

const CommFactoryEntry *CommFactory_Find(CommProtocolType key)
{
    static const CommFactoryEntry EthEntry = {
        DRIVER_ETHERNET,
        ETH_CreateDriver,
    };

    return (DRIVER_ETHERNET == key) ? &EthEntry : NULL;
}
