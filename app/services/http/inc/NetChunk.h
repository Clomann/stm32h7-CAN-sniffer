#pragma once

/* Chunks for bulk data between the network side and the application side
 * (streams). One pool per direction, owned by the network side: it takes a
 * chunk, lends it to the application with a request and gets it back with the
 * reply. Only the chunk id travels in a message; the data is not copied
 * between the sides. The Channel orders the hand-over: the application only
 * touches a chunk between receiving the request and sending the reply.
 *
 * The pool state (free, owner) is written by the network side only. The data
 * is reached by id from both sides, through NetChunk_Data(). */

#include <stdbool.h>
#include <stdint.h>

typedef uint8_t NetChunkIdType;

#define NET_CHUNK_NONE ((NetChunkIdType)0xFFU)

typedef uint8_t NetChunkPoolType;

/* Log download: the application writes, the network side reads. */
#define NET_CHUNK_POOL_DOWNLOAD ((NetChunkPoolType)0U)
#define NET_CHUNK_POOL_COUNT    1U

/* httpd sends at most HTTPD_MAX_WRITE_LEN (2 * TCP_MSS) per call. */
#define NET_CHUNK_SIZE           2920U
#define NET_CHUNK_DOWNLOAD_COUNT 1U
#define NET_CHUNK_COUNT          NET_CHUNK_DOWNLOAD_COUNT

_Static_assert(NET_CHUNK_COUNT < NET_CHUNK_NONE, "chunk ids are uint8_t");

/* Who may touch a chunk's data: the network side while it holds the chunk,
 * the application while it is lent. */
typedef uint8_t NetChunkOwnerType;

#define NET_CHUNK_OWNER_WEB ((NetChunkOwnerType)0U)
#define NET_CHUNK_OWNER_APP ((NetChunkOwnerType)1U)

/* The contract: a chunk is free, held by the network side (WEB) or lent to
 * the application (APP), and moves only like this:
 *
 *   free --Take--> WEB --Lend--> APP --TakeBack--> WEB --Return--> free
 *
 * A call on a chunk in another state changes nothing, counts a violation
 * (NetChunk_Violations()) and fails. NET_CHUNK_NONE is no chunk: Lend,
 * TakeBack and Return accept it and do nothing. */

/* --- Network side --------------------------------------------------------- */

/* Before the first take: all chunks free (DTCM, not zero-initialised). */
void NetChunk_Init(void);

/* A free chunk of the pool for a network-side owner; NET_CHUNK_NONE if none
 * is free. */
NetChunkIdType NetChunk_Take(NetChunkPoolType pool);

/* WEB -> APP: the chunk goes to the application with a request. */
bool NetChunk_Lend(NetChunkIdType id);

/* APP -> WEB: the chunk is back with the reply, or its request is taken back
 * before it was sent. */
bool NetChunk_TakeBack(NetChunkIdType id);

/* WEB -> free. */
void NetChunk_Return(NetChunkIdType id);

/* Free chunks of the pool, for tests and the debugger. */
uint32_t NetChunk_FreeCount(NetChunkPoolType pool);

/* Calls that broke the contract, both sides; 0 unless there is a bug. For
 * tests and the debugger. */
uint32_t NetChunk_Violations(void);

/* --- Both sides ----------------------------------------------------------- */

/* NET_CHUNK_SIZE bytes of a chunk that owner holds: the network side passes
 * NET_CHUNK_OWNER_WEB, the application NET_CHUNK_OWNER_APP. NULL, and a
 * violation, for a chunk that owner does not hold. */
uint8_t *NetChunk_Data(NetChunkIdType id, NetChunkOwnerType owner);
