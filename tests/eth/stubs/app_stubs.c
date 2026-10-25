/*
 * Application side of EthAppPort.h for the harness: replaces
 * app/cores/cm7/Src/EthAppPort.c. Calls are recorded in test_app_hooks;
 * values are canned. Settings go to the real SettingsHandler.c, which is
 * linked into the test, so the stubs below it (apply callback, FileHandler
 * parsing helpers) stay here too.
 */
#include <string.h>

#include "EthAppPort.h"
#include "SettingsHandler.h"
#include "FileHandler.h"
#include "http_cgi_ssi.h"
#include "httpd_post.h"

#include "test_app_hooks.h"

TestAppHooksType test_app_hooks;

void test_app_hooks_reset(void)
{
    memset(&test_app_hooks, 0, sizeof(test_app_hooks));

    test_app_hooks.prepare_fw_upload_result = 1U;
    /* Non-zero: fs_custom_logs.c takes the head index modulo the capacity. */
    test_app_hooks.canlog_capacity = 64U;
    test_app_hooks.log_file_size   = 4U * 1024U * 1024U;
    test_app_hooks.log_file_count  = 64U;
    test_app_hooks.cluster_size    = 32U * 1024U;
}

/* ===== Commands and firmware update (Core0Task0) ===== */

void EthAppPort_RequestAction(uint8_t action)
{
    test_app_hooks.get_action_calls++;
    test_app_hooks.last_action = action;
}

