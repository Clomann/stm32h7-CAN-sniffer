#include "lwip/apps/fs.h"

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fs_custom.h"
#include "fs_custom_internal.h"
#include "EthAppPort.h"
#include "NetChunk.h"
#include "NetMsg.h"
#include "NetRequest.h"

#if LWIP_HTTPD_CUSTOM_FILES

/* The route matches this prefix; the rest of the name is the file index. */
#define CANLOG_FILE_PREFIX "/logs/CAN.LOG"

#define CANLOG_META_DATA_STRING                                                \
    "{\"head\":%lu,\"tail\":%lu,\"capacity\":%lu,\"latest\":\"CAN.LOG%lu\","   \
    "\"file_size\":\"%lu\"}"

#define CANLOG_CONFIG_STRING                                                   \
    "{\"cluster_size\":%lu,\"log_file_size\":%lu,\"log_file_count\":%lu}"

/* httpd sends at most HTTPD_MAX_WRITE_LEN (2 * TCP_MSS) per call: one chunk
 * fills one send. */
_Static_assert(NET_CHUNK_SIZE == 2U * TCP_MSS, "chunk = HTTPD_MAX_WRITE_LEN");

/* A CAN.LOG download, one at a time. The open is answered here from the
 * snapshot; the application only reads. Up to NET_CHUNK_DOWNLOAD_COUNT
 * reads are ahead of httpd, each into its own chunk, so the application can
 * fill one while httpd sends another. A download is a session: the
 * application switches files when a read of a new session arrives, so the
 * next download need not wait for the close of the previous one. */

typedef uint8_t LogSlotStateType;

#define LOG_SLOT_FREE    ((LogSlotStateType)0U)
#define LOG_SLOT_READING ((LogSlotStateType)1U) /* the chunk is with its read */
#define LOG_SLOT_READY   ((LogSlotStateType)2U) /* answered, len bytes */
/* The download closed while its read was sent: the reply returns the chunk. */
#define LOG_SLOT_ORPHAN ((LogSlotStateType)3U)

typedef struct
{
    LogSlotStateType state;
    NetChunkIdType chunk; /* NET_CHUNK_NONE once returned */
    NetRequestType *req; /* while READING or ORPHAN */
    uint32_t offset;
    uint32_t requested;
    uint32_t len; /* read; less than requested ends the download */
    uint32_t pos; /* copied to httpd */
} LogSlotType;

typedef struct
{
    bool open;
    bool ended; /* a read failed or came up short: nothing after it */
    uint32_t session;
    uint32_t file_index;
    uint32_t size;
    uint32_t next_offset; /* of the next read to send */
    uint32_t copied; /* bytes handed to httpd */
    uint32_t last_session;
    uint32_t close_session; /* a close still to send, 0 = none */
    void (*callback_fn)(void *arg); /* httpd waits for a read */
    void *callback_arg;
    LogSlotType slots[NET_CHUNK_DOWNLOAD_COUNT];
} LogDownloadType;

static LogDownloadType LogDownload;

static void m_SendClose(uint32_t session);

/* httpd waits in FS_READ_DELAYED: let it read again. */
static void m_ResumeHttpd(void)
{
    void (*callback_fn)(void *arg);

    callback_fn = LogDownload.callback_fn;
    if (NULL != callback_fn)
    {
        LogDownload.callback_fn = NULL;
        callback_fn(LogDownload.callback_arg);
    }
}

static LogSlotType *m_FindSlotOfRequest(const NetRequestType *req)
{
    for (uint32_t i = 0U; i < NET_CHUNK_DOWNLOAD_COUNT; i++)
    {
        LogSlotType *slot = &LogDownload.slots[i];

        if (((LOG_SLOT_READING == slot->state)
             || (LOG_SLOT_ORPHAN == slot->state))
            && (req == slot->req))
        {
            return slot;
        }
    }

    return NULL;
}

static void m_ReleaseSlot(LogSlotType *slot)
{
    NetChunk_Return(slot->chunk);
    memset(slot, 0, sizeof(*slot));
    slot->state = LOG_SLOT_FREE;
    slot->chunk = NET_CHUNK_NONE;
}

