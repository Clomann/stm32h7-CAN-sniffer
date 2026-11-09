/* Application side of EthAppPort.h. Messages from the network side
 * (EthAppPortNet.c) are handled in EthAppPort_Process(); the functions below
 * forward directly to the application. */

#include "EthAppPort.h"

#include <stdbool.h>
#include <string.h>

#include "CanAbs.h"
#include "CanLogManager.h"
#include "FileHandler.h"
#include "MmcAdapter.h"
#include "NetMsg.h"
#include "RuntimeChecks.h"
#include "SettingsHandler.h"
#include "diskio.h"
#include "fdcan_msg_port.h"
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

/* The web types are filled field by field, so they do not depend on the
 * application types. */
static void EthAppPort_CopyBufferTelemetry(
    NetMsgCanLogBufferTelemetryType *dst,
    const CanLogBufferTelemetryType *src
)
{
    dst->rb1_bytes_capacity         = src->rb1_bytes_capacity;
    dst->rb1_bytes_now              = src->rb1_bytes_now;
    dst->rb1_bytes_highwater        = src->rb1_bytes_highwater;
    dst->rb1_bytes_min_since_status = src->rb1_bytes_min_since_status;
    dst->rb1_bytes_max_since_status = src->rb1_bytes_max_since_status;
    dst->rb1_bytes_at_last_sd_block_start =
        src->rb1_bytes_at_last_sd_block_start;
    dst->rb1_bytes_at_last_sd_block_end_before_consume =
        src->rb1_bytes_at_last_sd_block_end_before_consume;
    dst->rb1_bytes_at_last_sd_block_end_after_consume =
        src->rb1_bytes_at_last_sd_block_end_after_consume;
    dst->sd_block_attempts_since_status = src->sd_block_attempts_since_status;
    dst->sd_blocks_written_since_status = src->sd_blocks_written_since_status;
    dst->sd_block_errors_since_status   = src->sd_block_errors_since_status;
    dst->sd_last_block_frames           = src->sd_last_block_frames;
    dst->sd_write_last_us               = src->sd_write_last_us;
    dst->sd_sync_last_us                = src->sd_sync_last_us;
    dst->sd_store_block_last_us         = src->sd_store_block_last_us;
    dst->sd_write_max_since_status_us   = src->sd_write_max_since_status_us;
    dst->sd_sync_max_since_status_us    = src->sd_sync_max_since_status_us;
    dst->sd_store_block_max_since_status_us =
        src->sd_store_block_max_since_status_us;
    dst->sd_store_block_avg_since_status_us =
        src->sd_store_block_avg_since_status_us;
    dst->sd_sync_skipped_since_status = src->sd_sync_skipped_since_status;
}

static void EthAppPort_CopyTxReplayStats(
    NetMsgStaticTxReplayStatsType *dst,
    const FdcanStaticTxReplayStatsType *src
)
{
    dst->requests            = src->requests;
    dst->completed           = src->completed;
    dst->irqs                = src->irqs;
    dst->last_completed_mask = src->last_completed_mask;
    dst->buffer_mask         = src->buffer_mask;
    dst->next_id_offset      = src->next_id_offset;
    dst->tx_pending          = src->tx_pending;
    dst->tx_occurred         = src->tx_occurred;
    dst->tx_cancelled        = src->tx_cancelled;
    dst->protocol_status     = src->protocol_status;
    dst->error_counter       = src->error_counter;
    dst->reload_errors       = src->reload_errors;
    dst->active              = src->active;
}

static void EthAppPort_CopyFdcanHealth(
    NetMsgFdcanHealthStatsType *dst,
    const CanAbsFdcanHealthStatsType *src
)
{
    dst->protocol_status         = src->protocol_status;
    dst->error_counter           = src->error_counter;
    dst->rx_fifo0_status         = src->rx_fifo0_status;
    dst->interrupt_flags         = src->interrupt_flags;
    dst->protocol_status_latched = src->protocol_status_latched;
    dst->error_counter_latched   = src->error_counter_latched;
    dst->rx_fifo0_status_latched = src->rx_fifo0_status_latched;
    dst->interrupt_flags_latched = src->interrupt_flags_latched;
    dst->rx_fifo0_lost_events    = src->rx_fifo0_lost_events;
    dst->protocol_error_events   = src->protocol_error_events;
    dst->error_warning_events    = src->error_warning_events;
    dst->error_passive_events    = src->error_passive_events;
    dst->bus_off_events          = src->bus_off_events;
}

