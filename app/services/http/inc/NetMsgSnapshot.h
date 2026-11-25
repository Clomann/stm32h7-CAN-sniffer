#pragma once

/* The snapshot: telemetry and state the application side publishes for the
 * web code, which renders from the latest copy without calling the
 * application. Same rules as the NetMsg payloads (no pointers, no enums, no
 * bool), plus float, which is IEEE 754 on both cores. It does not fit a Channel
 * frame: NetMsg.h keeps it in a double buffer of its own.
 *
 * This header has the types only, so application modules that fill them need
 * no Channel. */

#include <stdint.h>

/* How often the continuous values are published. NetMsgStateType is published
 * as soon as it changes. */
#define NET_MSG_SNAPSHOT_PERIOD_MS 500U

#define NET_MSG_ERROR_FILE_LENGTH     20U
#define NET_MSG_ERROR_FUNCTION_LENGTH 64U
#define NET_MSG_ERROR_RECENT_COUNT    10U

typedef struct
{
    uint64_t can_rx_frames;
    uint64_t can_rx_dropped_frames;
    uint64_t can1_rx_dropped_frames;
    uint64_t can2_rx_dropped_frames;
    uint64_t bridge_ingress_frames;
    uint64_t logger_ingress_frames;
    uint64_t bridge_logger_backlog_frames;
    uint64_t logger_buffer_rejected_frames;
    uint64_t logger_buffer_full_frames;
    uint64_t can1_sequence_gap_frames;
    uint64_t can2_sequence_gap_frames;
    uint64_t can1_id_sequence_errors;
    uint64_t can2_id_sequence_errors;
    uint64_t sd_buffer_ingress_frames;
    uint64_t sd_buffer_egress_frames;
    uint64_t sd_buffer_dropped_frames;
    uint64_t sd_blocks_written;
    uint64_t message_port_dropped_frames;
    uint64_t runtime_check_error_calls;
    uint64_t can1_rx_fifo0_lost_events;
    uint64_t can2_rx_fifo0_lost_events;
    uint64_t can1_protocol_error_events;
    uint64_t can2_protocol_error_events;
    uint64_t can1_error_warning_events;
    uint64_t can2_error_warning_events;
    uint64_t can1_error_passive_events;
    uint64_t can2_error_passive_events;
    uint64_t can1_bus_off_events;
    uint64_t can2_bus_off_events;
} NetMsgDebugCountersType;

typedef struct
{
    uint32_t requests;
    uint32_t completed;
    uint32_t irqs;
    uint32_t last_completed_mask;
    uint32_t buffer_mask;
    uint32_t next_id_offset;
    uint32_t tx_pending;
    uint32_t tx_occurred;
    uint32_t tx_cancelled;
    uint32_t protocol_status;
    uint32_t error_counter;
    uint32_t reload_errors;
    uint8_t active;
} NetMsgStaticTxReplayStatsType;

typedef struct
{
    uint32_t protocol_status;
    uint32_t error_counter;
    uint32_t rx_fifo0_status;
    uint32_t interrupt_flags;
    uint32_t protocol_status_latched;
    uint32_t error_counter_latched;
    uint32_t rx_fifo0_status_latched;
    uint32_t interrupt_flags_latched;
    uint64_t rx_fifo0_lost_events;
    uint64_t protocol_error_events;
    uint64_t error_warning_events;
    uint64_t error_passive_events;
    uint64_t bus_off_events;
} NetMsgFdcanHealthStatsType;

/* The *_since_status fields cover the time since the last /logger/status
 * response (EthAppPort_StatusWindowReported()). */
typedef struct
{
    uint32_t rb1_bytes_capacity;
    uint32_t rb1_bytes_now;
    uint32_t rb1_bytes_highwater;
    uint32_t rb1_bytes_min_since_status;
    uint32_t rb1_bytes_max_since_status;
    uint32_t rb1_bytes_at_last_sd_block_start;
    uint32_t rb1_bytes_at_last_sd_block_end_before_consume;
    uint32_t rb1_bytes_at_last_sd_block_end_after_consume;
    uint32_t sd_block_attempts_since_status;
    uint32_t sd_blocks_written_since_status;
    uint32_t sd_block_errors_since_status;
    uint32_t sd_last_block_frames;
    uint32_t sd_write_last_us;
    uint32_t sd_sync_last_us;
    uint32_t sd_store_block_last_us;
    uint32_t sd_write_max_since_status_us;
    uint32_t sd_sync_max_since_status_us;
    uint32_t sd_store_block_max_since_status_us;
    uint32_t sd_store_block_avg_since_status_us;
    uint32_t sd_sync_skipped_since_status;
} NetMsgCanLogBufferTelemetryType;

