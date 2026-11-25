#include "lwip/apps/fs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fs_custom.h"
#include "fs_custom_internal.h"
#include "httpd_post.h"
#include "EthAppPort.h"
#include "NetMsg.h"

#ifndef APP_VERSION
#define APP_VERSION "0.0.0-unknown"
#endif

#if LWIP_HTTPD_CUSTOM_FILES

#define IAP_VERIFY_STATE_IDLE      ((uint8_t)0u)
#define IAP_VERIFY_STATE_PENDING   ((uint8_t)1u)
#define IAP_VERIFY_STATE_VERIFYING ((uint8_t)2u)
#define IAP_VERIFY_STATE_VERIFIED  ((uint8_t)3u)
#define IAP_VERIFY_STATE_ERROR     ((uint8_t)4u)

#define IAP_STATUS_STRING                                                      \
    "{\"app_version\":\"%s\",\"logger_active\":%s,\"upload_ready\":%s,"        \
    "\"upload_state\":\"%s\","                                                 \
    "\"upload_received\":%lu,\"upload_total\":%lu,\"received\":%lu,"           \
    "\"total\":%lu,\"verify_state\":\"%s\","                                   \
    "\"verify_processed\":%lu,\"verify_total\":%lu,\"verified\":%s,"           \
    "\"apply_ready\":%s,\"error_reason\":\"%s\",\"ingest_status\":%lu}"

#define IAP_APPLY_RESULT_STRING   "{\"ok\":%s,\"reason\":\"%s\"}"
#define IAP_PREPARE_RESULT_STRING "{\"ok\":%s,\"reason\":\"%s\"}"

bool FsCustomIap_RenderStatus(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    const NetMsgSnapshotType *snapshot = EthAppPort_GetSnapshot();
    uint8_t is_logger_active           = snapshot->state.tracer_running;
    uint8_t upload_state               = HTTPD_IAP_UPLOAD_STATE_IDLE;
    uint8_t upload_ready               = 0u;
    uint8_t verify_state               = snapshot->state.fw_verify_state;
    uint8_t is_verified                = snapshot->state.fw_verified;
    uint8_t apply_ready                = 0u;
    uint8_t upload_error               = HTTPD_IAP_UPLOAD_ERROR_NONE;
    uint8_t ingest_status              = 0u;
    uint32_t upload_received           = 0u;
    uint32_t upload_total              = 0u;
    uint32_t verify_processed          = snapshot->fw_verify_processed;
    uint32_t verify_total              = snapshot->fw_verify_total;
    const char *upload_state_name      = "idle";
    const char *verify_state_name      = "idle";
    const char *error_reason_name      = "none";
    int n                              = 0;

    HttpdPost_GetIapUploadState(&upload_state, &upload_received, &upload_total);
    HttpdPost_GetIapUploadError(&upload_error, &ingest_status);
    upload_ready = HttpdPost_IsIapUploadReady();
    apply_ready  = (is_logger_active == 0u && is_verified != 0u) ? 1u : 0u;

    switch (upload_state)
    {
    case HTTPD_IAP_UPLOAD_STATE_IN_PROGRESS:
        upload_state_name = "in_progress";
        break;
    case HTTPD_IAP_UPLOAD_STATE_READY:
        upload_state_name = "ready";
        break;
    case HTTPD_IAP_UPLOAD_STATE_ERROR:
        upload_state_name = "error";
        break;
    case HTTPD_IAP_UPLOAD_STATE_IDLE:
    default:
        upload_state_name = "idle";
        break;
    }

    switch (verify_state)
    {
    case IAP_VERIFY_STATE_PENDING:
        verify_state_name = "pending";
        break;
    case IAP_VERIFY_STATE_VERIFYING:
        verify_state_name = "in_progress";
        break;
    case IAP_VERIFY_STATE_VERIFIED:
        verify_state_name = "verified";
        break;
    case IAP_VERIFY_STATE_ERROR:
        verify_state_name = "error";
        break;
    case IAP_VERIFY_STATE_IDLE:
    default:
        verify_state_name = "idle";
        break;
    }

    switch (upload_error)
    {
    case HTTPD_IAP_UPLOAD_ERROR_BEGIN:
        error_reason_name = "begin";
        break;
    case HTTPD_IAP_UPLOAD_ERROR_PUSH:
        error_reason_name = "push";
        break;
    case HTTPD_IAP_UPLOAD_ERROR_INCOMPLETE:
        error_reason_name = "incomplete";
        break;
    case HTTPD_IAP_UPLOAD_ERROR_FINISH:
        error_reason_name = "finish";
        break;
    case HTTPD_IAP_UPLOAD_ERROR_NONE:
    default:
        error_reason_name = "none";
        break;
    }

    n = snprintf(
        buffer,
        buffer_size,
        IAP_STATUS_STRING,
        APP_VERSION,
        is_logger_active ? "true" : "false",
        upload_ready ? "true" : "false",
        upload_state_name,
        (unsigned long)upload_received,
        (unsigned long)upload_total,
        (unsigned long)upload_received,
        (unsigned long)upload_total,
        verify_state_name,
        (unsigned long)verify_processed,
        (unsigned long)verify_total,
        is_verified ? "true" : "false",
        apply_ready ? "true" : "false",
        error_reason_name,
        (unsigned long)ingest_status
    );
    if (n < 0 || (size_t)n >= buffer_size)
    {
        n = snprintf(
            buffer,
            buffer_size,
            "{"
            "\"logger_active\":%s,"
            "\"upload_ready\":%s,"
            "\"upload_state\":\"error\","
            "\"upload_received\":%lu,"
            "\"upload_total\":%lu,"
            "\"received\":%lu,"
            "\"total\":%lu,"
            "\"verify_state\":\"error\","
            "\"verify_processed\":%lu,"
            "\"verify_total\":%lu,"
            "\"verified\":%s,"
            "\"apply_ready\":%s,"
            "\"error_reason\":\"status_payload_too_large\","
            "\"ingest_status\":%lu"
            "}",
            is_logger_active ? "true" : "false",
            upload_ready ? "true" : "false",
            (unsigned long)upload_received,
            (unsigned long)upload_total,
            (unsigned long)upload_received,
            (unsigned long)upload_total,
            (unsigned long)verify_processed,
            (unsigned long)verify_total,
            is_verified ? "true" : "false",
            apply_ready ? "true" : "false",
            (unsigned long)ingest_status
        );
        if (n < 0 || (size_t)n >= buffer_size)
        {
            return false;
        }
    }

    *payload_size = (size_t)n;
    return true;
}