/* The reply to a read: the chunk is back. */
static void m_ReadDone(NetRequestType *req)
{
    const NetMsgReplyType *reply;
    LogSlotType *slot;
    NetMsgLogReadReplyType data;

    reply = &req->reply;
    slot  = m_FindSlotOfRequest(req);
    if (NULL == slot)
    {
        NetChunk_Return(reply->chunk);
        return;
    }

    slot->req   = NULL;
    slot->chunk = reply->chunk;
    if (LOG_SLOT_ORPHAN == slot->state)
    {
        m_ReleaseSlot(slot);
        m_ResumeHttpd(); /* a new download may wait for the chunk */
        return;
    }

    slot->len = 0U;
    if (NET_MSG_REPLY_OK == reply->status)
    {
        memcpy(&data, reply->data, sizeof(data));
        if (data.len <= slot->requested)
        {
            slot->len = data.len;
        }
    }
    if (slot->len < slot->requested)
    {
        LogDownload.ended = true; /* no reads after a failed or short one */
    }
    slot->state = LOG_SLOT_READY;
    m_ResumeHttpd();
}

static LogSlotType *m_FindFreeSlot(void)
{
    for (uint32_t i = 0U; i < NET_CHUNK_DOWNLOAD_COUNT; i++)
    {
        LogSlotType *slot = &LogDownload.slots[i];

        if (LOG_SLOT_FREE == slot->state)
        {
            return slot;
        }
    }

    return NULL;
}

/* Sends the next read into slot; false if it could not be bound. */
static bool m_SendRead(LogSlotType *slot, NetRequestType *req)
{
    NetChunkIdType chunk;
    uint32_t len;
    NetMsgLogReadType msg;
    NetRequestStatusType status;

    chunk = NetChunk_Take(NET_CHUNK_POOL_DOWNLOAD);
    if (NET_CHUNK_NONE == chunk)
    {
        return false;
    }

    len = LogDownload.size - LogDownload.next_offset;
    if (len > NET_CHUNK_SIZE)
    {
        len = NET_CHUNK_SIZE;
    }

    memset(&msg, 0, sizeof(msg));
    msg.session    = LogDownload.session;
    msg.file_index = LogDownload.file_index;
    msg.offset     = LogDownload.next_offset;
    msg.len        = len;
    msg.chunk      = chunk;

    /* Bound before the send: a refusal runs m_ReadDone() at once. */
    slot->state     = LOG_SLOT_READING;
    slot->chunk     = chunk;
    slot->req       = req;
    slot->offset    = LogDownload.next_offset;
    slot->requested = len;
    slot->len       = 0U;
    slot->pos       = 0U;
    LogDownload.next_offset += len;

    status = NetRequest_SendChunk(
        req,
        m_ReadDone,
        &msg,
        (uint16_t)sizeof(msg),
        chunk
    );
    if ((NET_REQUEST_E_BUSY == status) || (NET_REQUEST_E_PARAM == status))
    {
        LogDownload.next_offset -= len;
        m_ReleaseSlot(slot);
        return false;
    }

    return true;
}

/* Keeps reads ahead of httpd while there is a slot, a read entry and a
 * chunk. */
static void m_ReadAhead(void)
{
    while (LogDownload.open && !LogDownload.ended
           && (LogDownload.next_offset < LogDownload.size))
    {
        LogSlotType *slot;
        NetRequestType *req;
        bool sent;

        slot = m_FindFreeSlot();
        req  = NetRequest_Get(NET_REQ_LOG_READ);
        if ((NULL == slot) || (NULL == req) || (NET_REQUEST_IDLE != req->state))
        {
            return;
        }

        sent = m_SendRead(slot, req);
        if (!sent)
        {
            return;
        }
    }
}

/* The slot holding the next byte for httpd; NULL if none is read yet. */
static LogSlotType *m_FindNextSlot(void)
{
    for (uint32_t i = 0U; i < NET_CHUNK_DOWNLOAD_COUNT; i++)
    {
        LogSlotType *slot = &LogDownload.slots[i];

        if (((LOG_SLOT_READING == slot->state)
             || (LOG_SLOT_READY == slot->state))
            && (LogDownload.copied == slot->offset + slot->pos))
        {
            return slot;
        }
    }

    return NULL;
}

