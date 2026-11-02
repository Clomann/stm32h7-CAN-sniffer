#include "httpd_settings.h"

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
