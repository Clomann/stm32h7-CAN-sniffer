#include "lwip/apps/fs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fs_custom.h"
#include "fs_custom_internal.h"
#include "EthAppPort.h"

#if LWIP_HTTPD_CUSTOM_FILES

#define CANLOG_STATUS_STRING                                                   \
    "{ "                                                                       \
    "\"active\":%s,\"frames_lost\":%s,\"prealloc_errors\":%s,\"frames_total_"  \
    "hi\":%lu,\"frames_total_lo\":%lu,\"bus_load_1\":%.2f,\"bus_load_2\":%."   \
    "2f,\"rb1_bytes_capacity\":%lu,\"rb1_bytes_now\":%lu,\"rb1_bytes_"         \
    "highwater\":%lu,\"rb1_bytes_highwater_pct\":%.2f,\"rb1_bytes_min_"        \
    "since_status\":%lu,\"rb1_bytes_max_since_status\":%lu,\"rb1_bytes_at_"    \
    "last_sd_block_start\":%lu,\"rb1_bytes_at_last_sd_block_end_before_"       \
    "consume\":%lu,\"rb1_bytes_at_last_sd_block_end_after_consume\":%lu,"      \
    "\"sd_block_attempts_since_status\":%lu,\"sd_blocks_written_since_"        \
    "status\":%lu,\"sd_block_errors_since_status\":%lu,\"sd_last_block_"       \
    "frames\":%lu,\"sd_write_last_us\":%lu,\"sd_sync_last_us\":%lu,"           \
    "\"sd_store_block_last_us\":%lu,\"sd_write_max_since_status_us\":%lu,"     \
    "\"sd_sync_max_since_status_us\":%lu,\"sd_store_block_max_since_status_"   \
    "us\":%lu,\"sd_store_block_avg_since_status_us\":%lu,"                     \
    "\"sd_sync_skipped_since_status\":%lu,"                                    \
    "\"can1_rx_highwater_pct\":%.2f,\"can2_rx_highwater_pct\":%.2f,"           \
    "\"can1_hw_rx_fifo_highwater_pct\":%.2f,\"can2_hw_rx_fifo_highwater_"      \
    "pct\":%.2f,\"fdcan_msg_port_highwater_pct\":%.2f,"                        \
    "\"can1_psr\":%lu,\"can1_ecr\":%lu,\"can1_rxf0s\":%lu,\"can1_ir\":"        \
    "%lu,\"can1_psr_latched\":%lu,\"can1_ecr_latched\":%lu,"                   \
    "\"can1_rxf0s_latched\":%lu,\"can1_ir_latched\":%lu,"                      \
    "\"can2_psr\":%lu,\"can2_ecr\":%lu,\"can2_rxf0s\":%lu,\"can2_ir\":"        \
    "%lu,\"can2_psr_latched\":%lu,\"can2_ecr_latched\":%lu,"                   \
    "\"can2_rxf0s_latched\":%lu,\"can2_ir_latched\":%lu,"                      \
    "\"sd_write_max_us\":%lu,\"sd_sync_max_us\":%lu,\"sd_store_block_max_"     \
    "us\":"                                                                    \
    "%lu,\"can1_tx_replay_requests\":%lu,\"can1_tx_replay_completed\":%lu,"    \
    "\"can1_tx_replay_irqs\":%lu,\"can1_tx_replay_last_completed_mask\":%lu,"  \
    "\"can1_tx_replay_buffer_mask\":%lu,\"can1_tx_replay_next_id_offset\":"    \
    "%lu,\"can1_tx_replay_txbrp\":%lu,"                                        \
    "\"can1_tx_replay_txbto\":%lu,\"can1_tx_replay_txbcf\":%lu,"               \
    "\"can1_tx_replay_psr\":%lu,\"can1_tx_replay_ecr\":%lu,"                   \
    "\"can1_tx_replay_reload_errors\":%lu,\"can1_tx_replay_active\":%s,"       \
    "\"can2_tx_replay_requests\":%lu,\"can2_tx_replay_completed\":%lu,"        \
    "\"can2_tx_replay_irqs\":%lu,\"can2_tx_replay_last_completed_mask\":%lu,"  \
    "\"can2_tx_replay_buffer_mask\":%lu,\"can2_tx_replay_next_id_offset\":"    \
    "%lu,\"can2_tx_replay_txbrp\":%lu,"                                        \
    "\"can2_tx_replay_txbto\":%lu,\"can2_tx_replay_txbcf\":%lu,"               \
    "\"can2_tx_replay_psr\":%lu,\"can2_tx_replay_ecr\":%lu,"                   \
    "\"can2_tx_replay_reload_errors\":%lu,\"can2_tx_replay_active\":%s}"