/* CAN.LOG<n> with a decimal n only; false otherwise. */
static bool m_ParseIndex(const char *name, uint32_t *index)
{
    const char *digits;
    uint32_t value = 0U;

    if (0 != strncmp(name, CANLOG_FILE_PREFIX, sizeof(CANLOG_FILE_PREFIX) - 1U))
    {
        return false;
    }

    digits = &name[sizeof(CANLOG_FILE_PREFIX) - 1U];
    if ('\0' == *digits)
    {
        return false;
    }

    for (; '\0' != *digits; digits++)
    {
        uint32_t digit;

        if ((*digits < '0') || (*digits > '9'))
        {
            return false;
        }

        digit = (uint32_t)(*digits - '0');
        if (value > ((UINT32_MAX - digit) / 10U))
        {
            return false;
        }
        value = (value * 10U) + digit;
    }

    *index = value;
    return true;
}

/* Every log file is preallocated to log_file_size, so the snapshot tells
 * whether file n exists and how long it is; no SD access. */
int FsCustomLogs_OpenFile(struct fs_file *file, const char *name)
{
    const NetMsgSnapshotType *snapshot;
    const NetMsgStateType *state;
    uint32_t index = 0U;
    bool parsed;

    snapshot = EthAppPort_GetSnapshot();
    if (NULL == snapshot)
    {
        return 0;
    }

    state  = &snapshot->state;
    parsed = m_ParseIndex(name, &index);
    if (!parsed || (index >= state->log_file_count)
        || (0U == state->card.present) || (0U != state->prealloc_error)
        || (0U == state->log_file_size)
        || (state->log_file_size > (uint32_t)INT_MAX))
    {
        return 0;
    }

    if (LogDownload.open)
    {
        return FsCustom_OpenBusy(file);
    }

    LogDownload.last_session++;
    if (0U == LogDownload.last_session)
    {
        LogDownload.last_session = 1U; /* 0 means none */
    }

    LogDownload.open        = true;
    LogDownload.ended       = false;
    LogDownload.session     = LogDownload.last_session;
    LogDownload.file_index  = index;
    LogDownload.size        = state->log_file_size;
    LogDownload.next_offset = 0U;
    LogDownload.copied      = 0U;
    LogDownload.callback_fn = NULL;

    file->pextension     = &LogDownload;
    file->data           = NULL;
    file->len            = (int32_t)LogDownload.size;
    file->index          = 0;
    file->is_custom_file = 1;
    return 1;
}

bool FsCustomLogs_RenderMeta(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    const NetMsgSnapshotType *Snapshot = EthAppPort_GetSnapshot();
    const NetMsgStateType *State;
    uint32_t HeadIndex;
    uint32_t TailIndex;
    uint32_t Capacity;
    uint32_t Progression;
    int DataSize;

    if (NULL == Snapshot)
    {
        return false;
    }

    State     = &Snapshot->state;
    HeadIndex = State->log_head_index;
    TailIndex = State->log_tail_index;
    Capacity  = State->log_capacity;

    if (HeadIndex >= TailIndex)
    {
        Progression = HeadIndex - TailIndex + 1;
    }
    else
    {
        Progression = Capacity + (HeadIndex - TailIndex + 1);
    }

    if (Progression < 2)
    {
        HeadIndex = TailIndex;
    }

    DataSize = snprintf(
        buffer,
        buffer_size,
        CANLOG_META_DATA_STRING,
        (unsigned long int)HeadIndex,
        (unsigned long int)TailIndex,
        (unsigned long int)Capacity,
        (unsigned long int)((HeadIndex + Capacity - 1) % Capacity),
        (unsigned long int)(State->log_file_size)
    );

    if (DataSize < 0 || (size_t)DataSize >= buffer_size)
    {
        return false; // Error: formatting failed or buffer too small
    }

    *payload_size = (size_t)DataSize;
    return true;
}

bool FsCustomLogs_RenderConfig(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    const NetMsgSnapshotType *Snapshot = EthAppPort_GetSnapshot();
    const NetMsgStateType *State;
    int DataSize;

    if (NULL == Snapshot)
    {
        return false;
    }

    State = &Snapshot->state;

    DataSize = snprintf(
        buffer,
        buffer_size,
        CANLOG_CONFIG_STRING,
        (unsigned long int)(State->cluster_size),
        (unsigned long int)(State->log_file_size),
        (unsigned long int)(State->log_file_count)
    );

    if (DataSize < 0 || (size_t)DataSize >= buffer_size)
    {
        return false; // Error: formatting failed or buffer too small
    }

    *payload_size = (size_t)DataSize;
    return true;
}