/* The reason for a refusal by the blocking table: the lowest running job
 * that blocks. */
static FsCustomReasonType FsCustomIap_BlockedReason(uint8_t blocked)
{
    for (uint32_t job = 0U; job < NET_MSG_JOB_COUNT; job++)
    {
        if (0U == (blocked & NET_MSG_JOB_BIT(job)))
        {
            continue;
        }

        switch (job)
        {
        case NET_MSG_JOB_LOGGING:
            return FS_CUSTOM_REASON_LOGGER_RUNNING;
        case NET_MSG_JOB_FW_VERIFY:
            return FS_CUSTOM_REASON_VERIFY_RUNNING;
        case NET_MSG_JOB_FW_WRITE:
            return FS_CUSTOM_REASON_UPLOAD_RUNNING;
        default:
            return FS_CUSTOM_REASON_BUSY;
        }
    }

    return FS_CUSTOM_REASON_BUSY;
}

/* The JSON "reason" of a refusal by the blocking table. */
static const char *FsCustomIap_BlockedToken(uint8_t blocked)
{
    FsCustomReasonType reason = FsCustomIap_BlockedReason(blocked);
    const char *token         = FsCustom_ReasonToken(reason);

    return (NULL != token) ? token : "internal_error";
}

/* /iap/prepare is a deferred route: the erase runs in the application,
 * the connection waits until EthAppPort_PrepareFirmwareUploadDone(). One
 * request at a time; a second one meanwhile gets "busy". */
typedef struct
{
    struct fs_file *file; /* NULL: no request in progress */
    uint8_t ready;
    void (*callback_fn)(void *arg);
    void *callback_arg;
    char result[96U];
} IapPrepareStateType;

static IapPrepareStateType IapPrepare;

static const char IapPrepareBusy[] = "{\"ok\":false,\"reason\":\"busy\"}";

static void FsCustomIap_FinishPrepare(const char *ok_text, const char *reason)
{
    int n = snprintf(
        IapPrepare.result,
        sizeof(IapPrepare.result),
        IAP_PREPARE_RESULT_STRING,
        ok_text,
        reason
    );

    IapPrepare.file->len = (n > 0) ? n : 0;
    IapPrepare.ready     = 1u;

    if (NULL != IapPrepare.callback_fn)
    {
        IapPrepare.callback_fn(IapPrepare.callback_arg);
    }
}

