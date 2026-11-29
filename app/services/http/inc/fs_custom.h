#pragma once

#include <stdint.h>

/* Response files of the form routes (/cancontrol.cgi, /can.cgi) and of the
 * POSTs: a 303 to /can.shtml, for a refused request with ?msg=<reason>.
 * httpd cuts a '?' off a POST response URI, so the reason is part of the
 * path. */
#define FS_CUSTOM_REDIRECT_PATH      "/postredir"
#define FS_CUSTOM_REDIRECT_BUSY_PATH "/postredir/busy"

/* Why the web side refused a request. A code inside the firmware; the client
 * sees a token for it (the JSON "reason" of the IAP routes and of
 * /iap/status, the ?msg= of a form redirect). */
typedef uint8_t FsCustomReasonType;

#define FS_CUSTOM_REASON_NONE           ((FsCustomReasonType)0U) /* not refused */
#define FS_CUSTOM_REASON_BUSY           ((FsCustomReasonType)1U)
#define FS_CUSTOM_REASON_LOGGER_RUNNING ((FsCustomReasonType)2U)
#define FS_CUSTOM_REASON_VERIFY_RUNNING ((FsCustomReasonType)3U)
#define FS_CUSTOM_REASON_UPLOAD_RUNNING ((FsCustomReasonType)4U)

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
