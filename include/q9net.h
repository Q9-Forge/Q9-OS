#pragma once
/* Experimental parameter-block operation. Zero ticket requests a new echo,
 * subsequent calls fetch the result. No pointers cross the boundary. */
#define Q9_NET_TICKET 12
#define Q9_NET_STATE  16
#define Q9_NET_RTT    20
#define Q9_NET_SIZE   24
enum q9_ping_state { Q9_PING_DONE, Q9_PING_PENDING, Q9_PING_TIMEOUT, Q9_PING_OFFLINE };

/* Q9_QUERY uses the same ticket and state, then little-endian fields.
 * Address is the numeric IPv4 value. Data is opaque and inline. */
#define Q9_NET_OP 24
#define Q9_NET_ADDRESS 28
#define Q9_NET_PORT 32
#define Q9_NET_LENGTH 34
#define Q9_NET_DATA 36
#define Q9_NET_CAP 452
#define Q9_QUERY_SIZE (Q9_NET_DATA+Q9_NET_CAP)
enum q9_query_kind { Q9_GATEWAY, Q9_DATAGRAM, Q9_STREAM, Q9_RESOLVE, Q9_MODULE_DIGEST,
    Q9_CONN_OPEN, Q9_CONN_STATUS, Q9_CONN_SEND, Q9_CONN_RECV, Q9_CONN_SHUT, Q9_CONN_RELEASE,
    Q9_ECHO_HOST };
/* Connection operations use ADDRESS for the destination on open, otherwise
 * the handle. PORT holds the destination port or receive capacity. The
 * signed return value replaces ADDRESS. Only receive returns inline bytes. */

/* One-shot development credential for the preloaded terminal server. */
#define Q9_TERM_CLAIM 0x100U
