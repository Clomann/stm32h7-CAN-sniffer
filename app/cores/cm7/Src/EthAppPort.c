/* Application side of EthAppPort.h. Messages from the network side
 * (EthAppPortNet.c) are handled in EthAppPort_Process(); the functions below
 * forward directly to the application. */

#include "EthAppPort.h"

#include <stdbool.h>
#include <string.h>

#include "CanLogManager.h"
#include "FileHandler.h"
#include "MmcAdapter.h"
#include "NetMsg.h"
#include "SettingsHandler.h"
#include "diskio.h"
#include "WebInterface.h"
#include "http_cgi_ssi.h"

static FatFsDeviceType LogReadFileDevice;

/* Requests queued by the web side, run by EthAppPort_Process(). */
static struct
{
    bool prepare_upload;
    bool log_read;
    char *log_read_data;
    uint32_t log_read_len;
} Pending;

/* --- Settings ----------------------------------------------------------- */

int EthAppPort_GetSetting(int iIndex, char *pcInsert, int iInsertLen)
{
    return http_app_get_setting(iIndex, pcInsert, iInsertLen);
}

/* --- Firmware update ---------------------------------------------------- */

void EthAppPort_GetFirmwareVerifyStatus(
    uint8_t *state,
    uint32_t *processed,
    uint32_t *total
)
{
    WebInterface_GetFirmwareVerifyStatusHook(state, processed, total);
}

uint8_t EthAppPort_IsFirmwareVerified(void)
{
    return WebInterface_IsFirmwareVerifiedHook();
}

void EthAppPort_RequestPrepareFirmwareUpload(void)
{
    Pending.prepare_upload = true;
}

UpdateIngestPipelineStatusType EthAppPort_FwIngestBegin(
    UpdateIngestPipelineContextType *context,
    uint32_t content_size
)
{
    return UpdateIngestPipeline_Begin(context, content_size);
}

UpdateIngestPipelineStatusType EthAppPort_FwIngestPush(
    UpdateIngestPipelineContextType *context,
    const uint8_t *data,
    size_t len
)
{
    return UpdateIngestPipeline_Push(context, data, len);
}

UpdateIngestPipelineStatusType
EthAppPort_FwIngestFinish(UpdateIngestPipelineContextType *context)
{
    return UpdateIngestPipeline_Finish(context);
}

UpdateIngestPipelineStatusType
EthAppPort_FwIngestAbort(UpdateIngestPipelineContextType *context)
{
    return UpdateIngestPipeline_Abort(context);
}

/* --- Telemetry ---------------------------------------------------------- */

uint8_t EthAppPort_GetCanLogHeadIndex(uint32_t *index)
{
    return FsCustom_GetCanLogHeadIndex(index);
}

uint8_t EthAppPort_GetCanLogTailIndex(uint32_t *index)
{
    return FsCustom_GetCanLogTailIndex(index);
}

uint8_t EthAppPort_GetCanLogCapacity(uint32_t *capacity)
{
    return FsCustom_GetCanLogCapacity(capacity);
}

uint8_t EthAppPort_GetCanLogFrameCount(uint64_t *count)
{
    return FsCustom_GetCanLogFrameCount(count);
}

uint8_t EthAppPort_IsTracerRunning(uint8_t *running)
{
    return FsCustom_IsTracerRunning(running);
}

_Bool EthAppPort_IsAnyFrameLostFlag(void)
{
    return FsCustom_IsAnyFrameLostFlag();
}

uint8_t EthAppPort_GetPreallocErrorFlag(uint8_t *flag)
{
    return FsCustom_GetPreallocErrorFlag(flag);
}

uint8_t EthAppPort_GetBusloadCan1(float *busload)
{
    return FsCustom_GetBusloadCan1(busload);
}

uint8_t EthAppPort_GetBusloadCan2(float *busload)
{
    return FsCustom_GetBusloadCan2(busload);
}

uint8_t EthAppPort_GetCanAbsRxHighWaterCan1(uint32_t *frames)
{
    return FsCustom_GetCanAbsRxHighWaterCan1(frames);
}

uint8_t EthAppPort_GetCanAbsRxHighWaterCan2(uint32_t *frames)
{
    return FsCustom_GetCanAbsRxHighWaterCan2(frames);
}

uint8_t EthAppPort_GetCanAbsRxCapacity(uint32_t *frames)
{
    return FsCustom_GetCanAbsRxCapacity(frames);
}

uint8_t EthAppPort_GetCanAbsHwRxFifoHighWaterCan1(uint32_t *frames)
{
    return FsCustom_GetCanAbsHwRxFifoHighWaterCan1(frames);
}

uint8_t EthAppPort_GetCanAbsHwRxFifoHighWaterCan2(uint32_t *frames)
{
    return FsCustom_GetCanAbsHwRxFifoHighWaterCan2(frames);
}

uint8_t EthAppPort_GetCanAbsHwRxFifoCapacity(uint32_t *frames)
{
    return FsCustom_GetCanAbsHwRxFifoCapacity(frames);
}

uint8_t
EthAppPort_GetStaticTxReplayStatsCan1(FsCustomStaticTxReplayStatsType *stats)
{
    return FsCustom_GetStaticTxReplayStatsCan1(stats);
}

uint8_t
EthAppPort_GetStaticTxReplayStatsCan2(FsCustomStaticTxReplayStatsType *stats)
{
    return FsCustom_GetStaticTxReplayStatsCan2(stats);
}

uint8_t EthAppPort_GetCanAbsFdcanHealthCan1(FsCustomFdcanHealthStatsType *stats)
{
    return FsCustom_GetCanAbsFdcanHealthCan1(stats);
}

