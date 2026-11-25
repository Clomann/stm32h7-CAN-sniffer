#pragma once

/* Outbound seam of the network stack: every call from the web code
 * (httpd, CGI/SSI, fs_custom*, httpd_post, WebInterface) into the rest of the
 * firmware goes through these functions. The web code must not call app
 * modules directly.
 *
 * Commands and settings are NetMsg events over a Channel (network side:
 * EthAppPortNet.c);
 * the application side (app/cores/cm7/Src/EthAppPort.c) handles them and
 * implements the other functions directly. Telemetry and state are read from
 * the snapshot the application side publishes.
 *
 * What the application may refuse is a NetMsg request (EthAppPort_SendRequest,
 * through NetRequest.c): the application answers it with a reply over a second
 * Channel, which EthAppPortNet_Process() drains on the network side.
 *
 * Requests (EthAppPort_Request*) only queue work. The application completes
 * them later from EthAppPort_Process() by calling the matching *Done
 * function, which the web side implements; never from inside the request. */

#include <stddef.h>
#include <stdint.h>

#include "NetMsgSnapshot.h"
#include "UpdateIngestPipeline.h"

typedef uint8_t EthAppPortStatusType;

#define ETH_APP_PORT_OK     ((EthAppPortStatusType)0U)
#define ETH_APP_PORT_NOT_OK ((EthAppPortStatusType)1U)

/* --- Commands (Core0Task0) ---------------------------------------------- */

/* Commands are events: they return at once and take effect when the
 * application side runs EthAppPort_Process(). They keep their order.
 * ETH_APP_PORT_NOT_OK: the event was not sent (Channel full) and has no
 * effect. */

/* 0 = stop logging, 1 = start logging. */
EthAppPortStatusType EthAppPort_RequestAction(uint8_t action);
EthAppPortStatusType EthAppPort_RequestFormatting(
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
EthAppPortStatusType
EthAppPort_RequestSettings(const EthAppPortSettingsType *settings);

/* --- Firmware update (Core0Task0, UpdateIngestPipeline) ----------------- */

void EthAppPort_ResetFirmwareVerify(void);
void EthAppPort_RequestFirmwareVerify(void);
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

/* --- Requests ----------------------------------------------------------- */

/* Sends a request (a NET_REQ_* type; the payload starts with its uint32_t
 * req_id). The application side answers every request with exactly one reply,
 * also when it refuses it. NetRequest.c owns the ids and the reply credits.
 * ETH_APP_PORT_NOT_OK: not sent (Channel full). */
EthAppPortStatusType
EthAppPort_SendRequest(uint16_t type, const void *payload, uint16_t len);

/* --- Telemetry and state (snapshot) ------------------------------------- */

/* The latest snapshot. NetMsgStateType is current as of the application side's
 * last EthAppPort_Process(), the rest at most NET_MSG_SNAPSHOT_PERIOD_MS old.
 * Network side only; the copy stays valid until the next call. */
const NetMsgSnapshotType *EthAppPort_GetSnapshot(void);

/* A /logger/status response showed the buffer telemetry of the snapshot read
 * last: the next *_since_status window starts after that snapshot. An event,
 * like the commands; if it gets lost, the next response covers both windows. */
void EthAppPort_StatusWindowReported(void);

/* --- SD card (FileHandler) ---------------------------------------------- */

/* The card's identity and size are part of the snapshot state. */

/* One log file open at a time (the CAN.LOG download). Open reports the file
 * size; it leaves the file closed on error. A read fills data with the next
 * len bytes and completes with EthAppPort_LogFileReadDone; data must stay
 * valid until then. Close
 * cancels a read that has not run yet. */
EthAppPortStatusType EthAppPort_LogFileOpen(const char *name, uint32_t *size);
void EthAppPort_RequestLogFileRead(char *data, uint32_t len);
void EthAppPort_LogFileReadDone(EthAppPortStatusType status);
void EthAppPort_LogFileClose(void);

/* --- Network side -------------------------------------------------------- */

/* Drains the replies of the application side and hands them to the requests
 * that wait for them, then sends requests that waited for room (D9). Called by
 * the task that owns the network side, after EthAbs_Poll() and not hidden in
 * it: Core0Task0's loop as long as both sides run there, NetTask later. */
void EthAppPortNet_Process(void);

/* --- Application side ---------------------------------------------------- */

/* Runs queued requests. Called by the task that owns the application side
 * (Core0Task0, after EthAbs_Poll()). */
void EthAppPort_Process(void);
