#pragma once

/* Outbound seam of the network stack: every call from the web code
 * (httpd, CGI/SSI, fs_custom*, httpd_post, WebInterface) into the rest of the
 * firmware goes through these functions. The web code must not call app
 * modules directly.
 *
 * Commands and settings are NetMsg events over a Channel (network side:
 * EthAppPortNet.c);
 * the application side (app/cores/cm7/Src/EthAppPort.c) handles them and
 * implements the other functions directly.
 *
 * Requests (EthAppPort_Request*) only queue work. The application completes
 * them later from EthAppPort_Process() by calling the matching *Done
 * function, which the web side implements; never from inside the request. */

#include <stddef.h>
#include <stdint.h>

#include "NetMsgSnapshot.h"
#include "ErrorRecorder.h"
#include "SdTypes.h"
#include "UpdateIngestPipeline.h"

typedef uint8_t EthAppPortStatusType;

#define ETH_APP_PORT_OK     ((EthAppPortStatusType)0U)
#define ETH_APP_PORT_NOT_OK ((EthAppPortStatusType)1U)

/* --- Commands (Core0Task0) ---------------------------------------------- */

/* Commands are events: they return at once and take effect when the
 * application side runs EthAppPort_Process(). They keep their order. */

/* 0 = stop logging, 1 = start logging. */
void EthAppPort_RequestAction(uint8_t action);
void EthAppPort_RequestFormatting(
    uint32_t cluster_size,
    uint32_t log_file_size,
    uint32_t log_file_count
);

/* --- Settings (SettingsHandler) ----------------------------------------- */

/* A field of 0 keeps the current value. */
typedef struct
{
    uint32_t baudrate; /* bit/s */
    uint8_t mode; /* 1 = normal, 2 = listen only, 3 = off */
} EthAppPortCanSettingsType;

typedef struct
{
    EthAppPortCanSettingsType can1;
    EthAppPortCanSettingsType can2;
    uint8_t apply; /* 1 = apply the CAN settings once the tracer is stopped */
} EthAppPortSettingsType;

/* The settings of one /can.cgi request. An event, like the commands. */
void EthAppPort_RequestSettings(const EthAppPortSettingsType *settings);
/* SSI tag text for can.shtml; returns the inserted length. */
int EthAppPort_GetSetting(int iIndex, char *pcInsert, int iInsertLen);

/* --- Firmware update (Core0Task0, UpdateIngestPipeline) ----------------- */

void EthAppPort_ResetFirmwareVerify(void);
void EthAppPort_RequestFirmwareVerify(void);
void EthAppPort_GetFirmwareVerifyStatus(
    uint8_t *state,
    uint32_t *processed,
    uint32_t *total
);
uint8_t EthAppPort_IsFirmwareVerified(void);
void EthAppPort_RequestFirmwareApply(void);

/* Erases the upload slot; completes with EthAppPort_PrepareFirmwareUploadDone
 * (prepared: 1 = slot erased, 0 = failed). */
void EthAppPort_RequestPrepareFirmwareUpload(void);
void EthAppPort_PrepareFirmwareUploadDone(uint8_t prepared);

/* The context lives per POST connection in httpd_post.c. */
UpdateIngestPipelineStatusType EthAppPort_FwIngestBegin(
    UpdateIngestPipelineContextType *context,
    uint32_t content_size
);
UpdateIngestPipelineStatusType EthAppPort_FwIngestPush(
    UpdateIngestPipelineContextType *context,
    const uint8_t *data,
    size_t len
);
UpdateIngestPipelineStatusType
EthAppPort_FwIngestFinish(UpdateIngestPipelineContextType *context);
UpdateIngestPipelineStatusType
EthAppPort_FwIngestAbort(UpdateIngestPipelineContextType *context);

/* --- Telemetry (CanLogManager, ErrorRecorder) --------------------------- */

uint8_t EthAppPort_GetCanLogHeadIndex(uint32_t *index);
uint8_t EthAppPort_GetCanLogTailIndex(uint32_t *index);
uint8_t EthAppPort_GetCanLogCapacity(uint32_t *capacity);
uint8_t EthAppPort_GetCanLogFrameCount(uint64_t *count);
uint8_t EthAppPort_IsTracerRunning(uint8_t *running);
_Bool EthAppPort_IsAnyFrameLostFlag(void);
uint8_t EthAppPort_GetPreallocErrorFlag(uint8_t *flag);
uint8_t EthAppPort_GetBusloadCan1(float *busload);
uint8_t EthAppPort_GetBusloadCan2(float *busload);
uint8_t EthAppPort_GetCanAbsRxHighWaterCan1(uint32_t *frames);
uint8_t EthAppPort_GetCanAbsRxHighWaterCan2(uint32_t *frames);
uint8_t EthAppPort_GetCanAbsRxCapacity(uint32_t *frames);
uint8_t EthAppPort_GetCanAbsHwRxFifoHighWaterCan1(uint32_t *frames);
uint8_t EthAppPort_GetCanAbsHwRxFifoHighWaterCan2(uint32_t *frames);
uint8_t EthAppPort_GetCanAbsHwRxFifoCapacity(uint32_t *frames);
uint8_t
EthAppPort_GetStaticTxReplayStatsCan1(NetMsgStaticTxReplayStatsType *stats);
uint8_t
EthAppPort_GetStaticTxReplayStatsCan2(NetMsgStaticTxReplayStatsType *stats);
uint8_t EthAppPort_GetCanAbsFdcanHealthCan1(NetMsgFdcanHealthStatsType *stats);
uint8_t EthAppPort_GetCanAbsFdcanHealthCan2(NetMsgFdcanHealthStatsType *stats);
uint8_t EthAppPort_GetFdcanMsgPortHighWater(uint32_t *bytes);
uint8_t EthAppPort_GetFdcanMsgPortCapacity(uint32_t *bytes);
uint8_t EthAppPort_GetCanLogSdTimingMaxUs(
    uint32_t *write_us,
    uint32_t *sync_us,
    uint32_t *store_block_us
);
uint8_t
EthAppPort_GetCanLogBufferTelemetry(NetMsgCanLogBufferTelemetryType *telemetry);
uint32_t EthAppPort_GetLogFileSize(void);
uint32_t EthAppPort_GetLogFileCount(void);
uint32_t EthAppPort_GetClusterSize(void);
uint8_t EthAppPort_GetErrorSnapshot(ErrorRecorderSnapshotType *snapshot);
/* ETH_APP_PORT_OK: counters is filled. */
EthAppPortStatusType
EthAppPort_GetDebugCounters(NetMsgDebugCountersType *counters);

/* --- SD card (MmcAdapter, FileHandler) ---------------------------------- */

EthAppPortStatusType EthAppPort_GetCardId(SdCidRegisterType *cid);
EthAppPortStatusType EthAppPort_GetCardSectorCount(uint32_t *sector_count);

/* One log file open at a time (the CAN.LOG download). Open reports the file
 * size; it leaves the file closed on error. A read fills data with the next
 * len bytes and completes with EthAppPort_LogFileReadDone; data must stay
 * valid until then. Close
 * cancels a read that has not run yet. */
EthAppPortStatusType EthAppPort_LogFileOpen(const char *name, uint32_t *size);
void EthAppPort_RequestLogFileRead(char *data, uint32_t len);
void EthAppPort_LogFileReadDone(EthAppPortStatusType status);
void EthAppPort_LogFileClose(void);

/* --- Application side ---------------------------------------------------- */

/* Runs queued requests. Called by the task that owns the application side
 * (Core0Task0, after EthAbs_Poll()). */
void EthAppPort_Process(void);