uint8_t EthAppPort_GetCanAbsFdcanHealthCan2(FsCustomFdcanHealthStatsType *stats)
{
    return FsCustom_GetCanAbsFdcanHealthCan2(stats);
}

uint8_t EthAppPort_GetFdcanMsgPortHighWater(uint32_t *bytes)
{
    return FsCustom_GetFdcanMsgPortHighWater(bytes);
}

uint8_t EthAppPort_GetFdcanMsgPortCapacity(uint32_t *bytes)
{
    return FsCustom_GetFdcanMsgPortCapacity(bytes);
}

uint8_t EthAppPort_GetCanLogSdTimingMaxUs(
    uint32_t *write_us,
    uint32_t *sync_us,
    uint32_t *store_block_us
)
{
    return FsCustom_GetCanLogSdTimingMaxUs(write_us, sync_us, store_block_us);
}

uint8_t
EthAppPort_GetCanLogBufferTelemetry(FsCustomCanLogBufferTelemetryType *telemetry
)
{
    return FsCustom_GetCanLogBufferTelemetry(telemetry);
}

uint32_t EthAppPort_GetLogFileSize(void)
{
    return appCanLogGetLogFileSize();
}

uint32_t EthAppPort_GetLogFileCount(void)
{
    return appCanLogGetLogFileCount();
}

uint32_t EthAppPort_GetClusterSize(void)
{
    return appCanLogGetClusterSize();
}

uint8_t EthAppPort_GetErrorSnapshot(ErrorRecorderSnapshotType *snapshot)
{
    return ErrorRecorder_GetSnapshot(snapshot);
}

/* --- SD card ------------------------------------------------------------ */

EthAppPortStatusType EthAppPort_GetCardId(SdCidRegisterType *cid)
{
    if (SD_E_OK != MMCAdapter_GetCardId(cid))
    {
        return ETH_APP_PORT_NOT_OK;
    }

    return ETH_APP_PORT_OK;
}

EthAppPortStatusType EthAppPort_GetCardSectorCount(uint32_t *sector_count)
{
    if (RES_OK != MMCAdapter_GetSectorCount(sector_count))
    {
        return ETH_APP_PORT_NOT_OK;
    }

    return ETH_APP_PORT_OK;
}

EthAppPortStatusType EthAppPort_LogFileOpen(const char *name, uint32_t *size)
{
    char path[64U] = FILEHANDLER_PARTITION_NO;

    strncat(path, name, sizeof(path) - strlen(path) - 1U);

    if (FR_OK != FatFS_SD_OpenFileForRead(&LogReadFileDevice, path))
    {
        return ETH_APP_PORT_NOT_OK;
    }

    if (FR_OK != FatFS_SD_GetFileSize(&LogReadFileDevice, size))
    {
        (void)FatFS_SD_CloseFile(&LogReadFileDevice);
        return ETH_APP_PORT_NOT_OK;
    }

    return ETH_APP_PORT_OK;
}

void EthAppPort_RequestLogFileRead(char *data, uint32_t len)
{
    Pending.log_read_data = data;
    Pending.log_read_len  = len;
    Pending.log_read      = true;
}

void EthAppPort_LogFileClose(void)
{
    Pending.log_read = false;
    (void)FatFS_SD_CloseFile(&LogReadFileDevice);
}

/* --- Application side ---------------------------------------------------- */

static void EthAppPort_HandleFrame(const ChannelFrameType *frame)
{
    switch (frame->type)
    {
    case NET_EVT_CMD_ACTION: {
        NetMsgCmdActionType msg;

        memcpy(&msg, frame->payload, sizeof(msg));
        WebInterface_GetActionHook(msg.action);
        break;
    }
    case NET_EVT_CMD_FORMAT: {
        NetMsgCmdFormatType msg;

        memcpy(&msg, frame->payload, sizeof(msg));
        WebInterface_RequestFormattingHook(
            msg.cluster_size,
            msg.log_file_size,
            msg.log_file_count
        );
        break;
    }
    case NET_EVT_CMD_FW_VERIFY_RESET:
        WebInterface_ResetFirmwareVerifyHook();
        break;
    case NET_EVT_CMD_FW_VERIFY:
        WebInterface_RequestFirmwareVerifyHook();
        break;
    case NET_EVT_CMD_FW_APPLY:
        WebInterface_RequestFirmwareApplyHook();
        break;
    case NET_EVT_SETTINGS: {
        NetMsgSettingsType msg;

        memcpy(&msg, frame->payload, sizeof(msg));
        SettingsHandler_SetCan1(msg.can1_baudrate, msg.can1_mode);
        SettingsHandler_SetCan2(msg.can2_baudrate, msg.can2_mode);
        if (msg.apply != 0U)
        {
            SettingsHandler_ApplyRequestCallback();
        }
        break;
    }
    default:
        break;
    }
}

void EthAppPort_Process(void)
{
    ChannelFrameType frame;

    while (CHANNEL_E_OK == Channel_Receive(&NetMsg_NetToApp, &frame))
    {
        EthAppPort_HandleFrame(&frame);
    }

    if (Pending.prepare_upload)
    {
        Pending.prepare_upload = false;
        EthAppPort_PrepareFirmwareUploadDone(
            WebInterface_PrepareFirmwareUploadHook()
        );
    }

    if (Pending.log_read)
    {
        EthAppPortStatusType status = ETH_APP_PORT_OK;

        Pending.log_read = false;
        if (FR_OK
            != FatFS_SD_ReadFile(
                &LogReadFileDevice,
                Pending.log_read_data,
                Pending.log_read_len
            ))
        {
            status = ETH_APP_PORT_NOT_OK;
        }
        EthAppPort_LogFileReadDone(status);
    }
}
