/*
 * Link-time replacements for the application functions that EthAppPort.c
 * (linked into the test) forwards to: WebInterface hooks, CanLogManager
 * telemetry, the IAP ingest pipeline, FatFS log access, the SD card adapter
 * and the ErrorRecorder. Calls are recorded in test_app_hooks; values are
 * canned. Settings go to the real SettingsHandler.c.
 */
#include <stdio.h>
#include <string.h>

#include "fs_custom.h"
#include "WebInterface.h"
#include "SettingsHandler.h"
#include "CanLogManager.h"
#include "ErrorRecorder.h"
#include "FileHandler.h"
#include "MmcAdapter.h"
#include "UpdateIngestPipeline.h"

#include "test_app_hooks.h"

TestAppHooksType test_app_hooks;

void test_app_hooks_reset(void)
{
    memset(&test_app_hooks, 0, sizeof(test_app_hooks));

    test_app_hooks.prepare_fw_upload_result = 1U;
    /* Non-zero: fs_custom_logs.c takes the head index modulo the capacity. */
    test_app_hooks.canlog_capacity  = 64U;
    test_app_hooks.log_file_size    = 4U * 1024U * 1024U;
    test_app_hooks.log_file_count   = 64U;
    test_app_hooks.cluster_size     = 32U * 1024U;
    test_app_hooks.log_file_fail_at = UINT32_MAX;
}

/* ===== WebInterface hooks ===== */

void WebInterface_GetActionHook(uint8_t action)
{
    test_app_hooks.get_action_calls++;
    test_app_hooks.last_action = action;
}

void WebInterface_RequestFormattingHook(
    uint32_t cluster_size,
    uint32_t log_file_size,
    uint32_t log_file_count
)
{
    test_app_hooks.request_formatting_calls++;
    test_app_hooks.last_cluster_size   = cluster_size;
    test_app_hooks.last_log_file_size  = log_file_size;
    test_app_hooks.last_log_file_count = log_file_count;
}

void WebInterface_ResetFirmwareVerifyHook(void)
{
    test_app_hooks.reset_fw_verify_calls++;
}

void WebInterface_RequestFirmwareVerifyHook(void)
{
    test_app_hooks.request_fw_verify_calls++;
}

void WebInterface_GetFirmwareVerifyStatusHook(
    uint8_t *state,
    uint32_t *processed,
    uint32_t *total
)
{
    *state     = test_app_hooks.fw_verify_state;
    *processed = test_app_hooks.fw_verify_processed;
    *total     = test_app_hooks.fw_verify_total;
}

uint8_t WebInterface_IsFirmwareVerifiedHook(void)
{
    return test_app_hooks.fw_verified;
}

uint8_t WebInterface_PrepareFirmwareUploadHook(void)
{
    test_app_hooks.prepare_fw_upload_calls++;
    return test_app_hooks.prepare_fw_upload_result;
}

void WebInterface_RequestFirmwareApplyHook(void)
{
    test_app_hooks.request_fw_apply_calls++;
}

void SettingsHandler_ApplyRequestCallback(void)
{
    test_app_hooks.settings_apply_calls++;
}

/* ===== CanLogManager telemetry ===== */

uint8_t FsCustom_GetCanLogHeadIndex(uint32_t *index)
{
    *index = test_app_hooks.canlog_head_index;
    return 0U;
}

uint8_t FsCustom_GetCanLogTailIndex(uint32_t *index)
{
    *index = test_app_hooks.canlog_tail_index;
    return 0U;
}

uint8_t FsCustom_GetCanLogCapacity(uint32_t *capacity)
{
    *capacity = test_app_hooks.canlog_capacity;
    return 0U;
}

uint8_t FsCustom_GetCanLogFrameCount(uint64_t *count)
{
    *count = test_app_hooks.canlog_frame_count;
    return 0U;
}

