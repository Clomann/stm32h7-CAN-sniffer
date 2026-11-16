#pragma once

#include <stdint.h>

/* Response files of the form routes (/cancontrol.cgi, /can.cgi) and of the
 * POSTs: a 303 to /can.shtml, for a refused request with ?msg=<reason>.
 * httpd cuts a '?' off a POST response URI, so the reason is part of the
 * path. */
#define FS_CUSTOM_REDIRECT_PATH      "/postredir"
#define FS_CUSTOM_REDIRECT_BUSY_PATH "/postredir/busy"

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
