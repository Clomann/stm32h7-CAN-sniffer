/* Application side of EthAppPort.h. Messages from the network side
 * (EthAppPortNet.c) are handled in EthAppPortApp_Process(), which answers the
 * requests and publishes the snapshot; the other functions forward directly
 * to the application. */

#include "EthAppPort.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "CanAbs.h"
#include "CanLogManager.h"
#include "ErrorRecorder.h"
#include "FileHandler.h"
#include "Iap.h"
#include "MmcAdapter.h"
#include "NetMsg.h"
#include "RuntimeChecks.h"
#include "SettingsHandler.h"
#include "diskio.h"
#include "fdcan_msg_port.h"
#include "WebInterface.h"
#include "stm32h7xx_hal.h"

_Static_assert(
    NET_MSG_ERROR_FILE_LENGTH == ERRORCONTEXT_FILE_NAME_LENGTH,
    "error entry layout"
);
_Static_assert(
    NET_MSG_ERROR_FUNCTION_LENGTH == ERRORCONTEXT_FUNCTION_NAME_LENGTH,
    "error entry layout"
);
_Static_assert(
    NET_MSG_ERROR_RECENT_COUNT == ERROR_RECORDER_RECENT_COUNT,
    "error entry layout"
);

/* EthAppPort_ReadCard() copies SdCidRegisterType into NetMsgCardType. Scalars
 * are guarded by -Wconversion; the arrays are copied element by element and
 * the sector count through a cast, which no warning covers. */
#define ETH_APP_PORT_FIELD_SIZE(type, field) sizeof(((type *)0)->field)

_Static_assert(
    ETH_APP_PORT_FIELD_SIZE(SdCidRegisterType, oemId)
        == ETH_APP_PORT_FIELD_SIZE(NetMsgCardType, oem_id),
    "card layout"
);
_Static_assert(
    ETH_APP_PORT_FIELD_SIZE(SdCidRegisterType, productName)
        == ETH_APP_PORT_FIELD_SIZE(NetMsgCardType, product_name),
    "card layout"
);
_Static_assert(sizeof(LBA_t) <= sizeof(uint32_t), "sector count does not fit");

static FatFsDeviceType LogReadFileDevice;

/* The download session whose log file is open (NET_REQ_LOG_READ). */
static struct
{
    uint32_t session; /* 0: no file open */
    uint32_t position; /* where the next read of the session starts */
} LogRead;

/* Replies that did not fit into NetMsg_AppToNet: a bug, since the web side
 * only sends a request with a free reply credit. Read with the debugger. */
static uint32_t RepliesDropped;

/* An accepted apply: the reboot is requested one EthAppPortApp_Process() after
 * the reply, so the web side has sent the response by then. */
static bool ApplyPending;

static void EthAppPort_ReadState(NetMsgStateType *state);

/* --- Firmware update ---------------------------------------------------- */