#define CANLOG_DEBUG_COUNTER_PAIR(name)                                        \
    "\"" name "_hi\":%lu,\"" name "_lo\":%lu"

#define CANLOG_DEBUG_STRING                                                    \
    "{ " CANLOG_DEBUG_COUNTER_PAIR("can_rx_frames"                             \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can_rx_dropped_frames"                    \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can1_rx_dropped_frames"                   \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can2_rx_dropped_frames"                   \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("bridge_ingress_frames"                    \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("logger_ingress_frames"                    \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("bridge_logger_backlog_frames"             \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("logger_buffer_rejected_frames"            \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("logger_buffer_full_frames"                \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can1_sequence_gap_frames"                 \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can2_sequence_gap_frames"                 \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can1_id_sequence_errors"                  \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can2_id_sequence_errors"                  \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("sd_buffer_ingress_frames"                 \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("sd_buffer_egress_frames"                  \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("sd_buffer_dropped_frames"                 \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("sd_blocks_written"                        \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("message_port_dropped_frames"              \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("runtime_check_error_calls"                \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can1_rx_fifo0_lost_events"                \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can2_rx_fifo0_lost_events"                \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can1_protocol_error_events"               \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can2_protocol_error_events"               \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can1_error_warning_events"                \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can2_error_warning_events"                \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can1_error_passive_events"                \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can2_error_passive_events"                \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can1_bus_off_events"                      \
    ) "," CANLOG_DEBUG_COUNTER_PAIR("can2_bus_off_events") "}"

#define CANLOG_DEBUG_ERROR_STRING                                              \
    "{\"error_reason\":\"%s\",\"payload_size\":%lu,\"max_size\":%lu}"

static bool FsCustom_AppendErrorEntry(
    char *buffer,
    size_t buffer_size,
    size_t *offset,
    const NetMsgErrorEntryType *entry
)
{
    char file[NET_MSG_ERROR_FILE_LENGTH + 1U];
    char function[NET_MSG_ERROR_FUNCTION_LENGTH + 1U];

    if (NULL == entry)
    {
        return FsCustom_AppendJson(buffer, buffer_size, offset, "null");
    }

    memcpy(file, entry->file, NET_MSG_ERROR_FILE_LENGTH);
    file[NET_MSG_ERROR_FILE_LENGTH] = '\0';
    memcpy(function, entry->function, NET_MSG_ERROR_FUNCTION_LENGTH);
    function[NET_MSG_ERROR_FUNCTION_LENGTH] = '\0';

    return FsCustom_AppendJson(
        buffer,
        buffer_size,
        offset,
        "{\"seq\":%lu,\"id\":%lu,\"code\":%lu,\"line\":%u,"
        "\"arg0\":%lu,\"arg1\":%lu,\"file\":\"%s\",\"function\":\"%s\"}",
        (unsigned long)entry->sequence,
        (unsigned long)entry->id,
        (unsigned long)entry->code,
        (unsigned int)entry->line,
        (unsigned long)entry->arg0,
        (unsigned long)entry->arg1,
        file,
        function
    );
}

static bool FsCustom_AppendErrorEntryOrNull(
    char *buffer,
    size_t buffer_size,
    size_t *offset,
    uint8_t valid,
    const NetMsgErrorEntryType *entry
)
{
    return (0U != valid)
               ? FsCustom_AppendErrorEntry(buffer, buffer_size, offset, entry)
               : FsCustom_AppendJson(buffer, buffer_size, offset, "null");
}