uint8_t FsCustom_IsTracerRunning(uint8_t *running)
{
    *running = test_app_hooks.tracer_running;
    return 0U;
}

_Bool FsCustom_IsAnyFrameLostFlag(void)
{
    return 0;
}

uint8_t FsCustom_GetPreallocErrorFlag(uint8_t *flag)
{
    *flag = 0U;
    return 0U;
}

uint8_t FsCustom_GetBusloadCan1(float *busload)
{
    *busload = 0.0f;
    return 0U;
}

uint8_t FsCustom_GetBusloadCan2(float *busload)
{
    *busload = 0.0f;
    return 0U;
}

uint8_t FsCustom_GetCanAbsRxHighWaterCan1(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t FsCustom_GetCanAbsRxHighWaterCan2(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t FsCustom_GetCanAbsRxCapacity(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t FsCustom_GetCanAbsHwRxFifoHighWaterCan1(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t FsCustom_GetCanAbsHwRxFifoHighWaterCan2(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t FsCustom_GetCanAbsHwRxFifoCapacity(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t
FsCustom_GetStaticTxReplayStatsCan1(FsCustomStaticTxReplayStatsType *stats)
{
    memset(stats, 0, sizeof(*stats));
    return 0U;
}

uint8_t
FsCustom_GetStaticTxReplayStatsCan2(FsCustomStaticTxReplayStatsType *stats)
{
    memset(stats, 0, sizeof(*stats));
    return 0U;
}

uint8_t FsCustom_GetCanAbsFdcanHealthCan1(FsCustomFdcanHealthStatsType *stats)
{
    memset(stats, 0, sizeof(*stats));
    return 0U;
}

uint8_t FsCustom_GetCanAbsFdcanHealthCan2(FsCustomFdcanHealthStatsType *stats)
{
    memset(stats, 0, sizeof(*stats));
    return 0U;
}

uint8_t FsCustom_GetFdcanMsgPortHighWater(uint32_t *bytes)
{
    *bytes = 0U;
    return 0U;
}

uint8_t FsCustom_GetFdcanMsgPortCapacity(uint32_t *bytes)
{
    *bytes = 0U;
    return 0U;
}

uint8_t FsCustom_GetCanLogSdTimingMaxUs(
    uint32_t *write_us,
    uint32_t *sync_us,
    uint32_t *store_block_us
)
{
    *write_us       = 0U;
    *sync_us        = 0U;
    *store_block_us = 0U;
    return 0U;
}

uint8_t
FsCustom_GetCanLogBufferTelemetry(FsCustomCanLogBufferTelemetryType *telemetry)
{
    memset(telemetry, 0, sizeof(*telemetry));
    return 0U;
}

uint32_t appCanLogGetLogFileSize(void)
{
    return test_app_hooks.log_file_size;
}

uint32_t appCanLogGetLogFileCount(void)
{
    return test_app_hooks.log_file_count;
}

uint32_t appCanLogGetClusterSize(void)
{
    return test_app_hooks.cluster_size;
}

/* ===== ErrorRecorder ===== */

uint8_t ErrorRecorder_GetSnapshot(ErrorRecorderSnapshotType *snapshot)
{
    memset(snapshot, 0, sizeof(*snapshot));
    return 0U;
}

/* ===== IAP ingest pipeline ===== */

UpdateIngestPipelineStatusType UpdateIngestPipeline_Begin(
    UpdateIngestPipelineContextType *context,
    uint32_t content_size
)
{
    test_app_hooks.ingest_begin_calls++;
    test_app_hooks.ingest_content_size = content_size;
    memset(context, 0, sizeof(*context));
    context->expected_size = content_size;
    context->active        = 1U;
    return UPDATE_INGEST_PIPELINE_E_OK;
}

UpdateIngestPipelineStatusType UpdateIngestPipeline_Push(
    UpdateIngestPipelineContextType *context,
    const uint8_t *data,
    size_t len
)
{
    size_t keep = 0U;

    if (test_app_hooks.ingest_bytes < TEST_APP_INGEST_CAPTURE_LEN)
    {
        keep = TEST_APP_INGEST_CAPTURE_LEN - test_app_hooks.ingest_bytes;
    }
    if (keep > len)
    {
        keep = len;
    }
    if (keep > 0U)
    {
        memcpy(
            &test_app_hooks.ingest_data[test_app_hooks.ingest_bytes],
            data,
            keep
        );
    }

    test_app_hooks.ingest_push_calls++;
    test_app_hooks.ingest_bytes += len;
    context->received_size += (uint32_t)len;
    return UPDATE_INGEST_PIPELINE_E_OK;
}

UpdateIngestPipelineStatusType
UpdateIngestPipeline_Finish(UpdateIngestPipelineContextType *context)
{
    test_app_hooks.ingest_finish_calls++;
    context->active = 0U;
    return UPDATE_INGEST_PIPELINE_E_OK;
}

UpdateIngestPipelineStatusType
UpdateIngestPipeline_Abort(UpdateIngestPipelineContextType *context)
{
    test_app_hooks.ingest_abort_calls++;
    memset(context, 0, sizeof(*context));
    return UPDATE_INGEST_PIPELINE_E_OK;
}

/* ===== FatFS log access (FileHandler.c): served from
 * test_app_hooks.log_file_data ===== */

FRESULT FatFS_SD_OpenFileForRead(FatFsDeviceType *dev, const char *name)
{
    (void)dev;
    test_app_hooks.log_file_open_calls++;
    (void)snprintf(
        test_app_hooks.log_file_open_name,
        sizeof(test_app_hooks.log_file_open_name),
        "%s",
        name
    );

    if (NULL == test_app_hooks.log_file_data)
    {
        return FR_NO_FILE;
    }

    test_app_hooks.log_file_pos = 0U;
    return FR_OK;
}

FRESULT FatFS_SD_GetFileSize(FatFsDeviceType *dev, uint32_t *size)
{
    (void)dev;
    *size = test_app_hooks.log_file_len;
    return FR_OK;
}

FRESULT FatFS_SD_ReadFile(FatFsDeviceType *dev, char *data, uint32_t len)
{
    uint32_t end = test_app_hooks.log_file_pos + len;

    (void)dev;
    test_app_hooks.log_file_read_calls++;

    if ((NULL == test_app_hooks.log_file_data)
        || (end > test_app_hooks.log_file_len)
        || (end > test_app_hooks.log_file_fail_at))
    {
        return FR_DISK_ERR;
    }

    memcpy(
        data,
        &test_app_hooks.log_file_data[test_app_hooks.log_file_pos],
        len
    );
    test_app_hooks.log_file_pos = end;
    return FR_OK;
}

FRESULT FatFS_SD_CloseFile(FatFsDeviceType *dev)
{
    (void)dev;
    test_app_hooks.log_file_close_calls++;
    return FR_OK;
}

/* Settings parsing helpers from FileHandler.c. Not found by default; tests of
 * the settings POST need the real parser here. */
int FileHandler_GetValue(
    char *buff,
    uint32_t buffLen,
    char const *key,
    uint32_t keyLen,
    char **value,
    size_t *valLen
)
{
    (void)buff;
    (void)buffLen;
    (void)key;
    (void)keyLen;
    (void)value;
    (void)valLen;
    return -1;
}

int FileHandler_ConvertToInteger(char *data, uint32_t *val, uint8_t base)
{
    (void)data;
    (void)val;
    (void)base;
    return -1;
}

/* ===== SD card adapter ===== */

uint8_t MMCAdapter_GetCardId(SdCidRegisterType *cid)
{
    memset(cid, 0, sizeof(*cid));
    return 1U;
}

uint8_t MMCAdapter_GetSectorCount(void *buff)
{
    (void)buff;
    return 1U;
}