UpdateIngestPipelineStatusType EthAppPort_FwIngestBegin(
    UpdateIngestPipelineContextType *context,
    uint32_t content_size,
    uint8_t *blocked_by
)
{
    NetMsgStateType state;

    if (NULL == blocked_by)
    {
        return UPDATE_INGEST_PIPELINE_E_PARAM;
    }

    /* Not a row of the blocking table: begin is no request yet. It may erase
     * an unprepared slot, so it is checked here against the live state. */
    EthAppPort_ReadState(&state);
    if (NET_MSG_JOB_RUNNING == state.jobs[NET_MSG_JOB_LOGGING])
    {
        *blocked_by = NET_MSG_JOB_BIT(NET_MSG_JOB_LOGGING);
        return UPDATE_INGEST_PIPELINE_E_STATE;
    }

    *blocked_by = 0U;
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

/* --- Snapshot ----------------------------------------------------------- */

/* Reading the buffer telemetry restarts its *_since_status window, but most
 * snapshots are never shown. So the windows read since the last /logger/status
 * response are merged here; each snapshot covers the whole time since then. */
static NetMsgCanLogBufferTelemetryType StatusWindow;
static bool StatusWindowOpen;

static NetMsgStateType PublishedState;
static uint32_t PublishedTick;

static uint32_t EthAppPort_Min(uint32_t a, uint32_t b)
{
    return (a < b) ? a : b;
}

static uint32_t EthAppPort_Max(uint32_t a, uint32_t b)
{
    return (a > b) ? a : b;
}

/* Extends the open window by latest, the window just read; latest becomes the
 * merged one. The other fields of latest are current values and stay. */
static void
EthAppPort_ExtendStatusWindow(NetMsgCanLogBufferTelemetryType *latest)
{
    if (StatusWindowOpen)
    {
        const NetMsgCanLogBufferTelemetryType *open = &StatusWindow;
        uint32_t written = open->sd_blocks_written_since_status
                           + latest->sd_blocks_written_since_status;

        if (written > 0U)
        {
            latest->sd_store_block_avg_since_status_us =
                (uint32_t)((((uint64_t)open->sd_store_block_avg_since_status_us
                             * open->sd_blocks_written_since_status)
                            + ((uint64_t
                               )latest->sd_store_block_avg_since_status_us
                               * latest->sd_blocks_written_since_status))
                           / written);
        }
        latest->sd_blocks_written_since_status = written;
        latest->rb1_bytes_min_since_status     = EthAppPort_Min(
            open->rb1_bytes_min_since_status,
            latest->rb1_bytes_min_since_status
        );
        latest->rb1_bytes_max_since_status = EthAppPort_Max(
            open->rb1_bytes_max_since_status,
            latest->rb1_bytes_max_since_status
        );
        latest->sd_write_max_since_status_us = EthAppPort_Max(
            open->sd_write_max_since_status_us,
            latest->sd_write_max_since_status_us
        );
        latest->sd_sync_max_since_status_us = EthAppPort_Max(
            open->sd_sync_max_since_status_us,
            latest->sd_sync_max_since_status_us
        );
        latest->sd_store_block_max_since_status_us = EthAppPort_Max(
            open->sd_store_block_max_since_status_us,
            latest->sd_store_block_max_since_status_us
        );
        latest->sd_block_attempts_since_status +=
            open->sd_block_attempts_since_status;
        latest->sd_block_errors_since_status +=
            open->sd_block_errors_since_status;
        latest->sd_sync_skipped_since_status +=
            open->sd_sync_skipped_since_status;
    }

    StatusWindow     = *latest;
    StatusWindowOpen = true;
}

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

/* The CID and CSD were read once by MMCAdapter_initialize(): no SD traffic. */
static void EthAppPort_ReadCard(NetMsgCardType *card)
{
    SdCidRegisterType cid;
    LBA_t sector_count = 0U;

    if (SD_E_OK == MMCAdapter_GetCardId(&cid))
    {
        card->present             = 1U;
        card->manufacturer_id     = cid.manufacturerId;
        card->oem_id[0]           = cid.oemId[0];
        card->oem_id[1]           = cid.oemId[1];
        card->product_name[0]     = cid.productName[0];
        card->product_name[1]     = cid.productName[1];
        card->product_name[2]     = cid.productName[2];
        card->product_name[3]     = cid.productName[3];
        card->product_name[4]     = cid.productName[4];
        card->revision_major      = cid.revisionMajor;
        card->revision_minor      = cid.revisionMinor;
        card->serial_number       = cid.serialNumber;
        card->manufacturing_year  = cid.manufacturingYear;
        card->manufacturing_month = cid.manufacturingMonth;
    }

    if (RES_OK == MMCAdapter_GetSectorCount(&sector_count))
    {
        card->sector_count = (uint32_t)sector_count;
    }
}

static uint8_t EthAppPort_JobState(bool running)
{
    return running ? NET_MSG_JOB_RUNNING : NET_MSG_JOB_IDLE;
}

/* After the rest of the state: LOGGING and FW_VERIFY build on it. */
static void EthAppPort_ReadJobs(NetMsgStateType *state)
{
    bool start_pending = (0U != WebInterface_IsLogStartPendingHook());
    bool write_active  = (0U != WebInterface_IsFirmwareWriteActiveHook());
    /* An accepted start counts as logging until the tracer runs (D13). */
    bool logging   = (0U != state->tracer_running) || start_pending;
    bool verifying = (IAP_VERIFY_STATE_PENDING == state->fw_verify_state)
                     || (IAP_VERIFY_STATE_VERIFYING == state->fw_verify_state);

    state->jobs[NET_MSG_JOB_LOGGING]   = EthAppPort_JobState(logging);
    state->jobs[NET_MSG_JOB_FW_VERIFY] = EthAppPort_JobState(verifying);
    state->jobs[NET_MSG_JOB_FW_WRITE]  = EthAppPort_JobState(write_active);
}

static void EthAppPort_ReadState(NetMsgStateType *state)
{
    uint32_t verify_processed;
    uint32_t verify_total;
    bool tracer_running = true;
    bool frames_lost    = false;
    bool prealloc_error = false;

    memset(state, 0, sizeof(*state));

    (void)appCanLogGetFileHeadIndex(&state->log_head_index);
    (void)appCanLogGetFileTailIndex(&state->log_tail_index);
    state->log_capacity   = appCanLogGetLogFileCount();
    state->log_file_size  = appCanLogGetLogFileSize();
    state->log_file_count = appCanLogGetLogFileCount();
    state->cluster_size   = appCanLogGetClusterSize();
    SettingsHandler_GetCan1(&state->can1_baudrate, &state->can1_mode);
    SettingsHandler_GetCan2(&state->can2_baudrate, &state->can2_mode);
    /* Unknown counts as running: the IAP pages then refuse. */
    if (CAN_LOG_OK != appCanLogIsTracerRunning(&tracer_running))
    {
        tracer_running = true;
    }
    (void)appCanLogIsAnyFrameLost(&frames_lost);
    (void)appCanLogHasPreallocError(&prealloc_error);
    state->tracer_running = tracer_running ? 1U : 0U;
    state->frames_lost    = frames_lost ? 1U : 0U;
    state->prealloc_error = prealloc_error ? 1U : 0U;
    WebInterface_GetFirmwareVerifyStatusHook(
        &state->fw_verify_state,
        &verify_processed,
        &verify_total
    );
    state->fw_verified = WebInterface_IsFirmwareVerifiedHook();
    EthAppPort_ReadCard(&state->card);
    EthAppPort_ReadJobs(state);
}

static void EthAppPort_CopyErrorEntry(
    NetMsgErrorEntryType *dst,
    const ErrorRecorderEntryType *src
)
{
    dst->sequence = src->sequence;
    dst->id       = src->context.id;
    dst->code     = src->context.code;
    dst->arg0     = src->context.arg0;
    dst->arg1     = src->context.arg1;
    dst->line     = src->context.line;
    memcpy(dst->file, src->context.file, sizeof(dst->file));
    memcpy(dst->function, src->context.function, sizeof(dst->function));
}

static uint8_t EthAppPort_ReadErrors(NetMsgErrorSnapshotType *errors)
{
    ErrorRecorderSnapshotType recorder;

    if (0U != ErrorRecorder_GetSnapshot(&recorder))
    {
        return 0U;
    }

    errors->total_count       = recorder.total_count;
    errors->overwritten_count = recorder.overwritten_count;
    errors->first_valid       = recorder.first_valid;
    errors->last_valid        = recorder.last_valid;
    errors->recent_count      = recorder.recent_count;
    EthAppPort_CopyErrorEntry(&errors->first, &recorder.first);
    EthAppPort_CopyErrorEntry(&errors->last, &recorder.last);
    for (uint8_t i = 0U; i < recorder.recent_count; i++)
    {
        EthAppPort_CopyErrorEntry(&errors->recent[i], &recorder.recent[i]);
    }

    return 1U;
}

static EthAppPortStatusType
EthAppPort_ReadDebugCounters(NetMsgDebugCountersType *counters)
{
    RuntimeChecksDiagnosticsType diagnostics;
    CanAbsFdcanHealthStatsType can1_health = {0U};
    CanAbsFdcanHealthStatsType can2_health = {0U};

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

/* A getter that fails leaves its field at 0. */
static void EthAppPort_FillSnapshot(
    NetMsgSnapshotType *snapshot,
    const NetMsgStateType *state
)
{
    CanLogBufferTelemetryType buffer;
    FdcanStaticTxReplayStatsType tx_replay;
    CanAbsFdcanHealthStatsType health;
    uint8_t verify_state;

    memset(snapshot, 0, sizeof(*snapshot));

    snapshot->state = *state;
    (void)appCanLogGetFrameCount(&snapshot->frame_count);
    (void)appCanLogGetBusloadCan1(&snapshot->busload_can1);
    (void)appCanLogGetBusloadCan2(&snapshot->busload_can2);
    WebInterface_GetFirmwareVerifyStatusHook(
        &verify_state,
        &snapshot->fw_verify_processed,
        &snapshot->fw_verify_total
    );
    (void)CanAbs_GetRxHighWater_Can1(&snapshot->can_rx_highwater_can1);
    (void)CanAbs_GetRxHighWater_Can2(&snapshot->can_rx_highwater_can2);
    snapshot->can_rx_capacity = CanAbs_GetRxBufferCapacity();
    (void)CanAbs_GetHwRxFifoHighWater_Can1(&snapshot->hw_rx_fifo_highwater_can1
    );
    (void)CanAbs_GetHwRxFifoHighWater_Can2(&snapshot->hw_rx_fifo_highwater_can2
    );
    snapshot->hw_rx_fifo_capacity = CanAbs_GetHwRxFifoCapacity();
    (void)fdcan_msg_port_get_highwater_bytes(&snapshot->msg_port_highwater);
    snapshot->msg_port_capacity = fdcan_msg_port_get_capacity_bytes();
    (void)appCanLogGetSdTimingMaxUs(
        &snapshot->sd_write_max_us,
        &snapshot->sd_sync_max_us,
        &snapshot->sd_store_block_max_us
    );
    if (CAN_LOG_OK == appCanLogReadBufferTelemetry(&buffer))
    {
        EthAppPort_CopyBufferTelemetry(&snapshot->buffer, &buffer);
        EthAppPort_ExtendStatusWindow(&snapshot->buffer);
    }
    if (0U == CanAbs_GetStaticTxReplayStats_Can1(&tx_replay))
    {
        EthAppPort_CopyTxReplayStats(&snapshot->tx_replay_can1, &tx_replay);
    }
    if (0U == CanAbs_GetStaticTxReplayStats_Can2(&tx_replay))
    {
        EthAppPort_CopyTxReplayStats(&snapshot->tx_replay_can2, &tx_replay);
    }
    if (0U == CanAbs_GetFdcanHealth_Can1(&health))
    {
        EthAppPort_CopyFdcanHealth(&snapshot->fdcan_health_can1, &health);
    }
    if (0U == CanAbs_GetFdcanHealth_Can2(&health))
    {
        EthAppPort_CopyFdcanHealth(&snapshot->fdcan_health_can2, &health);
    }
    snapshot->debug_valid =
        (ETH_APP_PORT_OK == EthAppPort_ReadDebugCounters(&snapshot->debug))
            ? 1U
            : 0U;
    snapshot->errors_valid = EthAppPort_ReadErrors(&snapshot->errors);
}

/* Publishes when the discrete state changed or the period is over. */
static void EthAppPort_PublishSnapshot(void)
{
    NetMsgStateType state;
    uint32_t now = HAL_GetTick();
    bool first   = (0U == NetMsg_SnapshotSeq());

    EthAppPort_ReadState(&state);

    if (!first && (0 == memcmp(&state, &PublishedState, sizeof(state)))
        && ((now - PublishedTick) < NET_MSG_SNAPSHOT_PERIOD_MS))
    {
        return;
    }

    /* CanLogManager restarts the telemetry when the tracer starts. */
    if (first
        || ((0U != state.tracer_running)
            && (0U == PublishedState.tracer_running)))
    {
        StatusWindowOpen = false;
    }

    EthAppPort_FillSnapshot(NetMsg_SnapshotNext(), &state);
    NetMsg_SnapshotPublish();

    PublishedState = state;
    PublishedTick  = now;
}

/* --- SD card ------------------------------------------------------------ */

/* Opens CAN.LOG<file_index> for a download session. */
static EthAppPortStatusType
EthAppPort_LogFileOpen(uint32_t session, uint32_t file_index)
{
    char path[64U];
    int length;

    length = snprintf(
        path,
        sizeof(path),
        FILEHANDLER_PARTITION_NO "/logs/CAN.LOG%lu",
        (unsigned long)file_index
    );
    if ((length < 0) || ((size_t)length >= sizeof(path)))
    {
        return ETH_APP_PORT_NOT_OK;
    }

    if (FR_OK != FatFS_SD_OpenFileForRead(&LogReadFileDevice, path))
    {
        return ETH_APP_PORT_NOT_OK;
    }

    LogRead.session  = session;
    LogRead.position = 0U;
    return ETH_APP_PORT_OK;
}

/* Closes the file of the current session, if one is open. */
static void EthAppPort_LogFileClose(void)
{
    if (0U != LogRead.session)
    {
        (void)FatFS_SD_CloseFile(&LogReadFileDevice);
        LogRead.session = 0U;
    }
}

/* --- Application side ---------------------------------------------------- */

/* The running jobs that block a request now. From the live state: the
 * snapshot the web side checked may be older, and a message handled earlier
 * in the same drain may have started a job (D12). */
static uint8_t EthAppPort_BlockingJobs(uint16_t type)
{
    NetMsgStateType state;

    EthAppPort_ReadState(&state);
    return NetMsg_BlockingJobs(type, &state);
}

/* Every request gets exactly one reply. */
static void EthAppPort_SendReply(uint16_t type, const NetMsgReplyType *reply)
{
    ChannelStatusType sent = Channel_Send(
        &NetMsg_AppToNet,
        CHANNEL_PRIO_NORMAL,
        NET_MSG_REPLY_TYPE(type),
        reply,
        sizeof(*reply)
    );

    if (CHANNEL_E_OK != sent)
    {
        RepliesDropped++;
    }
}

/* The reply of a request without a chunk. */
static void EthAppPort_Reply(
    uint16_t type,
    uint32_t req_id,
    NetMsgReplyStatusType status,
    uint8_t blocked_by,
    uint8_t reason
)
{
    NetMsgReplyType reply;

    memset(&reply, 0, sizeof(reply));
    reply.req_id     = req_id;
    reply.status     = status;
    reply.blocked_by = blocked_by;
    reply.reason     = reason;
    reply.chunk      = NET_CHUNK_NONE;
    EthAppPort_SendReply(type, &reply);
}

/* Starts the logger unless a job blocks it; OK means accepted: the start is
 * pending and counts as logging from now on (D13), the logger runs a few
 * polls later. */
static void EthAppPort_HandleLogStart(const ChannelFrameType *frame)
{
    NetMsgLogStartType msg;
    uint8_t blocked;

    memcpy(&msg, frame->payload, sizeof(msg));

    blocked = EthAppPort_BlockingJobs(NET_REQ_LOG_START);
    if (0U != blocked)
    {
        EthAppPort_Reply(
            NET_REQ_LOG_START,
            msg.req_id,
            NET_MSG_REPLY_BLOCKED,
            blocked,
            0U
        );
        return;
    }

    WebInterface_GetActionHook(1U);
    EthAppPort_Reply(NET_REQ_LOG_START, msg.req_id, NET_MSG_REPLY_OK, 0U, 0U);
}

/* Stops the logger or a pending start. No job blocks it (an empty row), but
 * the check stays, so the table alone decides. */
static void EthAppPort_HandleLogStop(const ChannelFrameType *frame)
{
    NetMsgLogStopType msg;
    uint8_t blocked;

    memcpy(&msg, frame->payload, sizeof(msg));

    blocked = EthAppPort_BlockingJobs(NET_REQ_LOG_STOP);
    if (0U != blocked)
    {
        EthAppPort_Reply(
            NET_REQ_LOG_STOP,
            msg.req_id,
            NET_MSG_REPLY_BLOCKED,
            blocked,
            0U
        );
        return;
    }

    WebInterface_GetActionHook(0U);
    EthAppPort_Reply(NET_REQ_LOG_STOP, msg.req_id, NET_MSG_REPLY_OK, 0U, 0U);
}

/* Takes the CAN settings of one form unless a job blocks them: a running
 * logger is not reconfigured. */
static void EthAppPort_HandleSettings(const ChannelFrameType *frame)
{
    NetMsgSettingsType msg;
    uint8_t blocked;

    memcpy(&msg, frame->payload, sizeof(msg));

    blocked = EthAppPort_BlockingJobs(NET_REQ_SETTINGS);
    if (0U != blocked)
    {
        EthAppPort_Reply(
            NET_REQ_SETTINGS,
            msg.req_id,
            NET_MSG_REPLY_BLOCKED,
            blocked,
            0U
        );
        return;
    }

    SettingsHandler_SetCan1(msg.can1_baudrate, msg.can1_mode);
    SettingsHandler_SetCan2(msg.can2_baudrate, msg.can2_mode);
    if (msg.apply != 0U)
    {
        SettingsHandler_ApplyRequestCallback();
    }
    EthAppPort_Reply(NET_REQ_SETTINGS, msg.req_id, NET_MSG_REPLY_OK, 0U, 0U);
}

/* Erases the upload slot unless a job blocks it. */
static void EthAppPort_HandlePrepare(const ChannelFrameType *frame)
{
    NetMsgFwPrepareType msg;
    uint8_t blocked;
    uint8_t prepared;

    memcpy(&msg, frame->payload, sizeof(msg));

    blocked = EthAppPort_BlockingJobs(NET_REQ_FW_PREPARE);
    if (0U != blocked)
    {
        EthAppPort_Reply(
            NET_REQ_FW_PREPARE,
            msg.req_id,
            NET_MSG_REPLY_BLOCKED,
            blocked,
            0U
        );
        return;
    }

    prepared = WebInterface_PrepareFirmwareUploadHook();
    EthAppPort_Reply(
        NET_REQ_FW_PREPARE,
        msg.req_id,
        (0U != prepared) ? NET_MSG_REPLY_OK : NET_MSG_REPLY_FAILED,
        0U,
        0U
    );
}

/* Accepts the reboot into a verified image unless a job blocks it. The reboot
 * itself waits for the next EthAppPortApp_Process() (ApplyPending). */
static void EthAppPort_HandleApply(const ChannelFrameType *frame)
{
    NetMsgFwApplyType msg;
    uint8_t blocked;
    uint8_t verified;

    memcpy(&msg, frame->payload, sizeof(msg));

    blocked = EthAppPort_BlockingJobs(NET_REQ_FW_APPLY);
    if (0U != blocked)
    {
        EthAppPort_Reply(
            NET_REQ_FW_APPLY,
            msg.req_id,
            NET_MSG_REPLY_BLOCKED,
            blocked,
            0U
        );
        return;
    }

    verified = WebInterface_IsFirmwareVerifiedHook();
    if (0U == verified)
    {
        EthAppPort_Reply(
            NET_REQ_FW_APPLY,
            msg.req_id,
            NET_MSG_REPLY_FAILED,
            0U,
            NET_MSG_FW_APPLY_REASON_NOT_VERIFIED
        );
        return;
    }

    EthAppPort_Reply(NET_REQ_FW_APPLY, msg.req_id, NET_MSG_REPLY_OK, 0U, 0U);
    ApplyPending = true;
}

/* Ends a verify before an upload, unless a job blocks the upload. */
static void EthAppPort_HandleVerifyReset(const ChannelFrameType *frame)
{
    NetMsgFwVerifyResetType msg;
    uint8_t blocked;

    memcpy(&msg, frame->payload, sizeof(msg));

    blocked = EthAppPort_BlockingJobs(NET_REQ_FW_VERIFY_RESET);
    if (0U != blocked)
    {
        EthAppPort_Reply(
            NET_REQ_FW_VERIFY_RESET,
            msg.req_id,
            NET_MSG_REPLY_BLOCKED,
            blocked,
            0U
        );
        return;
    }

    WebInterface_ResetFirmwareVerifyHook();
    EthAppPort_Reply(
        NET_REQ_FW_VERIFY_RESET,
        msg.req_id,
        NET_MSG_REPLY_OK,
        0U,
        0U
    );
}

/* Starts the verify unless a job blocks it; OK means accepted, the progress
 * and the result are in the snapshot. */
static void EthAppPort_HandleVerify(const ChannelFrameType *frame)
{
    NetMsgFwVerifyType msg;
    uint8_t blocked;

    memcpy(&msg, frame->payload, sizeof(msg));

    blocked = EthAppPort_BlockingJobs(NET_REQ_FW_VERIFY);
    if (0U != blocked)
    {
        EthAppPort_Reply(
            NET_REQ_FW_VERIFY,
            msg.req_id,
            NET_MSG_REPLY_BLOCKED,
            blocked,
            0U
        );
        return;
    }

    WebInterface_RequestFirmwareVerifyHook();
    EthAppPort_Reply(NET_REQ_FW_VERIFY, msg.req_id, NET_MSG_REPLY_OK, 0U, 0U);
}

/* Reads the next bytes of a download into its chunk. The reply returns the
 * chunk in every case. */
static void EthAppPort_HandleLogRead(const ChannelFrameType *frame)
{
    NetMsgLogReadType msg;
    NetMsgLogReadReplyType data = {.len = 0U};
    NetMsgReplyType reply;
    uint8_t *chunk;
    uint8_t blocked;

    memcpy(&msg, frame->payload, sizeof(msg));

    memset(&reply, 0, sizeof(reply));
    reply.req_id = msg.req_id;
    reply.status = NET_MSG_REPLY_FAILED;
    reply.chunk  = msg.chunk;

    blocked = EthAppPort_BlockingJobs(NET_REQ_LOG_READ);
    if (0U != blocked)
    {
        reply.status     = NET_MSG_REPLY_BLOCKED;
        reply.blocked_by = blocked;
        EthAppPort_SendReply(NET_REQ_LOG_READ, &reply);
        return;
    }

    chunk = NetChunk_Data(msg.chunk, NET_CHUNK_OWNER_APP);
    if ((NULL == chunk) || (0U == msg.session) || (msg.len > NET_CHUNK_SIZE))
    {
        EthAppPort_SendReply(NET_REQ_LOG_READ, &reply);
        return;
    }

    /* A new session: the previous one's file closes. */
    if (msg.session != LogRead.session)
    {
        EthAppPortStatusType opened;

        EthAppPort_LogFileClose();
        opened = EthAppPort_LogFileOpen(msg.session, msg.file_index);
        if (ETH_APP_PORT_OK != opened)
        {
            EthAppPort_SendReply(NET_REQ_LOG_READ, &reply);
            return;
        }
    }

    /* Reads of a session come in order; FileHandler has no seek. */
    if (msg.offset != LogRead.position)
    {
        EthAppPort_SendReply(NET_REQ_LOG_READ, &reply);
        return;
    }

    if (FR_OK != FatFS_SD_ReadFile(&LogReadFileDevice, (char *)chunk, msg.len))
    {
        EthAppPort_SendReply(NET_REQ_LOG_READ, &reply);
        return;
    }

    LogRead.position += msg.len;
    data.len     = msg.len;
    reply.status = NET_MSG_REPLY_OK;
    memcpy(reply.data, &data, sizeof(data));
    EthAppPort_SendReply(NET_REQ_LOG_READ, &reply);
}

/* Ends a download, unless a read of a newer session has already replaced
 * it. Never refused. */
static void EthAppPort_HandleLogClose(const ChannelFrameType *frame)
{
    NetMsgLogCloseType msg;

    memcpy(&msg, frame->payload, sizeof(msg));

    if (msg.session == LogRead.session)
    {
        EthAppPort_LogFileClose();
    }
    EthAppPort_Reply(NET_REQ_LOG_CLOSE, msg.req_id, NET_MSG_REPLY_OK, 0U, 0U);
}

static void EthAppPort_HandleFrame(const ChannelFrameType *frame)
{
    switch (frame->type)
    {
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
    case NET_EVT_STATUS_WINDOW_REPORTED: {
        NetMsgStatusWindowReportedType msg;

        memcpy(&msg, frame->payload, sizeof(msg));
        /* A newer snapshot has already extended the window beyond what the
         * response showed: keep it, so the next response overlaps rather than
         * misses a peak. */
        if (msg.snapshot_seq == NetMsg_SnapshotSeq())
        {
            StatusWindowOpen = false;
        }
        break;
    }
    case NET_REQ_LOG_START:
        EthAppPort_HandleLogStart(frame);
        break;
    case NET_REQ_LOG_STOP:
        EthAppPort_HandleLogStop(frame);
        break;
    case NET_REQ_SETTINGS:
        EthAppPort_HandleSettings(frame);
        break;
    case NET_REQ_FW_PREPARE:
        EthAppPort_HandlePrepare(frame);
        break;
    case NET_REQ_FW_APPLY:
        EthAppPort_HandleApply(frame);
        break;
    case NET_REQ_FW_VERIFY_RESET:
        EthAppPort_HandleVerifyReset(frame);
        break;
    case NET_REQ_FW_VERIFY:
        EthAppPort_HandleVerify(frame);
        break;
    case NET_REQ_LOG_READ:
        EthAppPort_HandleLogRead(frame);
        break;
    case NET_REQ_LOG_CLOSE:
        EthAppPort_HandleLogClose(frame);
        break;
    default:
        break;
    }
}

void EthAppPortApp_Process(void)
{
    ChannelFrameType frame;

    /* Since the last call, the web side has drained the reply and sent the
     * response (Core0Task0: EthAppPortNet_Process() runs in between). */
    if (ApplyPending)
    {
        ApplyPending = false;
        WebInterface_RequestFirmwareApplyHook();
    }

    while (CHANNEL_E_OK == Channel_Receive(&NetMsg_NetToApp, &frame))
    {
        EthAppPort_HandleFrame(&frame);
    }

    EthAppPort_PublishSnapshot();
}
