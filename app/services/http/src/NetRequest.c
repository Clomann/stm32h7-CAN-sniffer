#include "NetRequest.h"

#include "lwip/apps/fs.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "EthAppPort.h"
#include "memory_sections.h"

/* The kind of each pool entry, positional: one per kind, the log read one per
 * download chunk, so a download keeps every chunk busy. */
static const uint16_t NetRequestTypes[] = {
    NET_REQ_LOG_START,
    NET_REQ_LOG_STOP,
    NET_REQ_SETTINGS,
    NET_REQ_FW_PREPARE,
    NET_REQ_FW_APPLY,
    NET_REQ_FW_VERIFY_RESET,
    NET_REQ_FW_VERIFY,
    NET_REQ_LOG_READ,
    NET_REQ_LOG_READ,
    NET_REQ_LOG_READ,
    NET_REQ_LOG_CLOSE,
};

_Static_assert(
    NET_CHUNK_DOWNLOAD_COUNT == 3U,
    "one NET_REQ_LOG_READ entry per download chunk"
);

#define NET_REQUEST_ENTRY_COUNT                                                \
    (sizeof(NetRequestTypes) / sizeof(NetRequestTypes[0]))

/* RAM_D2 is full, so the pool lives in DTCM. Not zero-initialised (NOLOAD):
 * NetRequest_Init() clears it. */
static struct
{
    NetRequestType requests[NET_REQUEST_ENTRY_COUNT];
    uint32_t in_flight; /* sent and not yet answered: the credits used */
    uint32_t last_id;
    uint32_t last_order;
    uint32_t replies_dropped; /* owner gone; read with the debugger */
    uint32_t replies_wrong_chunk; /* the reply names another chunk: a bug */
} NetRequests RAM_DTC_SECTION;

void NetRequest_Init(void)
{
    memset(&NetRequests, 0, sizeof(NetRequests));

    for (uint32_t i = 0U; i < NET_REQUEST_ENTRY_COUNT; i++)
    {
        NetRequests.requests[i].req_type = NetRequestTypes[i];
        NetRequests.requests[i].chunk    = NET_CHUNK_NONE;
    }
}

NetRequestType *NetRequest_Get(uint16_t req_type)
{
    NetRequestType *first = NULL;

    for (uint32_t i = 0U; i < NET_REQUEST_ENTRY_COUNT; i++)
    {
        NetRequestType *req = &NetRequests.requests[i];

        if (req_type != req->req_type)
        {
            continue;
        }

        if (NET_REQUEST_IDLE == req->state)
        {
            return req;
        }

        if (NULL == first)
        {
            first = req;
        }
    }

    return first;
}

/* The reply is in req->reply: render it, then let httpd continue. A request
 * without a connection is free again before its owner sees the reply, so
 * done() may send the next one on the same entry; req->reply stays as it is
 * until then. */
static void NetRequest_Complete(NetRequestType *req)
{
    NetRequestDoneFn done = req->done;
    void (*resume)(void *arg);

    if (NULL == req->file)
    {
        NetRequest_Forget(req);
        if (NULL != done)
        {
            done(req);
        }
        return;
    }

    req->state = NET_REQUEST_DONE;
    if (NULL != done)
    {
        done(req);
    }

    resume = req->resume;
    if (NULL != resume)
    {
        req->resume = NULL;
        resume(req->resume_arg);
    }
}

static uint32_t NetRequest_NextId(void)
{
    NetRequests.last_id++;
    if (0U == NetRequests.last_id)
    {
        NetRequests.last_id = 1U; /* 0 means none */
    }

    return NetRequests.last_id;
}

/* Sends a waiting request if there is a credit and room in the Channel. */
static bool NetRequest_TrySend(NetRequestType *req)
{
    EthAppPortStatusType status;
    uint32_t id;

    if (NetRequests.in_flight >= NET_REQUEST_CREDITS)
    {
        return false;
    }

    id = NetRequest_NextId();
    memcpy(req->payload, &id, sizeof(id));
    status =
        EthAppPort_SendRequest(req->req_type, req->payload, req->payload_len);
    if (ETH_APP_PORT_OK != status)
    {
        return false;
    }

    req->req_id = id;
    req->state  = NET_REQUEST_SENT;
    NetRequests.in_flight++;
    return true;
}

