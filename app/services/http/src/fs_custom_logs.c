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

#if LWIP_HTTPD_CUSTOM_FILES

#define CANLOG_MAX_PATH_LENGTH 64U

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
} CustomHandlerState;

static CustomHandlerState reqState;

/* accept only files inside /logs/ and beginning with CAN.LOG ---- */
int FsCustomLogs_OpenFile(struct fs_file *file, const char *name)
{
    uint32_t FileSize = 0U;

    reqState.index     = 0;
    reqState.stage     = 0;
    reqState.callcount = 0;
    reqState.byteCount = 0;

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
    uint32_t HeadIndex;
    uint32_t TailIndex;
    uint32_t Capacity;
    uint32_t Progression;
    int DataSize;

    (void)EthAppPort_GetCanLogHeadIndex(&HeadIndex);
    (void)EthAppPort_GetCanLogTailIndex(&TailIndex);
    (void)EthAppPort_GetCanLogCapacity(&Capacity);

    if (HeadIndex >= TailIndex)
    {
        Progression = HeadIndex - TailIndex + 1;
    }
    else if (HeadIndex < TailIndex)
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
        (unsigned long int)(EthAppPort_GetLogFileSize())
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
    int DataSize;

    DataSize = snprintf(
        buffer,
        buffer_size,
        CANLOG_CONFIG_STRING,
        (unsigned long int)(EthAppPort_GetClusterSize()),
        (unsigned long int)(EthAppPort_GetLogFileSize()),
        (unsigned long int)(EthAppPort_GetLogFileCount())
    );

    if (DataSize < 0 || (size_t)DataSize >= buffer_size)
    {
        return false; // Error: formatting failed or buffer too small
    }

    *payload_size = (size_t)DataSize;
    return true;
}

int FsCustomLogs_Read(struct fs_file *file, char *buffer, int count)
{
    uint32_t len              = 0U;
    CustomHandlerState *state = (CustomHandlerState *)file->pextension;
    uint32_t ByteCount;

    if (state == NULL)
    {
        return FS_READ_EOF;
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
    else if (state->fileSize - ByteCount > (uint32_t)count)
    {
        len = (uint32_t)count;
    }
    else
    {
        len = state->fileSize - ByteCount;
    }

    if (ETH_APP_PORT_OK != EthAppPort_LogFileRead(buffer, len))
    {
        return FS_READ_EOF;
    }

    state->callcount++;
    state->byteCount += len;

    return (int)len; // triggers send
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

    EthAppPort_LogFileClose();
    file->pextension = NULL; // optional cleanup
}

#endif
