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
#include "NetRequest.h"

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
    const char *refusal_token          = NULL;
    FsCustomReasonType refusal         = FS_CUSTOM_REASON_NONE;
    int n                              = 0;

    HttpdPost_GetIapUploadState(&upload_state, &upload_received, &upload_total);
    HttpdPost_GetIapUploadError(&upload_error, &ingest_status);
    refusal      = HttpdPost_GetIapUploadRefusal();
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
    case HTTPD_IAP_UPLOAD_ERROR_VERIFY:
        error_reason_name = "verify";
        break;
    case HTTPD_IAP_UPLOAD_ERROR_NONE:
    default:
        error_reason_name = "none";
        break;
    }

    /* A refused begin or verify: why, instead of where. */
    refusal_token = FsCustom_ReasonToken(refusal);
    if (NULL != refusal_token)
    {
        error_reason_name = refusal_token;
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

/* The JSON "reason" of a refusal by the blocking table. */
static const char *FsCustomIap_BlockedToken(uint8_t blocked)
{
    FsCustomReasonType reason = NetRequest_BlockedReason(blocked);
    const char *token         = FsCustom_ReasonToken(reason);

    return (NULL != token) ? token : "internal_error";
}

/* /iap/prepare is a deferred route: the erase runs in the application, the
 * connection waits for the reply of NET_REQ_FW_PREPARE (NetRequest.c). One
 * prepare at a time; a second one meanwhile gets a 503 "busy". The request
 * stays bound until its connection closes, so the answer cannot change while
 * it is on its way. */
static char IapPrepareResult[96U];

static void FsCustomIap_PrepareDone(NetRequestType *req)
{
    const char *ok_text = "false";
    const char *reason  = "prepare_failed";
    int n;

    switch (req->reply.status)
    {
    case NET_MSG_REPLY_OK:
        ok_text = "true";
        reason  = "slot_erased";
        break;
    case NET_MSG_REPLY_BLOCKED:
        reason = FsCustomIap_BlockedToken(req->reply.blocked_by);
        break;
    default:
        break;
    }

    n = snprintf(
        IapPrepareResult,
        sizeof(IapPrepareResult),
        IAP_PREPARE_RESULT_STRING,
        ok_text,
        reason
    );
    if ((n < 0) || ((size_t)n >= sizeof(IapPrepareResult)))
    {
        n = 0;
    }

    NetRequest_Respond(req, IapPrepareResult, n);
}

int FsCustomIap_OpenPrepare(struct fs_file *file, const char *name)
{
    NetRequestType *req     = NetRequest_Get(NET_REQ_FW_PREPARE);
    NetMsgFwPrepareType msg = {.req_id = 0U}; /* set by NetRequest */
    NetRequestStatusType status;

    (void)name;

    if (NULL == req)
    {
        return 0;
    }

    /* No data yet: httpd reads through fs_read_async_custom(). The length
     * is a placeholder until the result is rendered (index == len means
     * EOF to lwIP's fs.c). */
    file->data  = NULL;
    file->len   = (int)sizeof(IapPrepareResult);
    file->index = 0;

    status = NetRequest_Send(
        req,
        file,
        FsCustomIap_PrepareDone,
        &msg,
        (uint16_t)sizeof(msg)
    );

    switch (status)
    {
    case NET_REQUEST_E_SENT:
    case NET_REQUEST_E_WAITING:
        HttpdPost_ResetIapUploadSession();
        return 1;
    case NET_REQUEST_E_BLOCKED:
        return 1; /* answered */
    case NET_REQUEST_E_BUSY:
        return FsCustom_OpenBusy(file);
    default:
        return 0;
    }
}

/* /iap/apply is a deferred route like /iap/prepare: the application checks
 * the jobs and the verified image and replies; after an OK reply it reboots
 * once the response has gone out. */
static char IapApplyResult[96U];

static void FsCustomIap_ApplyDone(NetRequestType *req)
{
    const char *ok_text = "false";
    const char *reason  = "internal_error";
    int n;

    switch (req->reply.status)
    {
    case NET_MSG_REPLY_OK:
        HttpdPost_ClearIapUploadReady();
        ok_text = "true";
        reason  = "reboot_requested";
        break;
    case NET_MSG_REPLY_BLOCKED:
        reason = FsCustomIap_BlockedToken(req->reply.blocked_by);
        break;
    case NET_MSG_REPLY_FAILED:
        if (NET_MSG_FW_APPLY_REASON_NOT_VERIFIED == req->reply.reason)
        {
            reason = "image_not_verified";
        }
        break;
    default:
        break;
    }

    n = snprintf(
        IapApplyResult,
        sizeof(IapApplyResult),
        IAP_APPLY_RESULT_STRING,
        ok_text,
        reason
    );
    if ((n < 0) || ((size_t)n >= sizeof(IapApplyResult)))
    {
        n = 0;
    }

    NetRequest_Respond(req, IapApplyResult, n);
}

int FsCustomIap_OpenApply(struct fs_file *file, const char *name)
{
    NetRequestType *req   = NetRequest_Get(NET_REQ_FW_APPLY);
    NetMsgFwApplyType msg = {.req_id = 0U}; /* set by NetRequest */
    NetRequestStatusType status;

    (void)name;

    if (NULL == req)
    {
        return 0;
    }

    /* As for /iap/prepare: a placeholder length until the reply. */
    file->data  = NULL;
    file->len   = (int)sizeof(IapApplyResult);
    file->index = 0;

    status = NetRequest_Send(
        req,
        file,
        FsCustomIap_ApplyDone,
        &msg,
        (uint16_t)sizeof(msg)
    );

    switch (status)
    {
    case NET_REQUEST_E_SENT:
    case NET_REQUEST_E_WAITING:
    case NET_REQUEST_E_BLOCKED:
        return 1;
    case NET_REQUEST_E_BUSY:
        return FsCustom_OpenBusy(file);
    default:
        return 0;
    }
}

#endif