void EthAppPort_RequestFormatting(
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

void EthAppPort_ResetFirmwareVerify(void)
{
    test_app_hooks.reset_fw_verify_calls++;
}

void EthAppPort_RequestFirmwareVerify(void)
{
    test_app_hooks.request_fw_verify_calls++;
}

void EthAppPort_GetFirmwareVerifyStatus(
    uint8_t *state,
    uint32_t *processed,
    uint32_t *total
)
{
    *state     = test_app_hooks.fw_verify_state;
    *processed = test_app_hooks.fw_verify_processed;
    *total     = test_app_hooks.fw_verify_total;
}

uint8_t EthAppPort_IsFirmwareVerified(void)
{
    return test_app_hooks.fw_verified;
}

uint8_t EthAppPort_PrepareFirmwareUpload(void)
{
    test_app_hooks.prepare_fw_upload_calls++;
    return test_app_hooks.prepare_fw_upload_result;
}

void EthAppPort_RequestFirmwareApply(void)
{
    test_app_hooks.request_fw_apply_calls++;
}

/* ===== Settings: forwarded to the real SettingsHandler.c ===== */

void EthAppPort_SetSettings(
    int iIndex,
    int iNumParams,
    char *pcParam[],
    char *pcValue[]
)
{
    http_app_set_setting(iIndex, iNumParams, pcParam, pcValue);
}

int EthAppPort_GetSetting(int iIndex, char *pcInsert, int iInsertLen)
{
    return http_app_get_setting(iIndex, pcInsert, iInsertLen);
}

void EthAppPort_PostSetting(char *key, char *val)
{
    httpd_post_cb(key, val);
}

/* Called by SettingsHandler.c (Core0Task0.c in the firmware). */
void SettingsHandler_ApplyRequestCallback(void)
{
    test_app_hooks.settings_apply_calls++;
}

/* ===== Telemetry ===== */

uint8_t EthAppPort_GetCanLogHeadIndex(uint32_t *index)
{
    *index = test_app_hooks.canlog_head_index;
    return 0U;
}

uint8_t EthAppPort_GetCanLogTailIndex(uint32_t *index)
{
    *index = test_app_hooks.canlog_tail_index;
    return 0U;
}

uint8_t EthAppPort_GetCanLogCapacity(uint32_t *capacity)
{
    *capacity = test_app_hooks.canlog_capacity;
    return 0U;
}

uint8_t EthAppPort_GetCanLogFrameCount(uint64_t *count)
{
    *count = test_app_hooks.canlog_frame_count;
    return 0U;
}

uint8_t EthAppPort_IsTracerRunning(uint8_t *running)
{
    *running = test_app_hooks.tracer_running;
    return 0U;
}

_Bool EthAppPort_IsAnyFrameLostFlag(void)
{
    return 0;
}

uint8_t EthAppPort_GetPreallocErrorFlag(uint8_t *flag)
{
    *flag = 0U;
    return 0U;
}

uint8_t EthAppPort_GetBusloadCan1(float *busload)
{
    *busload = 0.0f;
    return 0U;
}

uint8_t EthAppPort_GetBusloadCan2(float *busload)
{
    *busload = 0.0f;
    return 0U;
}

uint8_t EthAppPort_GetCanAbsRxHighWaterCan1(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t EthAppPort_GetCanAbsRxHighWaterCan2(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t EthAppPort_GetCanAbsRxCapacity(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t EthAppPort_GetCanAbsHwRxFifoHighWaterCan1(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t EthAppPort_GetCanAbsHwRxFifoHighWaterCan2(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t EthAppPort_GetCanAbsHwRxFifoCapacity(uint32_t *frames)
{
    *frames = 0U;
    return 0U;
}

uint8_t
EthAppPort_GetStaticTxReplayStatsCan1(FsCustomStaticTxReplayStatsType *stats)
{
    memset(stats, 0, sizeof(*stats));
    return 0U;
}

uint8_t
EthAppPort_GetStaticTxReplayStatsCan2(FsCustomStaticTxReplayStatsType *stats)
{
    memset(stats, 0, sizeof(*stats));
    return 0U;
}

uint8_t EthAppPort_GetCanAbsFdcanHealthCan1(FsCustomFdcanHealthStatsType *stats)
{
    memset(stats, 0, sizeof(*stats));
    return 0U;
}

uint8_t EthAppPort_GetCanAbsFdcanHealthCan2(FsCustomFdcanHealthStatsType *stats)
{
    memset(stats, 0, sizeof(*stats));
    return 0U;
}

uint8_t EthAppPort_GetFdcanMsgPortHighWater(uint32_t *bytes)
{
    *bytes = 0U;
    return 0U;
}

uint8_t EthAppPort_GetFdcanMsgPortCapacity(uint32_t *bytes)
{
    *bytes = 0U;
    return 0U;
}

uint8_t EthAppPort_GetCanLogSdTimingMaxUs(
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
EthAppPort_GetCanLogBufferTelemetry(FsCustomCanLogBufferTelemetryType *telemetry
)
{
    memset(telemetry, 0, sizeof(*telemetry));
    return 0U;
}

uint32_t EthAppPort_GetLogFileSize(void)
{
    return test_app_hooks.log_file_size;
}

uint32_t EthAppPort_GetLogFileCount(void)
{
    return test_app_hooks.log_file_count;
}

uint32_t EthAppPort_GetClusterSize(void)
{
    return test_app_hooks.cluster_size;
}

uint8_t EthAppPort_GetErrorSnapshot(ErrorRecorderSnapshotType *snapshot)
{
    memset(snapshot, 0, sizeof(*snapshot));
    return 0U;
}

/* ===== Firmware ingest ===== */

UpdateIngestPipelineStatusType EthAppPort_FwIngestBegin(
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

UpdateIngestPipelineStatusType EthAppPort_FwIngestPush(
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
EthAppPort_FwIngestFinish(UpdateIngestPipelineContextType *context)
{
    test_app_hooks.ingest_finish_calls++;
    context->active = 0U;
    return UPDATE_INGEST_PIPELINE_E_OK;
}

UpdateIngestPipelineStatusType
EthAppPort_FwIngestAbort(UpdateIngestPipelineContextType *context)
{
    test_app_hooks.ingest_abort_calls++;
    memset(context, 0, sizeof(*context));
    return UPDATE_INGEST_PIPELINE_E_OK;
}

/* ===== Log file access: no SD card in the harness ===== */

EthAppPortStatusType EthAppPort_LogFileOpen(const char *name, uint32_t *size)
{
    (void)name;
    *size = 0U;
    return ETH_APP_PORT_NOT_OK;
}

EthAppPortStatusType EthAppPort_LogFileRead(char *data, uint32_t len)
{
    (void)data;
    (void)len;
    return ETH_APP_PORT_NOT_OK;
}

void EthAppPort_LogFileClose(void)
{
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

/* ===== SD card ===== */

EthAppPortStatusType EthAppPort_GetCardId(SdCidRegisterType *cid)
{
    memset(cid, 0, sizeof(*cid));
    return ETH_APP_PORT_NOT_OK;
}

EthAppPortStatusType EthAppPort_GetCardSectorCount(uint32_t *sector_count)
{
    (void)sector_count;
    return ETH_APP_PORT_NOT_OK;
}
