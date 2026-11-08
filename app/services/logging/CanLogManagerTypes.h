#pragma once

#include <stdint.h>

#define CLM_PARAMETER_ID_CAN1_BAUDRATE 1
#define CLM_PARAMETER_ID_CAN2_BAUDRATE 2
#define CLM_PARAMETER_ID_MAX           3

typedef uint8_t ClmParameterIdType;
typedef uint8_t ClmErrorType;

typedef enum
{
    CAN_LOG_OK = 0,
    CAN_LOG_NOT_OK,
    CAN_LOG_ERR_INIT_FAILED,
    CAN_LOG_ERR_FILE_OPEN,
    CAN_LOG_ERR_FILE_WRITE,
    CAN_LOG_ERR_FILE_ROTATE,
    CAN_LOG_ERR_INVALID_PARAM,
    CAN_LOG_ERR_INVALID_POINTER,
    CAN_LOG_ERR_NO_SPACE
} CanLogResult;

typedef struct CanLogControlDataType CanLogControlDataType;

/* Buffer and SD write telemetry. The *_since_status fields cover the time
 * since the previous appCanLogReadBufferTelemetry(). */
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
} CanLogBufferTelemetryType;
