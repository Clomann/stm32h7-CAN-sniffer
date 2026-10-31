#include "NetMsg.h"

#include "memory_sections.h"

/* RAM_D2 is full; the channel is CPU-only, so it lives in DTCM. Not
 * zero-initialised (NOLOAD): NetMsg_Init() must run before the first send. */
ChannelType NetMsg_NetToApp RAM_DTC_SECTION;

void NetMsg_Init(void)
{
    Channel_Init(&NetMsg_NetToApp);
}
