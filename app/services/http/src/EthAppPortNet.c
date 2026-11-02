/* Network side of EthAppPort.h: the port functions that are messages. Each
 * one encodes its arguments into a NetMsg and sends it to the application
 * side, which handles it in EthAppPort_Process(). The other port functions
 * are direct calls in app/cores/cm7/Src/EthAppPort.c. */

#include "EthAppPort.h"

#include "NetMsg.h"

/* Events lost to a full channel; read with the debugger. */
static uint32_t EventsDropped;

static void
EthAppPortNet_SendEvent(uint16_t type, const void *payload, uint16_t len)
{
    if (CHANNEL_E_OK
        != Channel_Send(
            &NetMsg_NetToApp,
            CHANNEL_PRIO_NORMAL,
            type,
            payload,
            len
        ))
    {
        EventsDropped++;
    }
}

/* --- Commands ----------------------------------------------------------- */

void EthAppPort_RequestAction(uint8_t action)
{
    NetMsgCmdActionType msg = {.action = action};

    EthAppPortNet_SendEvent(NET_EVT_CMD_ACTION, &msg, sizeof(msg));
}

void EthAppPort_RequestFormatting(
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

    EthAppPortNet_SendEvent(NET_EVT_CMD_FORMAT, &msg, sizeof(msg));
}

/* --- Settings ----------------------------------------------------------- */

void EthAppPort_RequestSettings(const EthAppPortSettingsType *settings)
{
    NetMsgSettingsType msg = {
        .can1_baudrate = settings->can1.baudrate,
        .can2_baudrate = settings->can2.baudrate,
        .can1_mode     = settings->can1.mode,
        .can2_mode     = settings->can2.mode,
        .apply         = settings->apply,
    };

    EthAppPortNet_SendEvent(NET_EVT_SETTINGS, &msg, sizeof(msg));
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