int FsCustomIap_OpenPrepare(struct fs_file *file, const char *name)
{
    const NetMsgSnapshotType *snapshot;
    const char *reason;
    uint8_t blocked;

    (void)name;

    if (NULL != IapPrepare.file)
    {
        file->data  = IapPrepareBusy;
        file->len   = (int)(sizeof(IapPrepareBusy) - 1U);
        file->index = 0;
        return 1;
    }

    snapshot = EthAppPort_GetSnapshot();
    if (NULL == snapshot)
    {
        return 0;
    }

    IapPrepare.file         = file;
    IapPrepare.ready        = 0u;
    IapPrepare.callback_fn  = NULL;
    IapPrepare.callback_arg = NULL;

    /* No data yet: httpd reads through fs_read_async_custom(). The length
     * is a placeholder until the result is rendered (index == len means
     * EOF to lwIP's fs.c). */
    file->data       = NULL;
    file->len        = (int)sizeof(IapPrepare.result);
    file->index      = 0;
    file->pextension = &IapPrepare;

    /* A hint: the application checks again once prepare is a request. */
    blocked = NetMsg_BlockingJobs(NET_REQ_FW_PREPARE, &snapshot->state);
    if (0u != blocked)
    {
        reason = FsCustomIap_BlockedToken(blocked);
        FsCustomIap_FinishPrepare("false", reason);
    }
    else
    {
        HttpdPost_ResetIapUploadSession();
        EthAppPort_RequestPrepareFirmwareUpload();
    }

    return 1;
}

void EthAppPort_PrepareFirmwareUploadDone(uint8_t prepared)
{
    if (NULL == IapPrepare.file)
    {
        return; /* the connection closed while the slot was erased */
    }

    if (0u == prepared)
    {
        FsCustomIap_FinishPrepare("false", "prepare_failed");
    }
    else
    {
        FsCustomIap_FinishPrepare("true", "slot_erased");
    }
}

bool FsCustomIap_OwnsFile(const struct fs_file *file)
{
    return (NULL != IapPrepare.file) && (file == IapPrepare.file);
}

uint8_t FsCustomIap_CanRead(struct fs_file *file)
{
    (void)file;
    return IapPrepare.ready;
}

uint8_t FsCustomIap_WaitRead(
    struct fs_file *file,
    void (*callback_fn)(void *arg),
    void *callback_arg
)
{
    (void)file;
    IapPrepare.callback_fn  = callback_fn;
    IapPrepare.callback_arg = callback_arg;
    return 1u;
}

int FsCustomIap_Read(struct fs_file *file, char *buffer, int count)
{
    int n = file->len - file->index;

    if (0u == IapPrepare.ready)
    {
        return FS_READ_DELAYED;
    }

    if (n > count)
    {
        n = count;
    }

    memcpy(buffer, &IapPrepare.result[file->index], (size_t)n);
    file->index += n;
    return n;
}

void FsCustomIap_Close(struct fs_file *file)
{
    if (FsCustomIap_OwnsFile(file))
    {
        IapPrepare.file        = NULL;
        IapPrepare.callback_fn = NULL;
        file->pextension       = NULL;
    }
}

bool FsCustomIap_RenderApply(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    const NetMsgSnapshotType *snapshot = EthAppPort_GetSnapshot();
    const NetMsgStateType *state;
    const char *reason  = "internal_error";
    const char *ok_text = "false";
    uint8_t blocked;
    int n = 0;

    if (NULL == snapshot)
    {
        return false;
    }

    state   = &snapshot->state;
    blocked = NetMsg_BlockingJobs(NET_REQ_FW_APPLY, state);

    if (0u != blocked)
    {
        reason = FsCustomIap_BlockedToken(blocked);
    }
    else if (0u == state->fw_verified)
    {
        reason = "image_not_verified";
    }
    else
    {
        EthAppPort_RequestFirmwareApply();
        HttpdPost_ClearIapUploadReady();
        ok_text = "true";
        reason  = "reboot_requested";
    }

    n = snprintf(buffer, buffer_size, IAP_APPLY_RESULT_STRING, ok_text, reason);
    if (n < 0 || (size_t)n >= buffer_size)
    {
        return false;
    }

    *payload_size = (size_t)n;
    return true;
}

#endif
