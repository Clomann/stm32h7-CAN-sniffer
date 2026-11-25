/* Network side of EthAppPort.h: the port functions that are messages. Each
 * one encodes its arguments into a NetMsg and sends it to the application
 * side, which handles it in EthAppPort_Process(). The other port functions
 * are direct calls in app/cores/cm7/Src/EthAppPort.c, except the snapshot, which
 * is read here. Replies are drained here and handed to NetRequest.c; this file
 * only moves frames. */

#include "EthAppPort.h"

#include <string.h>

#include "NetMsg.h"
#include "NetRequest.h"
#include "memory_sections.h"

/* Events lost to a full channel; read with the debugger. */
static uint32_t EventsDropped;

/* The web side's copy of the snapshot: too big for the stack of the task that
 * renders from it. RAM_D2 is full and the copy is CPU-only, so it lives in
 * DTCM. Not zero-initialised (NOLOAD), filled by EthAppPort_GetSnapshot(). */
static NetMsgSnapshotType LatestSnapshot RAM_DTC_SECTION;
static uint32_t LatestSnapshotSeq;

static ChannelStatusType
EthAppPortNet_SendEvent(uint16_t type, const void *payload, uint16_t len)
{
    ChannelStatusType status =
        Channel_Send(&NetMsg_NetToApp, CHANNEL_PRIO_NORMAL, type, payload, len);

    if (CHANNEL_E_OK != status)
    {
        EventsDropped++;
    }

    return status;
}

static EthAppPortStatusType EthAppPortNet_Status(ChannelStatusType status)
{
    return (CHANNEL_E_OK == status) ? ETH_APP_PORT_OK : ETH_APP_PORT_NOT_OK;
}

/* --- Commands ----------------------------------------------------------- */

EthAppPortStatusType EthAppPort_RequestAction(uint8_t action)
{
    NetMsgCmdActionType msg = {.action = action};
    ChannelStatusType status =
        EthAppPortNet_SendEvent(NET_EVT_CMD_ACTION, &msg, sizeof(msg));

    return EthAppPortNet_Status(status);
}

EthAppPortStatusType EthAppPort_RequestFormatting(
    uint32_t cluster_size,
    uint32_t log_file_size,
    uint32_t log_file_count
)
{
    NetMsgCmdFormatType msg = {
        .cluster_size   = cluster_size,
        .log_file_size  = log_file_size,
        .log_file_count = log_file_count,
    };
    ChannelStatusType status =
        EthAppPortNet_SendEvent(NET_EVT_CMD_FORMAT, &msg, sizeof(msg));

    return EthAppPortNet_Status(status);
}

/* --- Settings ----------------------------------------------------------- */

EthAppPortStatusType
EthAppPort_RequestSettings(const EthAppPortSettingsType *settings)
{
    NetMsgSettingsType msg = {
        .can1_baudrate = settings->can1.baudrate,
        .can2_baudrate = settings->can2.baudrate,
        .can1_mode     = settings->can1.mode,
        .can2_mode     = settings->can2.mode,
        .apply         = settings->apply,
    };
    ChannelStatusType status =
        EthAppPortNet_SendEvent(NET_EVT_SETTINGS, &msg, sizeof(msg));

    return EthAppPortNet_Status(status);
}

/* --- Firmware update ---------------------------------------------------- */

void EthAppPort_ResetFirmwareVerify(void)
{
    EthAppPortNet_SendEvent(NET_EVT_CMD_FW_VERIFY_RESET, NULL, 0U);
}

void EthAppPort_RequestFirmwareVerify(void)
{
    EthAppPortNet_SendEvent(NET_EVT_CMD_FW_VERIFY, NULL, 0U);
}

void EthAppPort_RequestFirmwareApply(void)
{
    EthAppPortNet_SendEvent(NET_EVT_CMD_FW_APPLY, NULL, 0U);
}

/* --- Requests ----------------------------------------------------------- */

EthAppPortStatusType
EthAppPort_SendRequest(uint16_t type, const void *payload, uint16_t len)
{
    /* Not an event: a request that does not fit waits, it is not dropped. */
    ChannelStatusType status =
        Channel_Send(&NetMsg_NetToApp, CHANNEL_PRIO_NORMAL, type, payload, len);

    return EthAppPortNet_Status(status);
}

void EthAppPortNet_Process(void)
{
    ChannelFrameType frame;

    while (CHANNEL_E_OK == Channel_Receive(&NetMsg_AppToNet, &frame))
    {
        NetMsgReplyType reply;
        uint16_t req_type;

        if (frame.type < NET_MSG_REPLY_BASE)
        {
            continue; /* not a reply: nothing on this Channel sends one */
        }

        req_type = (uint16_t)(frame.type - NET_MSG_REPLY_BASE);
        memcpy(&reply, frame.payload, sizeof(reply));
        NetRequest_OnReply(req_type, &reply);
    }

    NetRequest_Process();
}

/* --- Telemetry and state ------------------------------------------------ */

const NetMsgSnapshotType *EthAppPort_GetSnapshot(void)
{
    LatestSnapshotSeq = NetMsg_SnapshotRead(&LatestSnapshot);
    return &LatestSnapshot;
}

void EthAppPort_StatusWindowReported(void)
{
    NetMsgStatusWindowReportedType msg = {.snapshot_seq = LatestSnapshotSeq};

    EthAppPortNet_SendEvent(NET_EVT_STATUS_WINDOW_REPORTED, &msg, sizeof(msg));
}