static bool FsCustom_BuildErrorRecorderJson(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    const NetMsgSnapshotType *Latest        = EthAppPort_GetSnapshot();
    const NetMsgErrorSnapshotType *Snapshot = &Latest->errors;
    size_t offset                           = 0U;

    if ((NULL == buffer) || (NULL == payload_size)
        || (0U == Latest->errors_valid))
    {
        return false;
    }

    if (!FsCustom_AppendJson(
            buffer,
            buffer_size,
            &offset,
            "{\"total\":%lu,\"overwritten\":%lu,\"first\":",
            (unsigned long)Snapshot->total_count,
            (unsigned long)Snapshot->overwritten_count
        ))
    {
        return false;
    }

    if (!FsCustom_AppendErrorEntryOrNull(
            buffer,
            buffer_size,
            &offset,
            Snapshot->first_valid,
            &Snapshot->first
        ))
    {
        return false;
    }

    if (!FsCustom_AppendJson(buffer, buffer_size, &offset, ",\"last\":"))
    {
        return false;
    }

    if (!FsCustom_AppendErrorEntryOrNull(
            buffer,
            buffer_size,
            &offset,
            Snapshot->last_valid,
            &Snapshot->last
        ))
    {
        return false;
    }

    if (!FsCustom_AppendJson(
            buffer,
            buffer_size,
            &offset,
            ",\"recent_count\":%u,\"recent\":[",
            (unsigned int)Snapshot->recent_count
        ))
    {
        return false;
    }

    for (uint8_t i = 0U; i < Snapshot->recent_count; i++)
    {
        if ((i > 0U) && !FsCustom_AppendJson(buffer, buffer_size, &offset, ","))
        {
            return false;
        }

        if (!FsCustom_AppendErrorEntry(
                buffer,
                buffer_size,
                &offset,
                &Snapshot->recent[i]
            ))
        {
            return false;
        }
    }

    if (!FsCustom_AppendJson(buffer, buffer_size, &offset, "]}"))
    {
        return false;
    }

    *payload_size = offset;
    return true;
}

