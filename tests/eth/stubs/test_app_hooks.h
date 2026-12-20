/*
 * Spy/canned state of the application functions EthAppPortApp.c forwards the
 * web code's calls to. Implemented in app_stubs.c; reset per test.
 */
#ifndef TEST_APP_HOOKS_H
#define TEST_APP_HOOKS_H

#include <stddef.h>
#include <stdint.h>

#include "CanLogManagerTypes.h"
#include "SdTypes.h"

/* UpdateIngestPipeline_Push() keeps this many bytes for the tests. */
#define TEST_APP_INGEST_CAPTURE_LEN (64U * 1024U)

typedef struct
{
    /* Commands and firmware update (Core0Task0.c in the firmware) */
    uint32_t get_action_calls;
    uint8_t last_action;
    uint32_t request_formatting_calls;
    uint32_t last_cluster_size;
    uint32_t last_log_file_size;
    uint32_t last_log_file_count;
    uint32_t reset_fw_verify_calls;
    uint32_t request_fw_verify_calls;
    uint32_t request_fw_apply_calls;
    uint32_t prepare_fw_upload_calls;
    uint8_t prepare_fw_upload_result;
    uint8_t fw_verified;
    uint8_t fw_verify_state;
    uint32_t fw_verify_processed;
    uint32_t fw_verify_total;
    uint8_t fw_write_active; /* an upload is writing the slot */
    uint8_t log_start_pending; /* a start was accepted, the tracer not yet up */
    uint32_t settings_apply_calls;

    /* Telemetry (CanLogManager.c) */
    uint32_t canlog_head_index;
    uint32_t canlog_tail_index;
    uint64_t canlog_frame_count;
    uint8_t tracer_running;
    uint32_t log_file_size;
    uint32_t log_file_count;
    uint32_t cluster_size;
    /* What the next read of the buffer telemetry returns; reading zeroes it. */
    CanLogBufferTelemetryType buffer_window;
    uint64_t debug_can_rx_frames;
    uint32_t error_total_count;

    /* Firmware ingest (UpdateIngestPipeline.c) */
    uint32_t ingest_begin_calls;
    uint32_t ingest_content_size;
    uint32_t ingest_push_calls;
    uint32_t ingest_finish_calls;
    uint32_t ingest_abort_calls;
    size_t ingest_bytes;
    uint8_t ingest_data[TEST_APP_INGEST_CAPTURE_LEN]; /* first bytes pushed */

    /* Log file on the SD card (FileHandler.c); no file while data is NULL */
    const uint8_t *log_file_data;
    uint32_t log_file_len;
    uint32_t log_file_fail_at; /* reads beyond this offset fail */
    uint32_t log_file_pos;
    uint8_t log_file_is_open; /* reads fail while it is closed */
    uint8_t prealloc_error; /* the log files are not all preallocated */
    uint32_t log_file_open_calls;
    uint32_t log_file_read_calls;
    uint32_t log_file_close_calls;
    char log_file_open_name[64];

    /* SD card (MmcAdapter.c): the CID and CSD read at disk initialisation */
    uint8_t card_present; /* 0: no valid CID */
    SdCidRegisterType card_cid;
    uint32_t card_sector_count; /* 0: the CSD could not be read */
} TestAppHooksType;

extern TestAppHooksType test_app_hooks;

/* Zeroes all counters and restores the default canned values. */
void test_app_hooks_reset(void);

#endif /* TEST_APP_HOOKS_H */