/* The waiting request bound first; NULL if none waits. */
static NetRequestType *NetRequest_OldestWaiting(void)
{
    NetRequestType *oldest = NULL;

    for (uint32_t i = 0U; i < NET_REQUEST_ENTRY_COUNT; i++)
    {
        NetRequestType *req = &NetRequests.requests[i];
        int32_t age;

        if (NET_REQUEST_WAITING != req->state)
        {
            continue;
        }

        if (NULL == oldest)
        {
            oldest = req;
            continue;
        }

        /* Wraps like a sequence number. */
        age = (int32_t)(req->order - oldest->order);
        if (age < 0)
        {
            oldest = req;
        }
    }

    return oldest;
}

static NetRequestStatusType NetRequest_Bind(
    NetRequestType *req,
    struct fs_file *file,
    NetRequestDoneFn done,
    const void *payload,
    uint16_t len,
    NetChunkIdType chunk
)
{
    const NetMsgSnapshotType *snapshot;
    const NetMsgStateType *state = NULL;
    uint8_t blocked;

    if (NET_REQUEST_IDLE != req->state)
    {
        return NET_REQUEST_E_BUSY;
    }

    if ((len < sizeof(uint32_t)) || (len > sizeof(req->payload)))
    {
        return NET_REQUEST_E_PARAM;
    }

    /* A hint: the application checks again when the request arrives. */
    snapshot = EthAppPort_GetSnapshot();
    if (NULL != snapshot)
    {
        state = &snapshot->state;
    }
    blocked = NetMsg_BlockingJobs(req->req_type, state);

    /* Only a request that goes out takes the chunk along. */
    if (0U == blocked)
    {
        bool lent = NetChunk_Lend(chunk);

        if (!lent)
        {
            return NET_REQUEST_E_PARAM;
        }
    }

    req->file       = file;
    req->done       = done;
    req->resume     = NULL;
    req->resume_arg = NULL;
    req->response   = NULL;

    if (0U != blocked)
    {
        memset(&req->reply, 0, sizeof(req->reply));
        req->reply.status     = NET_MSG_REPLY_BLOCKED;
        req->reply.blocked_by = blocked;
        req->reply.chunk      = chunk; /* never lent */
        NetRequest_Complete(req);
        return NET_REQUEST_E_BLOCKED;
    }

    memcpy(req->payload, payload, len);
    req->payload_len = len;
    req->chunk       = chunk;
    NetRequests.last_order++;
    req->order = NetRequests.last_order;
    req->state = NET_REQUEST_WAITING;

    /* Requests leave in order: this one only once those before it are sent. */
    NetRequest_Process();

    return (NET_REQUEST_SENT == req->state) ? NET_REQUEST_E_SENT
                                            : NET_REQUEST_E_WAITING;
}

NetRequestStatusType NetRequest_Send(
    NetRequestType *req,
    struct fs_file *file,
    NetRequestDoneFn done,
    const void *payload,
    uint16_t len
)
{
    return NetRequest_Bind(req, file, done, payload, len, NET_CHUNK_NONE);
}

NetRequestStatusType NetRequest_SendChunk(
    NetRequestType *req,
    NetRequestDoneFn done,
    const void *payload,
    uint16_t len,
    NetChunkIdType chunk
)
{
    return NetRequest_Bind(req, NULL, done, payload, len, chunk);
}

void NetRequest_Respond(NetRequestType *req, const char *data, int len)
{
    struct fs_file *file = req->file;

    req->response = data;
    if (NULL != file)
    {
        file->len = len;
    }
}

