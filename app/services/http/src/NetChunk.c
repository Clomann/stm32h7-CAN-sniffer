#include "NetChunk.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "memory_sections.h"

/* The first id of each pool, and one past the last id. */
static const NetChunkIdType NetChunkPoolFirst[NET_CHUNK_POOL_COUNT + 1U] = {
    0U,
    NET_CHUNK_DOWNLOAD_COUNT,
};

_Static_assert(
    NET_CHUNK_DOWNLOAD_COUNT == NET_CHUNK_COUNT,
    "every chunk belongs to a pool"
);

/* RAM_D2 is full; the chunks are CPU-only (the SD driver copies into them),
 * so they live in DTCM. Not zero-initialised (NOLOAD): NetChunk_Init() clears
 * the state, the data needs none. */
static uint8_t NetChunkData[NET_CHUNK_COUNT][NET_CHUNK_SIZE] RAM_DTC_SECTION;

/* One writer per field: the application side only writes app_violations. */
static struct
{
    bool taken[NET_CHUNK_COUNT];
    NetChunkOwnerType owner[NET_CHUNK_COUNT];
    uint32_t web_violations;
    uint32_t app_violations;
} NetChunks RAM_DTC_SECTION;

/* The chunk is taken and owner holds it. */
static bool NetChunk_HeldBy(NetChunkIdType id, NetChunkOwnerType owner)
{
    return (id < NET_CHUNK_COUNT) && NetChunks.taken[id]
           && (owner == NetChunks.owner[id]);
}

void NetChunk_Init(void)
{
    memset(&NetChunks, 0, sizeof(NetChunks));
}

NetChunkIdType NetChunk_Take(NetChunkPoolType pool)
{
    if (pool >= NET_CHUNK_POOL_COUNT)
    {
        return NET_CHUNK_NONE;
    }

    for (NetChunkIdType id = NetChunkPoolFirst[pool];
         id < NetChunkPoolFirst[pool + 1U];
         id++)
    {
        if (!NetChunks.taken[id])
        {
            NetChunks.taken[id] = true;
            NetChunks.owner[id] = NET_CHUNK_OWNER_WEB;
            return id;
        }
    }

    return NET_CHUNK_NONE;
}

bool NetChunk_Lend(NetChunkIdType id)
{
    bool held;

    if (NET_CHUNK_NONE == id)
    {
        return true;
    }

    held = NetChunk_HeldBy(id, NET_CHUNK_OWNER_WEB);
    if (!held)
    {
        NetChunks.web_violations++;
        return false;
    }

    NetChunks.owner[id] = NET_CHUNK_OWNER_APP;
    return true;
}

bool NetChunk_TakeBack(NetChunkIdType id)
{
    bool lent;

    if (NET_CHUNK_NONE == id)
    {
        return true;
    }

    lent = NetChunk_HeldBy(id, NET_CHUNK_OWNER_APP);
    if (!lent)
    {
        NetChunks.web_violations++;
        return false;
    }

    NetChunks.owner[id] = NET_CHUNK_OWNER_WEB;
    return true;
}

void NetChunk_Return(NetChunkIdType id)
{
    bool held;

    if (NET_CHUNK_NONE == id)
    {
        return;
    }

    held = NetChunk_HeldBy(id, NET_CHUNK_OWNER_WEB);
    if (!held)
    {
        NetChunks.web_violations++;
        return;
    }

    NetChunks.taken[id] = false;
}

uint32_t NetChunk_FreeCount(NetChunkPoolType pool)
{
    uint32_t count = 0U;

    if (pool >= NET_CHUNK_POOL_COUNT)
    {
        return 0U;
    }

    for (NetChunkIdType id = NetChunkPoolFirst[pool];
         id < NetChunkPoolFirst[pool + 1U];
         id++)
    {
        if (!NetChunks.taken[id])
        {
            count++;
        }
    }

    return count;
}

uint32_t NetChunk_Violations(void)
{
    return NetChunks.web_violations + NetChunks.app_violations;
}

uint8_t *NetChunk_Data(NetChunkIdType id, NetChunkOwnerType owner)
{
    bool held = NetChunk_HeldBy(id, owner);

    if (!held)
    {
        if (NET_CHUNK_OWNER_APP == owner)
        {
            NetChunks.app_violations++;
        }
        else
        {
            NetChunks.web_violations++;
        }
        return NULL;
    }

    return NetChunkData[id];
}
