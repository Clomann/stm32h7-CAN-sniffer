#pragma once

#include <stdint.h>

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
} FsCustomDebugSnapshotType;

typedef uint8_t (*FsCustomDebugProviderReadFn)(
    void *context,
    FsCustomDebugSnapshotType *snapshot
);

typedef struct
{
    void *context;
    FsCustomDebugProviderReadFn read;
} FsCustomDebugProviderType;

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
} FsCustomStaticTxReplayStatsType;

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
} FsCustomFdcanHealthStatsType;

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
} FsCustomCanLogBufferTelemetryType;

uint8_t FsCustom_SetDebugProvider(const FsCustomDebugProviderType *provider);

/* lwIP httpd custom-file hooks.
 * Defined in fs_custom.c and called from lwIP's own fs.c, so these must keep
 * external linkage. The vendored lwIP copy under libs/STM32_HAL is too old to
 * declare them in lwip/apps/fs.h, hence the prototypes here. */
struct fs_file;
int fs_open_custom(struct fs_file *file, const char *name);
uint8_t fs_canread_custom(struct fs_file *file);
uint8_t fs_wait_read_custom(
    struct fs_file *file,
    void (*callback_fn)(void *arg),
    void *callback_arg
);
int fs_read_async_custom(
    struct fs_file *file,
    char *buffer,
    int count,
    void (*callback_fn)(void *arg),
    void *callback_arg
);
void fs_close_custom(struct fs_file *file);
