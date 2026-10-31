#pragma once

/* Messages between the network side (web code) and the application side,
 * carried by a Channel. Payloads use fixed-width integers only: no pointers,
 * no enums, no bool, so both ends agree on the layout. A payload is copied as a
 * whole; its size is checked against CHANNEL_PAYLOAD_MAX. */

#include <stdint.h>

#include "Channel.h"

/* Frame types. Net -> app events are NET_EVT_*. */
typedef uint16_t NetMsgType;

/* Commands (fire and forget) */
#define NET_EVT_CMD_ACTION          ((NetMsgType)1U)
#define NET_EVT_CMD_FORMAT          ((NetMsgType)2U)
#define NET_EVT_CMD_FW_VERIFY_RESET ((NetMsgType)3U)
#define NET_EVT_CMD_FW_VERIFY       ((NetMsgType)4U)
#define NET_EVT_CMD_FW_APPLY        ((NetMsgType)5U)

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

_Static_assert(sizeof(NetMsgCmdActionType) <= CHANNEL_PAYLOAD_MAX, "size");
_Static_assert(sizeof(NetMsgCmdFormatType) <= CHANNEL_PAYLOAD_MAX, "size");

/* Network side -> application side. Only the network side sends, only the
 * application side (EthAppPort_Process) receives. */
extern ChannelType NetMsg_NetToApp;

void NetMsg_Init(void);
