#pragma once

/* Parsing of the CAN settings form (/can.cgi as CGI GET or POST). The pairs
 * of one request are collected into an EthAppPortSettingsType, which the
 * caller hands to FsCustomForm_SetSettings() when the request is complete
 * and answers with FS_CUSTOM_RESULT_SETTINGS_PATH. */

#include "EthAppPort.h"

/* Takes one key/value pair: baud1, baud2 (250000, 500000, 1000000), mode1,
 * mode2 (1, 2, 3), action=apply. Unknown keys and values leave settings
 * unchanged. */
void HttpdSettings_Parse(
    EthAppPortSettingsType *settings,
    const char *key,
    const char *value
);

/* SSI tag text for can.shtml from the snapshot: tag 0 = baud1, 1 = mode1,
 * 2 = baud2, 3 = mode2. Returns the inserted length. */
int HttpdSettings_RenderTag(int tag, char *insert, int insert_len);