int FsCustomLogs_Read(
    struct fs_file *file,
    char *buffer,
    int count,
    void (*callback_fn)(void *arg),
    void *callback_arg
)
{
    LogSlotType *slot;
    uint32_t len;

    if ((&LogDownload != file->pextension) || !LogDownload.open || (count <= 0))
    {
        return FS_READ_EOF;
    }

    LogDownload.callback_fn = NULL;
    m_ReadAhead();

    slot = m_FindNextSlot();
    if (NULL == slot)
    {
        if (LogDownload.ended || (LogDownload.copied >= LogDownload.size))
        {
            return FS_READ_EOF;
        }

        /* No slot, read entry or chunk free yet: a reply frees one. */
        LogDownload.callback_fn  = callback_fn;
        LogDownload.callback_arg = callback_arg;
        return FS_READ_DELAYED;
    }

    if (LOG_SLOT_READING == slot->state)
    {
        LogDownload.callback_fn  = callback_fn;
        LogDownload.callback_arg = callback_arg;
        return FS_READ_DELAYED;
    }

    len = slot->len - slot->pos;
    if (len > (uint32_t)count)
    {
        len = (uint32_t)count;
    }

    if (len > 0U)
    {
        const uint8_t *data;

        data = NetChunk_Data(slot->chunk, NET_CHUNK_OWNER_WEB);
        if (NULL == data)
        {
            return FS_READ_EOF;
        }

        memcpy(buffer, &data[slot->pos], len);
        slot->pos += len;
        LogDownload.copied += len;
    }

    if (slot->pos >= slot->len)
    {
        m_ReleaseSlot(slot);
        m_ReadAhead();
    }

    return (len > 0U) ? (int)len : FS_READ_EOF;
}

/* The reply to a close; a close that had to wait for it goes out now. */
static void m_CloseDone(NetRequestType *req)
{
    uint32_t session = LogDownload.close_session;

    (void)req;
    if (0U != session)
    {
        LogDownload.close_session = 0U;
        m_SendClose(session);
    }
}

/* Never refused. While the previous close is still out, the session waits for
 * its reply; a newer session replaces it, since the application leaves a
 * session for the next one anyway. */
static void m_SendClose(uint32_t session)
{
    NetRequestType *req;
    NetMsgLogCloseType msg;
    NetRequestStatusType status;

    req = NetRequest_Get(NET_REQ_LOG_CLOSE);
    if (NULL == req)
    {
        return;
    }

    memset(&msg, 0, sizeof(msg));
    msg.session = session;
    status =
        NetRequest_Send(req, NULL, m_CloseDone, &msg, (uint16_t)sizeof(msg));
    if (NET_REQUEST_E_BUSY == status)
    {
        LogDownload.close_session = session;
    }
}

void FsCustomLogs_Close(struct fs_file *file)
{
    /* lwip's fs_open() forces is_custom_file to 1 for every fs_open_custom()
     * route, so fs_close() lands here for the rendered endpoints too. Only the
     * streamed CAN.LOG route owns the download; closing it for anything else
     * would abort a download that is still in progress. */
    if (&LogDownload != file->pextension)
    {
        return;
    }

    for (uint32_t i = 0U; i < NET_CHUNK_DOWNLOAD_COUNT; i++)
    {
        LogSlotType *slot = &LogDownload.slots[i];

        if (LOG_SLOT_READY == slot->state)
        {
            m_ReleaseSlot(slot);
        }
        else if (LOG_SLOT_READING == slot->state)
        {
            NetRequestType *req = slot->req;

            if (NET_REQUEST_WAITING == req->state)
            {
                NetRequest_Forget(req); /* returns the chunk */
                slot->chunk = NET_CHUNK_NONE;
                m_ReleaseSlot(slot);
            }
            else
            {
                slot->state = LOG_SLOT_ORPHAN;
            }
        }
        else
        {
            /* FREE, or ORPHAN of an earlier download */
        }
    }

    LogDownload.open        = false;
    LogDownload.callback_fn = NULL;
    file->pextension        = NULL;
    m_SendClose(LogDownload.session);
}

#endif