/* 0 = OK, as the port's getters report it. */
static uint8_t EthAppPort_CanLogStatus(CanLogResult result)
{
    if (CAN_LOG_OK != result)
    {
        return 1U;
    }

    return 0U;
}

uint8_t EthAppPort_GetCanLogHeadIndex(uint32_t *index)
{
    return EthAppPort_CanLogStatus(appCanLogGetFileHeadIndex(index));
}

uint8_t EthAppPort_GetCanLogTailIndex(uint32_t *index)
{
    return EthAppPort_CanLogStatus(appCanLogGetFileTailIndex(index));
}

uint8_t EthAppPort_GetCanLogCapacity(uint32_t *capacity)
{
    *capacity = appCanLogGetLogFileCount();
    return 0U;
}

uint8_t EthAppPort_GetCanLogFrameCount(uint64_t *count)
{
    return EthAppPort_CanLogStatus(appCanLogGetFrameCount(count));
}

uint8_t EthAppPort_IsTracerRunning(uint8_t *running)
{
    bool tracer_running;

    if (CAN_LOG_OK != appCanLogIsTracerRunning(&tracer_running))
    {
        return 1U;
    }

    *running = tracer_running ? 1U : 0U;
    return 0U;
}

_Bool EthAppPort_IsAnyFrameLostFlag(void)
{
    bool lost = false;

    (void)appCanLogIsAnyFrameLost(&lost);
    return lost;
}

uint8_t EthAppPort_GetPreallocErrorFlag(uint8_t *flag)
{
    bool error;

    if (CAN_LOG_OK != appCanLogHasPreallocError(&error))
    {
        return 1U;
    }

    *flag = error ? 1U : 0U;
    return 0U;
}

uint8_t EthAppPort_GetBusloadCan1(float *busload)
{
    return EthAppPort_CanLogStatus(appCanLogGetBusloadCan1(busload));
}

uint8_t EthAppPort_GetBusloadCan2(float *busload)
{
    return EthAppPort_CanLogStatus(appCanLogGetBusloadCan2(busload));
}

uint8_t EthAppPort_GetCanAbsRxHighWaterCan1(uint32_t *frames)
{
    return CanAbs_GetRxHighWater_Can1(frames);
}

uint8_t EthAppPort_GetCanAbsRxHighWaterCan2(uint32_t *frames)
{
    return CanAbs_GetRxHighWater_Can2(frames);
}

uint8_t EthAppPort_GetCanAbsRxCapacity(uint32_t *frames)
{
    *frames = CanAbs_GetRxBufferCapacity();
    return 0U;
}

uint8_t EthAppPort_GetCanAbsHwRxFifoHighWaterCan1(uint32_t *frames)
{
    return CanAbs_GetHwRxFifoHighWater_Can1(frames);
}

uint8_t EthAppPort_GetCanAbsHwRxFifoHighWaterCan2(uint32_t *frames)
{
    return CanAbs_GetHwRxFifoHighWater_Can2(frames);
}

uint8_t EthAppPort_GetCanAbsHwRxFifoCapacity(uint32_t *frames)
{
    *frames = CanAbs_GetHwRxFifoCapacity();
    return 0U;
}

uint8_t
EthAppPort_GetStaticTxReplayStatsCan1(NetMsgStaticTxReplayStatsType *stats)
{
    FdcanStaticTxReplayStatsType tx_replay;

    if (0U != CanAbs_GetStaticTxReplayStats_Can1(&tx_replay))
    {
        return 1U;
    }

    EthAppPort_CopyTxReplayStats(stats, &tx_replay);
    return 0U;
}

uint8_t
EthAppPort_GetStaticTxReplayStatsCan2(NetMsgStaticTxReplayStatsType *stats)
{
    FdcanStaticTxReplayStatsType tx_replay;

    if (0U != CanAbs_GetStaticTxReplayStats_Can2(&tx_replay))
    {
        return 1U;
    }

    EthAppPort_CopyTxReplayStats(stats, &tx_replay);
    return 0U;
}

uint8_t EthAppPort_GetCanAbsFdcanHealthCan1(NetMsgFdcanHealthStatsType *stats)
{
    CanAbsFdcanHealthStatsType health;

    if (0U != CanAbs_GetFdcanHealth_Can1(&health))
    {
        return 1U;
    }

    EthAppPort_CopyFdcanHealth(stats, &health);
    return 0U;
}

uint8_t EthAppPort_GetCanAbsFdcanHealthCan2(NetMsgFdcanHealthStatsType *stats)
{
    CanAbsFdcanHealthStatsType health;

    if (0U != CanAbs_GetFdcanHealth_Can2(&health))
    {
        return 1U;
    }

    EthAppPort_CopyFdcanHealth(stats, &health);
    return 0U;
}

