#include "lwip/apps/fs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "fs_custom_internal.h"
#include "EthAppPort.h"
#include "instrumentation.h"
#include "build_manifest.h"

#if LWIP_HTTPD_CUSTOM_FILES

#define APP_CARD_STRING                                                        \
    "{\"present\":%s,\"manufacturer_id\":%u,\"oem_id\":\"%c%c\","              \
    "\"product_name\":\"%c%c%c%c%c\",\"revision\":\"%u.%u\","                  \
    "\"serial\":%lu,\"manufactured\":\"%04u-%02u\",\"capacity_mb\":%lu}"

/* Version endpoint payload: the generated manifest fragment plus the effective
 * instrumentation selection, closing the JSON. */
static const char AppVersionData[] = BUILD_MANIFEST_JSON_HEAD
    ",\"component_trace\":\"" COMPONENT_TRACE_NAME "\"}}";

/* CID identity fields are raw register bytes; off-brand cards leave some
 * non-ASCII. Keep the JSON printable. */
static char FsCardAscii(char c)
{
    unsigned char u = (unsigned char)c;
    return (u >= 0x20U && u < 0x7FU) ? (char)u : '?';
}

int FsCustomApi_OpenVersion(struct fs_file *file, const char *name)
{
    (void)name;

    file->data           = AppVersionData;
    file->len            = (int)(sizeof(AppVersionData) - 1U);
    file->index          = 0;
    file->is_custom_file = 0;
    return 1;
}

bool FsCustomApi_RenderCard(
    char *buffer,
    size_t buffer_size,
    size_t *payload_size
)
{
    const NetMsgSnapshotType *snapshot = EthAppPort_GetSnapshot();
    const NetMsgCardType *card;
    int n;

    if (NULL == snapshot)
    {
        return false;
    }

    card = &snapshot->state.card;

    n = snprintf(
        buffer,
        buffer_size,
        APP_CARD_STRING,
        (0U != card->present) ? "true" : "false",
        (unsigned)card->manufacturer_id,
        FsCardAscii(card->oem_id[0]),
        FsCardAscii(card->oem_id[1]),
        FsCardAscii(card->product_name[0]),
        FsCardAscii(card->product_name[1]),
        FsCardAscii(card->product_name[2]),
        FsCardAscii(card->product_name[3]),
        FsCardAscii(card->product_name[4]),
        (unsigned)card->revision_major,
        (unsigned)card->revision_minor,
        (unsigned long)card->serial_number,
        (unsigned)card->manufacturing_year,
        (unsigned)card->manufacturing_month,
        (unsigned long)(card->sector_count / 2048U)
    );

    if (n < 0 || (size_t)n >= buffer_size)
    {
        return false;
    }

    *payload_size = (size_t)n;
    return true;
}

#endif
