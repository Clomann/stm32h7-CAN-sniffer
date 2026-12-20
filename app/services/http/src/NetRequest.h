#pragma once

/* Requests with replies, web side (D10, D11). A request lives exactly as long
 * as its owner. Its owner is either the connection that waits for the answer
 * (a deferred route) or a web-side state model without a connection (the
 * upload in httpd_post.c, file NULL). NetRequest binds the request to its
 * owner, sends it with an id, keeps it until there is room, matches the reply
 * and, for a connection, resumes httpd. The owner only builds the payload and
 * reacts to the reply in its done(). No cancel and no own timeout: when the
 * connection closes, the request is forgotten, and a reply that comes later
 * is dropped by its id. A request without a connection is free again when its
 * done() runs; its owner may forget a waiting one itself.
 *
 * The requests live in a pool here: one per kind, the log read one per
 * download chunk. Replies cannot be lost: a request is only sent with a free
 * reply credit, so the application always finds room in NetMsg_AppToNet.
 * Requests leave in the order they were sent: none overtakes one that waits.
 *
 * A request may carry a chunk (NetChunk.h): it is lent with the request and
 * taken back with the reply, which hands it to done() through reply.chunk.
 * When the owner is gone, NetRequest returns it to its pool: at once for a
 * request that was never sent, with the late reply for one that was.
 *
 * Network side only (the task that runs httpd). */

#include <stdint.h>

#include "Channel.h"
#include "NetChunk.h"
#include "NetMsg.h"
#include "fs_custom_internal.h"

typedef uint8_t NetRequestStateType;

#define NET_REQUEST_IDLE    ((NetRequestStateType)0U) /* free */
#define NET_REQUEST_WAITING ((NetRequestStateType)1U) /* bound, to be sent */
#define NET_REQUEST_SENT    ((NetRequestStateType)2U) /* waits for its reply */
#define NET_REQUEST_DONE    ((NetRequestStateType)3U) /* answered, until close */
/* A request without a connection skips DONE: back to IDLE before its done(),
 * which may send the next one on the same entry. */

/* What NetRequest_Send() did. */
typedef uint8_t NetRequestStatusType;

/* Sent; the reply comes through EthAppPortNet_Process(). */
#define NET_REQUEST_E_SENT ((NetRequestStatusType)0U)
/* No reply credit or the Channel is full: sent by NetRequest_Process() once
 * there is room. */
#define NET_REQUEST_E_WAITING ((NetRequestStatusType)1U)
/* A running job blocks it (snapshot hint): not sent, answered at once through
 * done() with a NET_MSG_REPLY_BLOCKED reply made up on the web side. */
#define NET_REQUEST_E_BLOCKED ((NetRequestStatusType)2U)
/* One of this kind is still in progress or being answered; nothing bound. */
#define NET_REQUEST_E_BUSY ((NetRequestStatusType)3U)
/* No payload room for the id, or too large; nothing bound. */
#define NET_REQUEST_E_PARAM ((NetRequestStatusType)4U)

/* Replies go at CHANNEL_PRIO_NORMAL, so one ring of NetMsg_AppToNet holds
 * them: at most that many requests may wait for a reply. */
#define NET_REQUEST_CREDITS CHANNEL_SLOTS

_Static_assert(
    NET_REQUEST_CREDITS <= CHANNEL_SLOTS,
    "more credits than the reply ring holds"
);

struct fs_file;

typedef struct NetRequest NetRequestType;

/* The owner's reaction to the reply (req->reply). A route renders the answer
 * and hands it over with NetRequest_Respond(); a state model updates itself. */
typedef void (*NetRequestDoneFn)(NetRequestType *req);

struct NetRequest
{
    uint16_t req_type; /* NET_REQ_* */
    NetRequestStateType state;
    uint32_t req_id; /* 0 = none */
    uint32_t order; /* when it was bound: waiting requests leave oldest first */
    NetChunkIdType chunk; /* lent with the request, NET_CHUNK_NONE if none */
    NetRequestDoneFn done;
    struct fs_file *file; /* the owning connection; NULL: a state model */
    void (*resume)(void *arg); /* httpd's wait callback, NULL if none */
    void *resume_arg;
    const char *response; /* the rendered answer, set by NetRequest_Respond */
    uint16_t payload_len;
    uint8_t payload[CHANNEL_PAYLOAD_MAX]; /* kept until sent */
    NetMsgReplyType reply;
};

/* Before the first request: clears the pool (DTCM, not zero-initialised). */
void NetRequest_Init(void);

/* A free request of this kind (NET_REQ_*), otherwise the first one of the kind
 * (NetRequest_Send() then answers NET_REQUEST_E_BUSY); NULL if it is not a
 * request. */
NetRequestType *NetRequest_Get(uint16_t req_type);

/* Binds req to the connection that opened file, or to a state model (file
 * NULL), and sends the payload (first 4 bytes: room for the req_id, filled in
 * here). A route sets up file before (data NULL, a placeholder len), so httpd
 * reads through fs_read_async_custom() until done() has rendered the answer.
 * done() may run inside this call (NET_REQUEST_E_BLOCKED). */
NetRequestStatusType NetRequest_Send(
    NetRequestType *req,
    struct fs_file *file,
    NetRequestDoneFn done,
    const void *payload,
    uint16_t len
);

/* NetRequest_Send() for a state model (no connection) whose request carries a
 * chunk it has taken (NetChunk_Take()); the payload names it too. From here on the chunk belongs
 * to the request until done() gets it back through reply.chunk, also for
 * NET_REQUEST_E_BLOCKED. Not bound (E_BUSY, E_PARAM): it stays the owner's;
 * E_PARAM also when the owner does not hold the chunk (NetChunk_Lend()). */
NetRequestStatusType NetRequest_SendChunk(
    NetRequestType *req,
    NetRequestDoneFn done,
    const void *payload,
    uint16_t len,
    NetChunkIdType chunk
);

/* For done(): the answer to send, len bytes. data must stay unchanged until
 * the connection closes; the request stays bound until then. */
void NetRequest_Respond(NetRequestType *req, const char *data, int len);

/* Why the web side refuses, for a job mask: the lowest blocking job wins. */
FsCustomReasonType NetRequest_BlockedReason(uint8_t blocked_by);

/* --- EthAppPortNet_Process() --------------------------------------------- */

/* A reply from the application side (type: the request type it answers).
 * Returns its credit; completes the request with that id, or drops the reply
 * if its owner is gone and returns its chunk. */
void NetRequest_OnReply(uint16_t req_type, const NetMsgReplyType *reply);

/* Replies that named another chunk than their request lent: 0 unless the
 * application has a bug. For tests and the debugger. */
uint32_t NetRequest_WrongChunkReplies(void);

/* Sends waiting requests, oldest first, while there is a credit and room. */
void NetRequest_Process(void);

/* --- fs_custom.c (httpd's custom file hooks) ----------------------------- */

/* The request bound to file; NULL for a file without one. */
NetRequestType *NetRequest_FindFile(const struct fs_file *file);
uint8_t NetRequest_CanRead(const NetRequestType *req);
uint8_t NetRequest_WaitRead(
    NetRequestType *req,
    void (*callback_fn)(void *arg),
    void *callback_arg
);
/* Copies the answer; FS_READ_DELAYED until there is one. */
int NetRequest_Read(
    const NetRequestType *req,
    struct fs_file *file,
    char *buffer,
    int count
);
/* The owner is gone (the connection closed) or takes a waiting request back:
 * a waiting request is never sent and its chunk is free again, the reply of a
 * sent one is dropped. */
void NetRequest_Forget(NetRequestType *req);
