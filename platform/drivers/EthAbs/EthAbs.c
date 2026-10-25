#include "EthAbs.h"

#include "CommManager.h"
#include "eth.h"

static CommDriver Eth1Driver;

comm_status_t EthAbs_Init(void)
{
    comm_status_t res;

    Eth1Driver.protocol = DRIVER_ETHERNET;

    res = CommManager_Init(&Eth1Driver, NULL, 0U, NULL, NULL);

    if (COMM_SUCCESS != res)
    {
        return res;
    }

    return Eth1Driver.interface->init(&Eth1Driver);
}

void EthAbs_Poll(void)
{
    ETH_Poll(&Eth1Driver);
}
