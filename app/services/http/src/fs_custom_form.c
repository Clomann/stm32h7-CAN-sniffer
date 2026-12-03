#include "lwip/apps/fs.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "fs_custom.h"
#include "fs_custom_internal.h"
#include "NetMsg.h"
#include "NetRequest.h"

#if LWIP_HTTPD_CUSTOM_FILES

/* The result routes of the forms are deferred routes like /iap/prepare: the
 * request goes to the application when httpd opens the route, the connection
 * waits for the reply, and the reply decides the redirect (D11). The form
 * route itself (/cancontrol.cgi) only answers the path. */

/* OK: the plain redirect; refused: the redirect with the reason. The
 * redirects are constants, so the response cannot change on its way. */
static void FsCustomForm_Done(NetRequestType *req)
{
    FsCustomReasonType reason = FS_CUSTOM_REASON_BUSY;
    const char *reply;
    int length = 0;

    switch (req->reply.status)
    {
    case NET_MSG_REPLY_OK:
        reason = FS_CUSTOM_REASON_NONE;
        break;
    case NET_MSG_REPLY_BLOCKED:
        reason = NetRequest_BlockedReason(req->reply.blocked_by);
        break;
    default:
        break;
    }

    reply = FsCustom_RedirectReply(reason, &length);
    NetRequest_Respond(req, reply, length);
}

static int FsCustomForm_Send(
    struct fs_file *file,
    uint16_t req_type,
    const void *payload,
    uint16_t len
)
{
    NetRequestType *req = NetRequest_Get(req_type);
    NetRequestStatusType status;

    if (NULL == req)
    {
        return 0;
    }

    /* No data until the reply, as for /iap/prepare. The placeholder length
     * also sizes httpd's send buffer, so it holds the longest redirect. The
     * redirect carries its own header. */
    file->data  = NULL;
    file->len   = FsCustom_RedirectMaxLength();
    file->index = 0;
    file->flags =
        FS_FILE_FLAGS_HEADER_INCLUDED | FS_FILE_FLAGS_HEADER_PERSISTENT;

    status = NetRequest_Send(req, file, FsCustomForm_Done, payload, len);

    switch (status)
    {
    case NET_REQUEST_E_SENT:
    case NET_REQUEST_E_WAITING:
    case NET_REQUEST_E_BLOCKED:
        return 1;
    case NET_REQUEST_E_BUSY:
        /* One of this kind is still in progress. */
        return FsCustom_OpenRedirect(file, FS_CUSTOM_REASON_BUSY);
    default:
        return 0;
    }
}

int FsCustomForm_OpenResult(struct fs_file *file, const char *name)
{
    if (0 == strcmp(name, FS_CUSTOM_RESULT_START_PATH))
    {
        NetMsgLogStartType msg = {.req_id = 0U}; /* set by NetRequest */

        return FsCustomForm_Send(
            file,
            NET_REQ_LOG_START,
            &msg,
            (uint16_t)sizeof(msg)
        );
    }

    if (0 == strcmp(name, FS_CUSTOM_RESULT_STOP_PATH))
    {
        NetMsgLogStopType msg = {.req_id = 0U}; /* set by NetRequest */

        return FsCustomForm_Send(
            file,
            NET_REQ_LOG_STOP,
            &msg,
            (uint16_t)sizeof(msg)
        );
    }

    return 0;
}

#endif
