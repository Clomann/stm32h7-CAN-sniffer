#pragma once

#include <stdint.h>

#include "NetMsgSnapshot.h"

typedef uint8_t (*FsCustomDebugProviderReadFn)(
    void *context,
    NetMsgDebugCountersType *snapshot
);

typedef struct
{
    void *context;
    FsCustomDebugProviderReadFn read;
} FsCustomDebugProviderType;

uint8_t FsCustom_SetDebugProvider(const FsCustomDebugProviderType *provider);

/* lwIP httpd custom-file hooks.
 * Defined in fs_custom.c and called from lwIP's own fs.c, so these must keep
 * external linkage. The vendored lwIP copy under libs/STM32_HAL is too old to
 * declare them in lwip/apps/fs.h, hence the prototypes here. */
struct fs_file;
int fs_open_custom(struct fs_file *file, const char *name);
uint8_t fs_canread_custom(struct fs_file *file);
uint8_t fs_wait_read_custom(
    struct fs_file *file,
    void (*callback_fn)(void *arg),
    void *callback_arg
);
int fs_read_async_custom(
    struct fs_file *file,
    char *buffer,
    int count,
    void (*callback_fn)(void *arg),
    void *callback_arg
);
void fs_close_custom(struct fs_file *file);
