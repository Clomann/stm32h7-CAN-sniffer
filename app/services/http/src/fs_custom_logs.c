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
#include "memory_sections.h"

#if LWIP_HTTPD_CUSTOM_FILES

#define CANLOG_MAX_PATH_LENGTH 64U
/* httpd reads at most HTTPD_MAX_WRITE_LEN (2 * TCP_MSS) per call. */
#define CANLOG_READ_CHUNK_SIZE (2U * 1460U)

#define CANLOG_META_DATA_STRING                                                \
    "{\"head\":%lu,\"tail\":%lu,\"capacity\":%lu,\"latest\":\"CAN.LOG%lu\","   \
    "\"file_size\":\"%lu\"}"

#define CANLOG_CONFIG_STRING                                                   \
    "{\"cluster_size\":%lu,\"log_file_size\":%lu,\"log_file_count\":%lu}"

typedef struct
{
    uint8_t stage;
    uint32_t index;
    uint32_t callcount;
    uint32_t byteCount;
    uint32_t fileSize;
    char name[CANLOG_MAX_PATH_LENGTH];

    /* Asynchronous read: the app fills chunk, EthAppPort_LogFileReadDone()
     * resumes httpd through callback_fn. */
    uint8_t readPending;
    uint8_t readDone;
    uint8_t readFailed;
    uint32_t chunkLen;
    uint32_t chunkPos;
    void (*callback_fn)(void *arg);
    void *callback_arg;
} CustomHandlerState;

static CustomHandlerState reqState;

/* RAM_D2 is full; the read chunk is CPU-only (the SD driver copies into it),
 * so it lives in DTCM. Not zero-initialised (NOLOAD), needs no init. */
static char LogReadChunk[CANLOG_READ_CHUNK_SIZE] RAM_DTC_SECTION;

/* accept only files inside /logs/ and beginning with CAN.LOG ---- */
int FsCustomLogs_OpenFile(struct fs_file *file, const char *name)
{
    uint32_t FileSize = 0U;

    reqState.index       = 0;
    reqState.stage       = 0;
    reqState.callcount   = 0;
    reqState.byteCount   = 0;
    reqState.readPending = 0U;
    reqState.readDone    = 0U;
    reqState.readFailed  = 0U;
    reqState.callback_fn = NULL;

    strncpy((char *)reqState.name, name, sizeof(reqState.name) - 1);
    reqState.name[sizeof(reqState.name) - 1] = '\0';

    if (ETH_APP_PORT_OK != EthAppPort_LogFileOpen(name, &FileSize))
    {
        return 0;
    }

    if (FileSize > INT_MAX)
    {
        EthAppPort_LogFileClose();
        return 0;
    }

    reqState.fileSize = FileSize;

    file->pextension     = &reqState;
    file->data           = NULL;
    file->len            = (int32_t)FileSize; // tell lwip the total file size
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

void EthAppPort_LogFileReadDone(EthAppPortStatusType status)
{
    if (0U == reqState.readPending)
    {
        return; /* the download was closed meanwhile */
    }

    reqState.readPending = 0U;
    reqState.readDone    = 1U;
    reqState.readFailed  = (ETH_APP_PORT_OK != status) ? 1U : 0U;
    reqState.chunkPos    = 0U;

    if (NULL != reqState.callback_fn)
    {
        reqState.callback_fn(reqState.callback_arg);
    }
}

int FsCustomLogs_Read(
    struct fs_file *file,
    char *buffer,
    int count,
    void (*callback_fn)(void *arg),
    void *callback_arg
)
{
    uint32_t len              = 0U;
    CustomHandlerState *state = (CustomHandlerState *)file->pextension;
    uint32_t ByteCount;

    if (state == NULL)
    {
        return FS_READ_EOF;
    }

    if (0U != state->readPending)
    {
        state->callback_fn  = callback_fn;
        state->callback_arg = callback_arg;
        return FS_READ_DELAYED;
    }

    if (0U != state->readDone)
    {
        if (0U != state->readFailed)
        {
            return FS_READ_EOF;
        }

        len = state->chunkLen - state->chunkPos;
        if ((count > 0) && (len > (uint32_t)count))
        {
            len = (uint32_t)count;
        }
        memcpy(buffer, &LogReadChunk[state->chunkPos], len);
        state->chunkPos += len;
        if (state->chunkPos >= state->chunkLen)
        {
            state->readDone = 0U;
        }

        state->callcount++;
        state->byteCount += len;

        return (int)len; // triggers send
    }

    ByteCount = state->byteCount;

    if (ByteCount >= state->fileSize)
    {
        state->callcount = 0;
        state->byteCount = 0;
        return FS_READ_EOF;
    }

    if (count <= 0)
    {
        return FS_READ_EOF;
    }

    len = state->fileSize - ByteCount;
    if (len > (uint32_t)count)
    {
        len = (uint32_t)count;
    }
    if (len > sizeof(LogReadChunk))
    {
        len = sizeof(LogReadChunk);
    }

    state->chunkLen     = len;
    state->readPending  = 1U;
    state->callback_fn  = callback_fn;
    state->callback_arg = callback_arg;
    EthAppPort_RequestLogFileRead(LogReadChunk, len);

    return FS_READ_DELAYED;
}

void FsCustomLogs_Close(struct fs_file *file)
{
    /* lwip's fs_open() forces is_custom_file to 1 for every fs_open_custom()
     * route, so fs_close() lands here for the rendered endpoints too. Only the
     * streamed CAN.LOG route owns the open log file; closing it for anything
     * else aborts a download that is still in progress. */
    if (&reqState != file->pextension)
    {
        return;
    }

    reqState.readPending = 0U;
    reqState.callback_fn = NULL;
    EthAppPort_LogFileClose();
    file->pextension = NULL; // optional cleanup
}

#endif
