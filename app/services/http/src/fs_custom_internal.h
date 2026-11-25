#pragma once

/* Private to the fs_custom*.c endpoint files; not part of the http service API
 * (that is inc/fs_custom.h). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define JSON_RESPONSE_HEADER                                                   \
    "HTTP/1.1 200 OK\r\n"                                                      \
    "Content-Type: application/json\r\n"                                       \
    "Connection: close\r\n"                                                    \
    "\r\n"
#define JSON_RESPONSE_HEADER_SIZE (sizeof(JSON_RESPONSE_HEADER) - 1U)

/* Split a 64-bit counter into two %lu halves (JSON *_hi / *_lo fields). */
#define U64_HI(value) ((unsigned long)(((value) >> 32) & 0xFFFFFFFFULL))
#define U64_LO(value) ((unsigned long)((value) & 0xFFFFFFFFULL))

/* Append printf-formatted text at buffer[*offset] and advance *offset.
 * Returns false (offset unchanged) if the text does not fit completely. */
bool FsCustom_AppendJson(
    char *buffer,
    size_t buffer_size,
    size_t *offset,
    const char *format,
    ...
) __attribute__((format(printf, 4, 5)));

struct fs_file;

/* Why the web side refused a request. A code inside the firmware; the client
 * sees a token for it (the JSON "reason" of the IAP routes, the ?msg= of a
 * form redirect). */
typedef uint8_t FsCustomReasonType;

#define FS_CUSTOM_REASON_NONE           ((FsCustomReasonType)0U) /* not refused */
#define FS_CUSTOM_REASON_BUSY           ((FsCustomReasonType)1U)
#define FS_CUSTOM_REASON_LOGGER_RUNNING ((FsCustomReasonType)2U)
#define FS_CUSTOM_REASON_VERIFY_RUNNING ((FsCustomReasonType)3U)
#define FS_CUSTOM_REASON_UPLOAD_RUNNING ((FsCustomReasonType)4U)

/* The token the client sees for a reason; NULL for one without a token
 * (FS_CUSTOM_REASON_NONE, an unknown code). */
const char *FsCustom_ReasonToken(FsCustomReasonType reason);

/* Opens the response of a form route: a 303 to /can.shtml, with
 * ?msg=<token> for a refused request (FS_CUSTOM_REASON_NONE: no parameter).
 * The response carries its own header. Returns 0 for a reason without a
 * redirect. */
int FsCustom_OpenRedirect(struct fs_file *file, FsCustomReasonType reason);

/* Opens the response of a JSON route whose request is still in progress:
 * 503 with Retry-After and {"ok":false,"reason":"busy"}, with its own header. */
int FsCustom_OpenBusy(struct fs_file *file);

/* Endpoint handlers, one section per fs_custom_<scope>.c file. Open handlers
 * set up the lwIP file themselves; render handlers write their payload into
 * buffer and report its length (see FsCustom_OpenRendered). */

/* fs_custom_api.c: /api/... */
int FsCustomApi_OpenVersion(struct fs_file *file, const char *name);
bool FsCustomApi_RenderCard(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
);

/* fs_custom_iap.c: /iap/... */
bool FsCustomIap_RenderStatus(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
);
/* Deferred route: the request goes to the app at open, the page renders
 * when EthAppPort_PrepareFirmwareUploadDone() arrives. */
int FsCustomIap_OpenPrepare(struct fs_file *file, const char *name);
bool FsCustomIap_OwnsFile(const struct fs_file *file);
uint8_t FsCustomIap_CanRead(struct fs_file *file);
uint8_t FsCustomIap_WaitRead(
    struct fs_file *file,
    void (*callback_fn)(void *arg),
    void *callback_arg
);
int FsCustomIap_Read(struct fs_file *file, char *buffer, int count);
void FsCustomIap_Close(struct fs_file *file);
bool FsCustomIap_RenderApply(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
);

/* fs_custom_logger.c: /logger/... */
bool FsCustomLogger_RenderStatus(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
);
bool FsCustomLogger_RenderDebug(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
);
bool FsCustomLogger_RenderErrors(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
);

/* fs_custom_logs.c: /logs/... (CAN.LOG downloads keep state across reads) */
int FsCustomLogs_OpenFile(struct fs_file *file, const char *name);
/* Returns FS_READ_DELAYED while the app reads; callback_fn resumes httpd. */
int FsCustomLogs_Read(
    struct fs_file *file,
    char *buffer,
    int count,
    void (*callback_fn)(void *arg),
    void *callback_arg
);
void FsCustomLogs_Close(struct fs_file *file);
bool FsCustomLogs_RenderMeta(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
);
bool FsCustomLogs_RenderConfig(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
);
