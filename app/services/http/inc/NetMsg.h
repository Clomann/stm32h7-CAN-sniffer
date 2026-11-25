#pragma once

/* Messages between the network side (web code) and the application side,
 * carried by a Channel. Payloads use fixed-width integers only: no pointers,
 * no enums, no bool, so both ends agree on the layout. A payload is copied as a
 * whole; its size is checked against CHANNEL_PAYLOAD_MAX. */

#include <stdint.h>

#include "Channel.h"
#include "NetMsgSnapshot.h"

/* Frame types, one dense range for net -> app: events are NET_EVT_*,
 * requests NET_REQ_*. */
typedef uint16_t NetMsgType;

/* Commands (fire and forget) */
#define NET_EVT_CMD_ACTION          ((NetMsgType)1U)
#define NET_EVT_CMD_FORMAT          ((NetMsgType)2U)
#define NET_EVT_CMD_FW_VERIFY_RESET ((NetMsgType)3U)
#define NET_EVT_CMD_FW_VERIFY       ((NetMsgType)4U)
#define NET_EVT_CMD_FW_APPLY        ((NetMsgType)5U)
/* Settings */
#define NET_EVT_SETTINGS ((NetMsgType)6U)
/* Telemetry */
#define NET_EVT_STATUS_WINDOW_REPORTED ((NetMsgType)7U)
/* Requests. Not sent yet: for now they only key the blocking table, which
 * the web side checks before it starts the work. */
#define NET_REQ_FW_PREPARE ((NetMsgType)8U)
#define NET_REQ_FW_APPLY   ((NetMsgType)9U)
/* One past the last net -> app type: the length of the blocking table. */
#define NET_MSG_TYPE_COUNT ((NetMsgType)10U)

typedef struct
{
    uint8_t action; /* 0 = stop logging, 1 = start logging */
} NetMsgCmdActionType;

typedef struct
{
    uint32_t cluster_size;
    uint32_t log_file_size;
    uint32_t log_file_count;
} NetMsgCmdFormatType;

/* A baudrate or mode of 0 keeps the current value. */
typedef struct
{
    uint32_t can1_baudrate; /* bit/s */
    uint32_t can2_baudrate;
    uint8_t can1_mode; /* 1 = normal, 2 = listen only, 3 = off */
    uint8_t can2_mode;
    uint8_t apply;
} NetMsgSettingsType;

typedef struct
{
    uint32_t snapshot_seq; /* of the snapshot the response was rendered from */
} NetMsgStatusWindowReportedType;

_Static_assert(sizeof(NetMsgCmdActionType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgCmdFormatType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgSettingsType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(
    sizeof(NetMsgStatusWindowReportedType) <= CHANNEL_PAYLOAD_MAX,
    "size"
);

/* Network side -> application side. Only the network side sends, only the
 * application side (EthAppPort_Process) receives. */
extern ChannelType NetMsg_NetToApp;

void NetMsg_Init(void);

/* Bit mask (NET_MSG_JOB_BIT) of the running jobs in state that block a
 * message of this type; 0 = free. An unknown type or a NULL state returns
 * all bits (fails closed). */
uint8_t NetMsg_BlockingJobs(uint16_t type, const NetMsgStateType *state);

/* The snapshot, one writer (application side) and one reader (network side).
 * The writer fills the buffer the reader is not using, then publishes it. */

/* Application side: the buffer to fill; contents are undefined. Publish makes
 * it the latest snapshot. */
NetMsgSnapshotType *NetMsg_SnapshotNext(void);
void NetMsg_SnapshotPublish(void);

/* Number of snapshots published so far; 0 until the first one. */
uint32_t NetMsg_SnapshotSeq(void);

/* Network side: copies the latest snapshot to out and returns its sequence
 * number. All zero while none has been published. */
uint32_t NetMsg_SnapshotRead(NetMsgSnapshotType *out);
