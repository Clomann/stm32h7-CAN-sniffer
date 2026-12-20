#include "NetMsg.h"

#include <string.h>

#include "memory_sections.h"

/* RAM_D2 is full; the channels are CPU-only, so they live in DTCM. Not
 * zero-initialised (NOLOAD): NetMsg_Init() must run before the first send. */
ChannelType NetMsg_NetToApp RAM_DTC_SECTION;
ChannelType NetMsg_AppToNet RAM_DTC_SECTION;

/* seq is free-running; buffers[seq & 1] is the latest snapshot. Same placement
 * as the channel. */
static struct
{
    uint32_t seq;
    NetMsgSnapshotType buffers[2U];
} Snapshot RAM_DTC_SECTION;

/* Which running jobs block which message (D12, D13). Policy written in
 * source: only requests get rows, each row comes with the job or message it
 * concerns, and each bit has an E2E test. */
#define NET_MSG_JOBS_DEFINED                                                   \
    (NET_MSG_JOB_BIT(NET_MSG_JOB_LOGGING)                                      \
     | NET_MSG_JOB_BIT(NET_MSG_JOB_FW_VERIFY)                                  \
     | NET_MSG_JOB_BIT(NET_MSG_JOB_FW_WRITE))

/* Prepare: no slot erase while logging, while an upload writes the slot or
 * while an image is verified (the erase would reset it). */
#define NET_MSG_BLOCKED_FW_PREPARE                                             \
    (NET_MSG_JOB_BIT(NET_MSG_JOB_LOGGING)                                      \
     | NET_MSG_JOB_BIT(NET_MSG_JOB_FW_WRITE)                                   \
     | NET_MSG_JOB_BIT(NET_MSG_JOB_FW_VERIFY))
_Static_assert(
    (NET_MSG_BLOCKED_FW_PREPARE & ~NET_MSG_JOBS_DEFINED) == 0U,
    "undefined job"
);

/* Apply: no reboot while logging, while the image is verified or while the
 * slot is written. */
#define NET_MSG_BLOCKED_FW_APPLY                                               \
    (NET_MSG_JOB_BIT(NET_MSG_JOB_LOGGING)                                      \
     | NET_MSG_JOB_BIT(NET_MSG_JOB_FW_VERIFY)                                  \
     | NET_MSG_JOB_BIT(NET_MSG_JOB_FW_WRITE))
_Static_assert(
    (NET_MSG_BLOCKED_FW_APPLY & ~NET_MSG_JOBS_DEFINED) == 0U,
    "undefined job"
);

/* Verify: none while logging, no second one while one runs (Iap would
 * restart it). Not FW_WRITE: the verify follows the upload's own finish, and
 * the snapshot shows that write until the next publish; Iap refuses an
 * unfinished write itself. */
#define NET_MSG_BLOCKED_FW_VERIFY                                              \
    (NET_MSG_JOB_BIT(NET_MSG_JOB_LOGGING)                                      \
     | NET_MSG_JOB_BIT(NET_MSG_JOB_FW_VERIFY))
_Static_assert(
    (NET_MSG_BLOCKED_FW_VERIFY & ~NET_MSG_JOBS_DEFINED) == 0U,
    "undefined job"
);

/* Verify reset, the start of an upload: none while logging, so a refused
 * upload leaves a verified image verified. Whatever blocks it also blocks
 * the verify behind it, so an upload whose reset the application refuses
 * after the upload has finished still ends in an error. */
#define NET_MSG_BLOCKED_FW_VERIFY_RESET (NET_MSG_JOB_BIT(NET_MSG_JOB_LOGGING))
_Static_assert(
    (NET_MSG_BLOCKED_FW_VERIFY_RESET & ~NET_MSG_JOBS_DEFINED) == 0U,
    "undefined job"
);
_Static_assert(
    (NET_MSG_BLOCKED_FW_VERIFY_RESET & ~NET_MSG_BLOCKED_FW_VERIFY) == 0U,
    "the verify must be blocked by whatever blocks the verify reset"
);

/* Start: no logging while an image is verified or an upload writes the slot
 * (D13). */
#define NET_MSG_BLOCKED_LOG_START                                              \
    (NET_MSG_JOB_BIT(NET_MSG_JOB_FW_VERIFY)                                    \
     | NET_MSG_JOB_BIT(NET_MSG_JOB_FW_WRITE))
_Static_assert(
    (NET_MSG_BLOCKED_LOG_START & ~NET_MSG_JOBS_DEFINED) == 0U,
    "undefined job"
);

/* Stop: always allowed (D13). */
#define NET_MSG_BLOCKED_LOG_STOP 0U

/* Settings: a running logger is not reconfigured (D13). */
#define NET_MSG_BLOCKED_SETTINGS (NET_MSG_JOB_BIT(NET_MSG_JOB_LOGGING))
_Static_assert(
    (NET_MSG_BLOCKED_SETTINGS & ~NET_MSG_JOBS_DEFINED) == 0U,
    "undefined job"
);

/* Log read and close: no job blocks them. */
#define NET_MSG_BLOCKED_LOG_READ  0U
#define NET_MSG_BLOCKED_LOG_CLOSE 0U

/* One row per net -> app type, positional, in NetMsgType order: a missing row
 * changes the length and fails the assert below. */
static const uint8_t NetMsgBlockedBy[] = {
    /* 0, unused                      */ 0U,
    /* NET_EVT_CMD_FORMAT             */ 0U,
    /* NET_EVT_STATUS_WINDOW_REPORTED */ 0U,
    /* NET_REQ_LOG_START              */ NET_MSG_BLOCKED_LOG_START,
    /* NET_REQ_LOG_STOP               */ NET_MSG_BLOCKED_LOG_STOP,
    /* NET_REQ_SETTINGS               */ NET_MSG_BLOCKED_SETTINGS,
    /* NET_REQ_FW_PREPARE             */ NET_MSG_BLOCKED_FW_PREPARE,
    /* NET_REQ_FW_APPLY               */ NET_MSG_BLOCKED_FW_APPLY,
    /* NET_REQ_FW_VERIFY_RESET        */ NET_MSG_BLOCKED_FW_VERIFY_RESET,
    /* NET_REQ_FW_VERIFY              */ NET_MSG_BLOCKED_FW_VERIFY,
    /* NET_REQ_LOG_READ               */ NET_MSG_BLOCKED_LOG_READ,
    /* NET_REQ_LOG_CLOSE              */ NET_MSG_BLOCKED_LOG_CLOSE,
};

_Static_assert(
    sizeof(NetMsgBlockedBy) == NET_MSG_TYPE_COUNT,
    "a row for every message type"
);
_Static_assert(NET_MSG_JOB_COUNT <= 8U, "job masks are uint8_t");

void NetMsg_Init(void)
{
    Channel_Init(&NetMsg_NetToApp);
    Channel_Init(&NetMsg_AppToNet);
    NetChunk_Init();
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

uint8_t NetMsg_BlockingJobs(uint16_t type, const NetMsgStateType *state)
{
    uint8_t running = 0U;

    if ((NULL == state) || (type >= NET_MSG_TYPE_COUNT))
    {
        return UINT8_MAX;
    }

    for (uint32_t job = 0U; job < NET_MSG_JOB_COUNT; job++)
    {
        if (NET_MSG_JOB_RUNNING == state->jobs[job])
        {
            running |= NET_MSG_JOB_BIT(job);
        }
    }

    return (uint8_t)(NetMsgBlockedBy[type] & running);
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