FsCustomReasonType NetRequest_BlockedReason(uint8_t blocked_by)
{
    for (uint32_t job = 0U; job < NET_MSG_JOB_COUNT; job++)
    {
        if (0U == (blocked_by & NET_MSG_JOB_BIT(job)))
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

void NetRequest_OnReply(uint16_t req_type, const NetMsgReplyType *reply)
{
    bool back;

    /* Every reply returns its credit, also one whose owner is gone. */
    if (NetRequests.in_flight > 0U)
    {
        NetRequests.in_flight--;
    }

    for (uint32_t i = 0U; i < NET_REQUEST_ENTRY_COUNT; i++)
    {
        NetRequestType *req = &NetRequests.requests[i];

        if ((NET_REQUEST_SENT == req->state) && (req_type == req->req_type)
            && (reply->req_id == req->req_id))
        {
            if (reply->chunk != req->chunk)
            {
                NetRequests.replies_wrong_chunk++;
            }

            /* The chunk lent, whatever the reply names: done() gets it. */
            back             = NetChunk_TakeBack(req->chunk);
            req->reply       = *reply;
            req->reply.chunk = back ? req->chunk : NET_CHUNK_NONE;
            req->chunk       = NET_CHUNK_NONE;
            NetRequest_Complete(req);
            return;
        }
    }

    /* The owner is gone: nobody else takes the chunk back. Only the reply
     * names it now; a wrong id of a chunk that is also lent goes unnoticed. */
    back = NetChunk_TakeBack(reply->chunk);
    if (back)
    {
        NetChunk_Return(reply->chunk);
    }
    NetRequests.replies_dropped++;
}

uint32_t NetRequest_WrongChunkReplies(void)
{
    return NetRequests.replies_wrong_chunk;
}

void NetRequest_Process(void)
{
    NetRequestType *req = NetRequest_OldestWaiting();

    while (NULL != req)
    {
        if (!NetRequest_TrySend(req))
        {
            return; /* the later ones wait behind it */
        }

        req = NetRequest_OldestWaiting();
    }
}

NetRequestType *NetRequest_FindFile(const struct fs_file *file)
{
    if (NULL == file)
    {
        return NULL;
    }

    for (uint32_t i = 0U; i < NET_REQUEST_ENTRY_COUNT; i++)
    {
        NetRequestType *req = &NetRequests.requests[i];

        if ((NET_REQUEST_IDLE != req->state) && (file == req->file))
        {
            return req;
        }
    }

    return NULL;
}

uint8_t NetRequest_CanRead(const NetRequestType *req)
{
    return (NET_REQUEST_DONE == req->state) ? 1U : 0U;
}

uint8_t NetRequest_WaitRead(
    NetRequestType *req,
    void (*callback_fn)(void *arg),
    void *callback_arg
)
{
    req->resume     = callback_fn;
    req->resume_arg = callback_arg;
    return 1U;
}

int NetRequest_Read(
    const NetRequestType *req,
    struct fs_file *file,
    char *buffer,
    int count
)
{
    int n;

    if (NET_REQUEST_DONE != req->state)
    {
        return FS_READ_DELAYED;
    }

    if (NULL == req->response)
    {
        return FS_READ_EOF; /* done() rendered nothing */
    }

    n = file->len - file->index;
    if (n > count)
    {
        n = count;
    }

    memcpy(buffer, &req->response[file->index], (size_t)n);
    file->index += n;
    return n;
}

void NetRequest_Forget(NetRequestType *req)
{
    /* Never sent: the chunk never left. A sent one's comes with the reply. */
    if (NET_REQUEST_WAITING == req->state)
    {
        bool back = NetChunk_TakeBack(req->chunk);

        if (back)
        {
            NetChunk_Return(req->chunk);
        }
    }

    req->chunk      = NET_CHUNK_NONE;
    req->state      = NET_REQUEST_IDLE;
    req->req_id     = 0U;
    req->done       = NULL;
    req->file       = NULL;
    req->resume     = NULL;
    req->resume_arg = NULL;
    req->response   = NULL;
}