uint8_t EthAppPort_GetFdcanMsgPortHighWater(uint32_t *bytes)
{
    return fdcan_msg_port_get_highwater_bytes(bytes);
}

uint8_t EthAppPort_GetFdcanMsgPortCapacity(uint32_t *bytes)
{
    *bytes = fdcan_msg_port_get_capacity_bytes();
    return 0U;
}

uint8_t EthAppPort_GetCanLogSdTimingMaxUs(
    uint32_t *write_us,
    uint32_t *sync_us,
    uint32_t *store_block_us
)
{
    return EthAppPort_CanLogStatus(
        appCanLogGetSdTimingMaxUs(write_us, sync_us, store_block_us)
    );
}

uint8_t
EthAppPort_GetCanLogBufferTelemetry(NetMsgCanLogBufferTelemetryType *telemetry)
{
    CanLogBufferTelemetryType buffer;

    if (CAN_LOG_OK != appCanLogReadBufferTelemetry(&buffer))
    {
        return 1U;
    }

    EthAppPort_CopyBufferTelemetry(telemetry, &buffer);
    return 0U;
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

EthAppPortStatusType
EthAppPort_GetDebugCounters(NetMsgDebugCountersType *counters)
{
    RuntimeChecksDiagnosticsType diagnostics;
    CanAbsFdcanHealthStatsType can1_health = {0U};
    CanAbsFdcanHealthStatsType can2_health = {0U};

    if (NULL == counters)
    {
        return ETH_APP_PORT_NOT_OK;
    }

    if (0U != RuntimeChecks_GetDiagnostics(&diagnostics))
    {
        return ETH_APP_PORT_NOT_OK;
    }

    (void)CanAbs_GetFdcanHealth_Can1(&can1_health);
    (void)CanAbs_GetFdcanHealth_Can2(&can2_health);

    counters->can_rx_frames         = diagnostics.can_abs_frame_count;
    counters->can_rx_dropped_frames = diagnostics.can_abs_frame_drop_count;
    counters->can1_rx_dropped_frames =
        diagnostics.can_abs_can1_rx_frame_drop_count;
    counters->can2_rx_dropped_frames =
        diagnostics.can_abs_can2_rx_frame_drop_count;
    counters->bridge_ingress_frames = diagnostics.can_bridge_task_frame_count;
    counters->logger_ingress_frames = diagnostics.can_log_manager_frame_count;
    counters->bridge_logger_backlog_frames = diagnostics.frame_delta1;
    counters->logger_buffer_rejected_frames =
        diagnostics.can_log_manager_frame_drop_count1;
    counters->logger_buffer_full_frames =
        diagnostics.can_log_manager_frame_drop_count2;
    counters->can1_sequence_gap_frames =
        diagnostics.can_log_manager_can1_missing_count;
    counters->can2_sequence_gap_frames =
        diagnostics.can_log_manager_can2_missing_count;
    counters->can1_id_sequence_errors =
        diagnostics.can_log_manager_can1_missing_ids_count;
    counters->can2_id_sequence_errors =
        diagnostics.can_log_manager_can2_missing_ids_count;
    counters->sd_buffer_ingress_frames =
        diagnostics.can_log_buffer_frame_count1;
    counters->sd_buffer_egress_frames = diagnostics.can_log_buffer_frame_count2;
    counters->sd_buffer_dropped_frames =
        diagnostics.can_log_buffer_frame_drop_count;
    counters->sd_blocks_written = diagnostics.can_log_buffer_block_count;
    counters->message_port_dropped_frames =
        diagnostics.fdcan_msg_port_frame_drop_count;
    counters->runtime_check_error_calls  = diagnostics.error_handler_calls;
    counters->can1_rx_fifo0_lost_events  = can1_health.rx_fifo0_lost_events;
    counters->can2_rx_fifo0_lost_events  = can2_health.rx_fifo0_lost_events;
    counters->can1_protocol_error_events = can1_health.protocol_error_events;
    counters->can2_protocol_error_events = can2_health.protocol_error_events;
    counters->can1_error_warning_events  = can1_health.error_warning_events;
    counters->can2_error_warning_events  = can2_health.error_warning_events;
    counters->can1_error_passive_events  = can1_health.error_passive_events;
    counters->can2_error_passive_events  = can2_health.error_passive_events;
    counters->can1_bus_off_events        = can1_health.bus_off_events;
    counters->can2_bus_off_events        = can2_health.bus_off_events;

    return ETH_APP_PORT_OK;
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
