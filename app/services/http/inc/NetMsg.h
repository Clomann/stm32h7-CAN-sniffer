#pragma once

/* Messages between the network side (web code) and the application side,
 * carried by a Channel. Payloads use fixed-width integers only: no pointers,
 * no enums, no bool, so both ends agree on the layout. A payload is copied as a
 * whole; its size is checked against CHANNEL_PAYLOAD_MAX. */

#include <stdint.h>

#include "Channel.h"
#include "NetChunk.h"
#include "NetMsgSnapshot.h"

/* Frame types, one dense range for net -> app: events are NET_EVT_*,
 * requests NET_REQ_*. */
typedef uint16_t NetMsgType;

/* Commands (fire and forget) */
#define NET_EVT_CMD_FORMAT ((NetMsgType)1U)
/* Telemetry */
#define NET_EVT_STATUS_WINDOW_REPORTED ((NetMsgType)2U)
/* Requests: each one gets exactly one reply (NetMsgReplyType), also when it
 * is refused. The payload starts with the uint32_t req_id. */
#define NET_REQ_LOG_START       ((NetMsgType)3U)
#define NET_REQ_LOG_STOP        ((NetMsgType)4U)
#define NET_REQ_SETTINGS        ((NetMsgType)5U)
#define NET_REQ_FW_PREPARE      ((NetMsgType)6U)
#define NET_REQ_FW_APPLY        ((NetMsgType)7U)
#define NET_REQ_FW_VERIFY_RESET ((NetMsgType)8U)
#define NET_REQ_FW_VERIFY       ((NetMsgType)9U)
#define NET_REQ_LOG_READ        ((NetMsgType)10U)
#define NET_REQ_LOG_CLOSE       ((NetMsgType)11U)
/* One past the last net -> app type: the length of the blocking table. */
#define NET_MSG_TYPE_COUNT ((NetMsgType)12U)

/* Replies (app -> net) lie outside the net -> app range, so a frame on the
 * wrong Channel is obvious: reply type = NET_MSG_REPLY_BASE + request type. */
#define NET_MSG_REPLY_BASE ((NetMsgType)0x100U)
#define NET_MSG_REPLY_TYPE(req_type)                                           \
    ((NetMsgType)(NET_MSG_REPLY_BASE + (req_type)))

_Static_assert(
    NET_MSG_TYPE_COUNT <= NET_MSG_REPLY_BASE,
    "request types overlap the replies"
);

typedef struct
{
    uint32_t cluster_size;
    uint32_t log_file_size;
    uint32_t log_file_count;
} NetMsgCmdFormatType;

/* Starts the logger. Accepted means the start is pending: the logger runs a
 * few polls later, tracer_running in the snapshot shows it. */
typedef struct
{
    uint32_t req_id;
} NetMsgLogStartType;

/* Stops the logger (or a pending start). Never refused. */
typedef struct
{
    uint32_t req_id;
} NetMsgLogStopType;

/* The CAN settings of one form. A baudrate or mode of 0 keeps the current
 * value. */
typedef struct
{
    uint32_t req_id;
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

typedef struct
{
    uint32_t req_id;
} NetMsgFwPrepareType;

/* Reboots into the verified image, after the reply has gone out. */
typedef struct
{
    uint32_t req_id;
} NetMsgFwApplyType;

/* Sent before an upload begins: ends a running verify, the slot is about to
 * be written. */
typedef struct
{
    uint32_t req_id;
} NetMsgFwVerifyResetType;

/* Sent once an upload has finished: starts the verify. Its progress and
 * result are in the snapshot. */
typedef struct
{
    uint32_t req_id;
} NetMsgFwVerifyType;

/* Reads the next len bytes of a log file into a download chunk. A download is
 * a session: its reads come in offset order, starting at 0. A read of a new
 * session closes the file of the previous one and opens file_index. */
typedef struct
{
    uint32_t req_id;
    uint32_t session; /* never 0 */
    uint32_t file_index; /* CAN.LOG<file_index> */
    uint32_t offset; /* must be where the previous read of the session ended */
    uint32_t len; /* at most NET_CHUNK_SIZE */
    NetChunkIdType chunk;
} NetMsgLogReadType;

/* NetMsgReplyType.data of a NET_REQ_LOG_READ reply with NET_MSG_REPLY_OK. */
typedef struct
{
    uint32_t len; /* bytes read into the chunk */
} NetMsgLogReadReplyType;

/* Ends a download: closes its file, unless a newer session has already
 * replaced it. Never refused. */
typedef struct
{
    uint32_t req_id;
    uint32_t session;
} NetMsgLogCloseType;

/* NetMsgReplyType.reason of a NET_REQ_FW_APPLY reply with
 * NET_MSG_REPLY_FAILED. */
typedef uint8_t NetMsgFwApplyReasonType;

#define NET_MSG_FW_APPLY_REASON_NONE         ((NetMsgFwApplyReasonType)0U)
#define NET_MSG_FW_APPLY_REASON_NOT_VERIFIED ((NetMsgFwApplyReasonType)1U)

/* What the application did with a request. */
typedef uint8_t NetMsgReplyStatusType;

#define NET_MSG_REPLY_OK      ((NetMsgReplyStatusType)0U) /* accepted; done */
#define NET_MSG_REPLY_BLOCKED ((NetMsgReplyStatusType)1U) /* see blocked_by */
#define NET_MSG_REPLY_FAILED  ((NetMsgReplyStatusType)2U) /* see reason */

/* One reply envelope for all requests. For a short request (prepare, stop,
 * settings) it is the result; for a long or delayed job (verify, start) only
 * accepted or refused, its progress stays in the snapshot. */
typedef struct
{
    uint32_t req_id; /* of the request */
    NetMsgReplyStatusType status;
    uint8_t blocked_by; /* job mask (NET_MSG_JOB_BIT), NET_MSG_REPLY_BLOCKED */
    uint8_t reason; /* request-specific, NET_MSG_REPLY_FAILED only */
    /* The request's chunk, back to the network side with every reply, also a
     * refusal; NET_CHUNK_NONE for a request without one. */
    NetChunkIdType chunk;
    uint8_t data[56]; /* request-specific */
} NetMsgReplyType;

_Static_assert(sizeof(NetMsgCmdFormatType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgLogStartType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgLogStopType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgSettingsType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(
    sizeof(NetMsgStatusWindowReportedType) <= CHANNEL_PAYLOAD_MAX,
    "size"
);
_Static_assert(sizeof(NetMsgFwPrepareType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgFwApplyType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgFwVerifyResetType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgFwVerifyType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgLogReadType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgLogCloseType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(
    sizeof(NetMsgLogReadReplyType) <= sizeof(((NetMsgReplyType *)0)->data),
    "size"
);
_Static_assert(sizeof(NetMsgReplyType) == CHANNEL_PAYLOAD_MAX, "size");

/* Network side -> application side. Only the network side sends, only the
 * application side (EthAppPortApp_Process) receives. */
extern ChannelType NetMsg_NetToApp;

/* Application side -> network side: the replies to requests. Only the
 * application side sends (EthAppPortApp_Process), only the network side
 * receives (EthAppPortNet_Process). */
extern ChannelType NetMsg_AppToNet;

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