typedef struct
{
    uint32_t sequence;
    uint32_t id;
    uint32_t code;
    uint32_t arg0;
    uint32_t arg1;
    uint16_t line;
    char file[NET_MSG_ERROR_FILE_LENGTH]; /* not terminated when full */
    char function[NET_MSG_ERROR_FUNCTION_LENGTH]; /* not terminated when full */
} NetMsgErrorEntryType;

typedef struct
{
    uint32_t total_count;
    uint32_t overwritten_count;
    uint8_t first_valid;
    uint8_t last_valid;
    uint8_t recent_count;
    NetMsgErrorEntryType first;
    NetMsgErrorEntryType last;
    NetMsgErrorEntryType recent[NET_MSG_ERROR_RECENT_COUNT];
} NetMsgErrorSnapshotType;

/* The SD card's identity (CID) and size (CSD), as read once at disk
 * initialisation. No padding: it is part of NetMsgStateType. */
typedef struct
{
    uint32_t serial_number;
    uint32_t sector_count; /* 0 if the CSD could not be read */
    uint16_t manufacturing_year;
    uint8_t present; /* 0 = no valid CID */
    uint8_t manufacturer_id;
    char oem_id[2]; /* raw CID bytes, not terminated */
    char product_name[5];
    uint8_t revision_major;
    uint8_t revision_minor;
    uint8_t manufacturing_month;
    uint8_t reserved[2];
} NetMsgCardType;

_Static_assert(sizeof(NetMsgCardType) == 24U, "NetMsgCardType has padding");

/* Long-running jobs of the application side, published in
 * NetMsgStateType.jobs[], indexed by job ID. Which job blocks which request is
 * NetMsg_BlockingJobs() (NetMsg.c). A job ID exists only once application code
 * sets it; free slots stay unnamed. */
#define NET_MSG_JOB_LOGGING   0U /* the CAN logger records or will start */
#define NET_MSG_JOB_FW_VERIFY 1U /* a firmware image is being verified */
#define NET_MSG_JOB_FW_WRITE  2U /* an upload is writing the slot */
#define NET_MSG_JOB_COUNT     8U /* capacity; job masks are uint8_t */

#define NET_MSG_JOB_IDLE    0U
#define NET_MSG_JOB_RUNNING 1U

#define NET_MSG_JOB_BIT(job) ((uint8_t)(1U << (job)))

/* Discrete state: a change is published at once. Compared as a whole, so it
 * must have no padding. */
typedef struct
{
    uint32_t log_head_index;
    uint32_t log_tail_index;
    uint32_t log_capacity;
    uint32_t log_file_size;
    uint32_t log_file_count;
    uint32_t cluster_size;
    uint32_t can1_baudrate; /* bit/s */
    uint32_t can2_baudrate;
    uint8_t can1_mode; /* 1 = normal, 2 = listen only, 3 = off */
    uint8_t can2_mode;
    uint8_t tracer_running;
    uint8_t frames_lost;
    uint8_t prealloc_error;
    uint8_t fw_verify_state;
    uint8_t fw_verified;
    uint8_t reserved;
    NetMsgCardType card;
    uint8_t jobs[NET_MSG_JOB_COUNT]; /* NET_MSG_JOB_IDLE / _RUNNING */
} NetMsgStateType;

_Static_assert(sizeof(NetMsgStateType) == 72U, "NetMsgStateType has padding");

typedef struct
{
    NetMsgStateType state;

    uint64_t frame_count;
    float busload_can1;
    float busload_can2;
    uint32_t fw_verify_processed;
    uint32_t fw_verify_total;
    uint32_t can_rx_highwater_can1;
    uint32_t can_rx_highwater_can2;
    uint32_t can_rx_capacity;
    uint32_t hw_rx_fifo_highwater_can1;
    uint32_t hw_rx_fifo_highwater_can2;
    uint32_t hw_rx_fifo_capacity;
    uint32_t msg_port_highwater;
    uint32_t msg_port_capacity;
    uint32_t sd_write_max_us;
    uint32_t sd_sync_max_us;
    uint32_t sd_store_block_max_us;
    NetMsgCanLogBufferTelemetryType buffer;
    NetMsgStaticTxReplayStatsType tx_replay_can1;
    NetMsgStaticTxReplayStatsType tx_replay_can2;
    NetMsgFdcanHealthStatsType fdcan_health_can1;
    NetMsgFdcanHealthStatsType fdcan_health_can2;

    uint8_t debug_valid; /* 0 = the counters could not be read */
    uint8_t errors_valid; /* 0 = the error recorder could not be read */
    NetMsgDebugCountersType debug;
    NetMsgErrorSnapshotType errors;
} NetMsgSnapshotType;
