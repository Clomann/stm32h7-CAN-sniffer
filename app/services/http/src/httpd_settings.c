#include "httpd_settings.h"

#include <stdio.h>
#include <string.h>

static uint32_t HttpdSettings_ParseBaudrate(const char *value)
{
    if (strcmp(value, "250000") == 0)
    {
        return 250000U;
    }
    if (strcmp(value, "500000") == 0)
    {
        return 500000U;
    }
    if (strcmp(value, "1000000") == 0)
    {
        return 1000000U;
    }

    return 0U;
}

static uint8_t HttpdSettings_ParseMode(const char *value)
{
    if (strcmp(value, "1") == 0)
    {
        return 1U;
    }
    if (strcmp(value, "2") == 0)
    {
        return 2U;
    }
    if (strcmp(value, "3") == 0)
    {
        return 3U;
    }

    return 0U;
}

static void HttpdSettings_SetBaudrate(uint32_t *baudrate, const char *value)
{
    uint32_t parsed = HttpdSettings_ParseBaudrate(value);

    if (parsed != 0U)
    {
        *baudrate = parsed;
    }
}

static void HttpdSettings_SetMode(uint8_t *mode, const char *value)
{
    uint8_t parsed = HttpdSettings_ParseMode(value);

    if (parsed != 0U)
    {
        *mode = parsed;
    }
}

void HttpdSettings_Parse(
    EthAppPortSettingsType *settings,
    const char *key,
    const char *value
)
{
    if (strcmp(key, "baud1") == 0)
    {
        HttpdSettings_SetBaudrate(&settings->can1.baudrate, value);
    }
    else if (strcmp(key, "baud2") == 0)
    {
        HttpdSettings_SetBaudrate(&settings->can2.baudrate, value);
    }
    else if (strcmp(key, "mode1") == 0)
    {
        HttpdSettings_SetMode(&settings->can1.mode, value);
    }
    else if (strcmp(key, "mode2") == 0)
    {
        HttpdSettings_SetMode(&settings->can2.mode, value);
    }
    else if ((strcmp(key, "action") == 0) && (strcmp(value, "apply") == 0))
    {
        settings->apply = 1U;
    }
}

static const char *HttpdSettings_BaudrateText(uint32_t baudrate)
{
    switch (baudrate)
    {
    case 250000U:
        return "250 kbit/s";
    case 500000U:
        return "500 kbit/s";
    case 1000000U:
        return "1 Mbit/s";
    default:
        return "n/a";
    }
}

static const char *HttpdSettings_ModeText(uint8_t mode)
{
    switch (mode)
    {
    case 1U:
        return "normal";
    case 2U:
        return "listen only";
    case 3U:
        return "off";
    default:
        return "n/a";
    }
}

int HttpdSettings_RenderTag(int tag, char *insert, int insert_len)
{
    const NetMsgSnapshotType *snapshot = EthAppPort_GetSnapshot();
    const NetMsgStateType *state;
    const char *text;

    if (NULL == snapshot)
    {
        return 0;
    }

    state = &snapshot->state;

    switch (tag)
    {
    case 0:
        text = HttpdSettings_BaudrateText(state->can1_baudrate);
        break;
    case 1:
        text = HttpdSettings_ModeText(state->can1_mode);
        break;
    case 2:
        text = HttpdSettings_BaudrateText(state->can2_baudrate);
        break;
    case 3:
        text = HttpdSettings_ModeText(state->can2_mode);
        break;
    default:
        return 0;
    }

    (void)snprintf(insert, (size_t)insert_len, "%s", text);
    return (int)strlen(insert);
}