bool FsCustomLogger_RenderStatus(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    const NetMsgSnapshotType *Snapshot = EthAppPort_GetSnapshot();
    const NetMsgCanLogBufferTelemetryType *BufferTelemetry = &Snapshot->buffer;
    const NetMsgStaticTxReplayStatsType *Can1TxReplayStats =
        &Snapshot->tx_replay_can1;
    const NetMsgStaticTxReplayStatsType *Can2TxReplayStats =
        &Snapshot->tx_replay_can2;
    const NetMsgFdcanHealthStatsType *Can1FdcanHealth =
        &Snapshot->fdcan_health_can1;
    const NetMsgFdcanHealthStatsType *Can2FdcanHealth =
        &Snapshot->fdcan_health_can2;
    float Rb1BytesHighWaterPct           = 0.0f;
    float CanAbsRxHighWaterPctCan1       = 0.0f;
    float CanAbsRxHighWaterPctCan2       = 0.0f;
    float CanAbsHwRxFifoHighWaterPctCan1 = 0.0f;
    float CanAbsHwRxFifoHighWaterPctCan2 = 0.0f;
    float FdcanMsgPortHighWaterPct       = 0.0f;
    unsigned long FrameCountHi           = U64_HI(Snapshot->frame_count);
    unsigned long FrameCountLo           = U64_LO(Snapshot->frame_count);

    if (BufferTelemetry->rb1_bytes_capacity > 0U)
    {
        Rb1BytesHighWaterPct = (float)BufferTelemetry->rb1_bytes_highwater
                               * 100.0f
                               / (float)BufferTelemetry->rb1_bytes_capacity;
    }
    if (Snapshot->can_rx_capacity > 0U)
    {
        CanAbsRxHighWaterPctCan1 = (float)Snapshot->can_rx_highwater_can1
                                   * 100.0f / (float)Snapshot->can_rx_capacity;
        CanAbsRxHighWaterPctCan2 = (float)Snapshot->can_rx_highwater_can2
                                   * 100.0f / (float)Snapshot->can_rx_capacity;
    }
    if (Snapshot->hw_rx_fifo_capacity > 0U)
    {
        CanAbsHwRxFifoHighWaterPctCan1 =
            (float)Snapshot->hw_rx_fifo_highwater_can1 * 100.0f
            / (float)Snapshot->hw_rx_fifo_capacity;
        CanAbsHwRxFifoHighWaterPctCan2 =
            (float)Snapshot->hw_rx_fifo_highwater_can2 * 100.0f
            / (float)Snapshot->hw_rx_fifo_capacity;
    }
    if (Snapshot->msg_port_capacity > 0U)
    {
        FdcanMsgPortHighWaterPct = (float)Snapshot->msg_port_highwater * 100.0f
                                   / (float)Snapshot->msg_port_capacity;
    }

    int n = snprintf(
        buffer,
        buffer_size,
        CANLOG_STATUS_STRING,
        Snapshot->state.tracer_running ? "true" : "false",
        Snapshot->state.frames_lost ? "true" : "false",
        Snapshot->state.prealloc_error ? "true" : "false",
        FrameCountHi,
        FrameCountLo,
        (double)Snapshot->busload_can1,
        (double)Snapshot->busload_can2,
        (unsigned long)BufferTelemetry->rb1_bytes_capacity,
        (unsigned long)BufferTelemetry->rb1_bytes_now,
        (unsigned long)BufferTelemetry->rb1_bytes_highwater,
        (double)Rb1BytesHighWaterPct,
        (unsigned long)BufferTelemetry->rb1_bytes_min_since_status,
        (unsigned long)BufferTelemetry->rb1_bytes_max_since_status,
        (unsigned long)BufferTelemetry->rb1_bytes_at_last_sd_block_start,
        (unsigned long
        )BufferTelemetry->rb1_bytes_at_last_sd_block_end_before_consume,
        (unsigned long
        )BufferTelemetry->rb1_bytes_at_last_sd_block_end_after_consume,
        (unsigned long)BufferTelemetry->sd_block_attempts_since_status,
        (unsigned long)BufferTelemetry->sd_blocks_written_since_status,
        (unsigned long)BufferTelemetry->sd_block_errors_since_status,
        (unsigned long)BufferTelemetry->sd_last_block_frames,
        (unsigned long)BufferTelemetry->sd_write_last_us,
        (unsigned long)BufferTelemetry->sd_sync_last_us,
        (unsigned long)BufferTelemetry->sd_store_block_last_us,
        (unsigned long)BufferTelemetry->sd_write_max_since_status_us,
        (unsigned long)BufferTelemetry->sd_sync_max_since_status_us,
        (unsigned long)BufferTelemetry->sd_store_block_max_since_status_us,
        (unsigned long)BufferTelemetry->sd_store_block_avg_since_status_us,
        (unsigned long)BufferTelemetry->sd_sync_skipped_since_status,
        (double)CanAbsRxHighWaterPctCan1,
        (double)CanAbsRxHighWaterPctCan2,
        (double)CanAbsHwRxFifoHighWaterPctCan1,
        (double)CanAbsHwRxFifoHighWaterPctCan2,
        (double)FdcanMsgPortHighWaterPct,
        (unsigned long)Can1FdcanHealth->protocol_status,
        (unsigned long)Can1FdcanHealth->error_counter,
        (unsigned long)Can1FdcanHealth->rx_fifo0_status,
        (unsigned long)Can1FdcanHealth->interrupt_flags,
        (unsigned long)Can1FdcanHealth->protocol_status_latched,
        (unsigned long)Can1FdcanHealth->error_counter_latched,
        (unsigned long)Can1FdcanHealth->rx_fifo0_status_latched,
        (unsigned long)Can1FdcanHealth->interrupt_flags_latched,
        (unsigned long)Can2FdcanHealth->protocol_status,
        (unsigned long)Can2FdcanHealth->error_counter,
        (unsigned long)Can2FdcanHealth->rx_fifo0_status,
        (unsigned long)Can2FdcanHealth->interrupt_flags,
        (unsigned long)Can2FdcanHealth->protocol_status_latched,
        (unsigned long)Can2FdcanHealth->error_counter_latched,
        (unsigned long)Can2FdcanHealth->rx_fifo0_status_latched,
        (unsigned long)Can2FdcanHealth->interrupt_flags_latched,
        (unsigned long)Snapshot->sd_write_max_us,
        (unsigned long)Snapshot->sd_sync_max_us,
        (unsigned long)Snapshot->sd_store_block_max_us,
        (unsigned long)Can1TxReplayStats->requests,
        (unsigned long)Can1TxReplayStats->completed,
        (unsigned long)Can1TxReplayStats->irqs,
        (unsigned long)Can1TxReplayStats->last_completed_mask,
        (unsigned long)Can1TxReplayStats->buffer_mask,
        (unsigned long)Can1TxReplayStats->next_id_offset,
        (unsigned long)Can1TxReplayStats->tx_pending,
        (unsigned long)Can1TxReplayStats->tx_occurred,
        (unsigned long)Can1TxReplayStats->tx_cancelled,
        (unsigned long)Can1TxReplayStats->protocol_status,
        (unsigned long)Can1TxReplayStats->error_counter,
        (unsigned long)Can1TxReplayStats->reload_errors,
        Can1TxReplayStats->active ? "true" : "false",
        (unsigned long)Can2TxReplayStats->requests,
        (unsigned long)Can2TxReplayStats->completed,
        (unsigned long)Can2TxReplayStats->irqs,
        (unsigned long)Can2TxReplayStats->last_completed_mask,
        (unsigned long)Can2TxReplayStats->buffer_mask,
        (unsigned long)Can2TxReplayStats->next_id_offset,
        (unsigned long)Can2TxReplayStats->tx_pending,
        (unsigned long)Can2TxReplayStats->tx_occurred,
        (unsigned long)Can2TxReplayStats->tx_cancelled,
        (unsigned long)Can2TxReplayStats->protocol_status,
        (unsigned long)Can2TxReplayStats->error_counter,
        (unsigned long)Can2TxReplayStats->reload_errors,
        Can2TxReplayStats->active ? "true" : "false"
    );

    if (n < 0 || (size_t)n >= buffer_size)
    {
        return false;
    }

    EthAppPort_StatusWindowReported();

    *payload_size = (size_t)n;
    return true;
}

