#pragma once

/* Parsing of the CAN settings form (/can.cgi as CGI GET or POST). The pairs
 * of one request are collected into an EthAppPortSettingsType, which the
 * caller sends with EthAppPort_RequestSettings() when the request is
 * complete. */

#include "EthAppPort.h"

/* Takes one key/value pair: baud1, baud2 (250000, 500000, 1000000), mode1,
 * mode2 (1, 2, 3), action=apply. Unknown keys and values leave settings
 * unchanged. */
void HttpdSettings_Parse(
    EthAppPortSettingsType *settings,
    const char *key,
    const char *value
);
