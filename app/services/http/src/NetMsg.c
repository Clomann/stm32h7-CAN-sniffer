#include "NetMsg.h"

#include <string.h>

#include "memory_sections.h"

/* RAM_D2 is full; the channel is CPU-only, so it lives in DTCM. Not
 * zero-initialised (NOLOAD): NetMsg_Init() must run before the first send. */
ChannelType NetMsg_NetToApp RAM_DTC_SECTION;

/* seq is free-running; buffers[seq & 1] is the latest snapshot. Same placement
 * as the channel. */
static struct
{
    uint32_t seq;
    NetMsgSnapshotType buffers[2U];
} Snapshot RAM_DTC_SECTION;

void NetMsg_Init(void)
{
    Channel_Init(&NetMsg_NetToApp);
    memset(&Snapshot, 0, sizeof(Snapshot));
}

NetMsgSnapshotType *NetMsg_SnapshotNext(void)
{
    return &Snapshot.buffers[(Snapshot.seq + 1U) & 1U];
}

void NetMsg_SnapshotPublish(void)
{
    __atomic_store_n(&Snapshot.seq, Snapshot.seq + 1U, __ATOMIC_RELEASE);
}

uint32_t NetMsg_SnapshotSeq(void)
{
    return __atomic_load_n(&Snapshot.seq, __ATOMIC_ACQUIRE);
}

uint32_t NetMsg_SnapshotRead(NetMsgSnapshotType *out)
{
    uint32_t seq;

    /* After a publish the writer may start on the buffer read here, so the
     * copy only counts if no publish happened meanwhile. */
    do
    {
        seq = NetMsg_SnapshotSeq();
        memcpy(out, &Snapshot.buffers[seq & 1U], sizeof(*out));
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
    } while (seq != __atomic_load_n(&Snapshot.seq, __ATOMIC_RELAXED));

    return seq;
}