bool FsCustomLogger_RenderDebug(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    const NetMsgSnapshotType *Latest        = EthAppPort_GetSnapshot();
    const NetMsgDebugCountersType *Snapshot = &Latest->debug;
    int n                                   = 0;

    if (0U == Latest->debug_valid)
    {
        return false;
    }

    n = snprintf(
        buffer,
        buffer_size,
        CANLOG_DEBUG_STRING,
        U64_HI(Snapshot->can_rx_frames),
        U64_LO(Snapshot->can_rx_frames),
        U64_HI(Snapshot->can_rx_dropped_frames),
        U64_LO(Snapshot->can_rx_dropped_frames),
        U64_HI(Snapshot->can1_rx_dropped_frames),
        U64_LO(Snapshot->can1_rx_dropped_frames),
        U64_HI(Snapshot->can2_rx_dropped_frames),
        U64_LO(Snapshot->can2_rx_dropped_frames),
        U64_HI(Snapshot->bridge_ingress_frames),
        U64_LO(Snapshot->bridge_ingress_frames),
        U64_HI(Snapshot->logger_ingress_frames),
        U64_LO(Snapshot->logger_ingress_frames),
        U64_HI(Snapshot->bridge_logger_backlog_frames),
        U64_LO(Snapshot->bridge_logger_backlog_frames),
        U64_HI(Snapshot->logger_buffer_rejected_frames),
        U64_LO(Snapshot->logger_buffer_rejected_frames),
        U64_HI(Snapshot->logger_buffer_full_frames),
        U64_LO(Snapshot->logger_buffer_full_frames),
        U64_HI(Snapshot->can1_sequence_gap_frames),
        U64_LO(Snapshot->can1_sequence_gap_frames),
        U64_HI(Snapshot->can2_sequence_gap_frames),
        U64_LO(Snapshot->can2_sequence_gap_frames),
        U64_HI(Snapshot->can1_id_sequence_errors),
        U64_LO(Snapshot->can1_id_sequence_errors),
        U64_HI(Snapshot->can2_id_sequence_errors),
        U64_LO(Snapshot->can2_id_sequence_errors),
        U64_HI(Snapshot->sd_buffer_ingress_frames),
        U64_LO(Snapshot->sd_buffer_ingress_frames),
        U64_HI(Snapshot->sd_buffer_egress_frames),
        U64_LO(Snapshot->sd_buffer_egress_frames),
        U64_HI(Snapshot->sd_buffer_dropped_frames),
        U64_LO(Snapshot->sd_buffer_dropped_frames),
        U64_HI(Snapshot->sd_blocks_written),
        U64_LO(Snapshot->sd_blocks_written),
        U64_HI(Snapshot->message_port_dropped_frames),
        U64_LO(Snapshot->message_port_dropped_frames),
        U64_HI(Snapshot->runtime_check_error_calls),
        U64_LO(Snapshot->runtime_check_error_calls),
        U64_HI(Snapshot->can1_rx_fifo0_lost_events),
        U64_LO(Snapshot->can1_rx_fifo0_lost_events),
        U64_HI(Snapshot->can2_rx_fifo0_lost_events),
        U64_LO(Snapshot->can2_rx_fifo0_lost_events),
        U64_HI(Snapshot->can1_protocol_error_events),
        U64_LO(Snapshot->can1_protocol_error_events),
        U64_HI(Snapshot->can2_protocol_error_events),
        U64_LO(Snapshot->can2_protocol_error_events),
        U64_HI(Snapshot->can1_error_warning_events),
        U64_LO(Snapshot->can1_error_warning_events),
        U64_HI(Snapshot->can2_error_warning_events),
        U64_LO(Snapshot->can2_error_warning_events),
        U64_HI(Snapshot->can1_error_passive_events),
        U64_LO(Snapshot->can1_error_passive_events),
        U64_HI(Snapshot->can2_error_passive_events),
        U64_LO(Snapshot->can2_error_passive_events),
        U64_HI(Snapshot->can1_bus_off_events),
        U64_LO(Snapshot->can1_bus_off_events),
        U64_HI(Snapshot->can2_bus_off_events),
        U64_LO(Snapshot->can2_bus_off_events)
    );

    if (n < 0 || (size_t)n >= buffer_size)
    {
        unsigned long PayloadSize = 0UL;
        const char *Reason        = "debug_payload_format_failed";

        if (n >= 0)
        {
            PayloadSize = (unsigned long)n;
            Reason      = "debug_payload_too_large";
        }

        n = snprintf(
            buffer,
            buffer_size,
            CANLOG_DEBUG_ERROR_STRING,
            Reason,
            PayloadSize,
            (unsigned long)buffer_size
        );
        if (n < 0 || (size_t)n >= buffer_size)
        {
            return false;
        }
    }

    *payload_size = (size_t)n;
    return true;
}

bool FsCustomLogger_RenderErrors(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    size_t ErrorPayloadSize = 0U;
    int ErrorDataSize;

    if (FsCustom_BuildErrorRecorderJson(buffer, buffer_size, &ErrorPayloadSize))
    {
        *payload_size = ErrorPayloadSize;
        return true;
    }

    ErrorDataSize = snprintf(
        buffer,
        buffer_size,
        CANLOG_DEBUG_ERROR_STRING,
        "error_recorder_payload_build_failed",
        (unsigned long)ErrorPayloadSize,
        (unsigned long)buffer_size
    );

    if ((ErrorDataSize < 0) || ((size_t)ErrorDataSize >= buffer_size))
    {
        return false;
    }

    *payload_size = (size_t)ErrorDataSize;
    return true;
}

#endif
