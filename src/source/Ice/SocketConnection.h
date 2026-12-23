/*******************************************
Socket Connection internal include file
*******************************************/
#ifndef __KINESIS_VIDEO_WEBRTC_SOCKET_CONNECTION__
#define __KINESIS_VIDEO_WEBRTC_SOCKET_CONNECTION__

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define SOCKET_SEND_RETRY_TIMEOUT_MILLI_SECOND 500
#define MAX_SOCKET_WRITE_RETRY                 3

#define CLOSE_SOCKET_IF_CANT_RETRY(e, ps)                                                                                                            \
    if ((e) != EAGAIN && (e) != EWOULDBLOCK && (e) != EINTR && (e) != EINPROGRESS && (e) != EPERM && (e) != EALREADY && (e) != ENETUNREACH) {        \
        DLOGD("Close socket %d", (ps)->localSocket);                                                                                                 \
        ATOMIC_STORE_BOOL(&(ps)->connectionClosed, TRUE);                                                                                            \
    }

// Send errors about one datagram or its route: no route to the host, no answer to ARP or neighbor discovery, a source
// address that is gone for now, or a datagram that is too large. A UDP socket sends to other peers too, so it stays open.
#ifdef EHOSTDOWN
#define IS_DATAGRAM_SEND_ERROR(e) ((e) == EHOSTUNREACH || (e) == EHOSTDOWN || (e) == EADDRNOTAVAIL || (e) == EMSGSIZE)
#else
// The Windows C runtime has no EHOSTDOWN
#define IS_DATAGRAM_SEND_ERROR(e) ((e) == EHOSTUNREACH || (e) == EADDRNOTAVAIL || (e) == EMSGSIZE)
#endif

typedef STATUS (*ConnectionDataAvailableFunc)(UINT64, struct __SocketConnection*, PBYTE, UINT32, PKvsIpAddress, PKvsIpAddress);

typedef struct __SocketConnection SocketConnection;
#define SOCKET_CONNECTION_IDLE     0
#define SOCKET_CONNECTION_IN_USE   1
#define SOCKET_CONNECTION_ORPHANED 2

struct __SocketConnection {
    /* Indicate whether this socket is marked for cleanup */
    volatile ATOMIC_BOOL connectionClosed;
    /* Process incoming bits */
    volatile ATOMIC_BOOL receiveData;

    /* Who may free the socket: SOCKET_CONNECTION_IDLE, SOCKET_CONNECTION_IN_USE while the
     * connection listener polls or reads it, or SOCKET_CONNECTION_ORPHANED once a free
     * timed out waiting for the listener, which then frees it on release. */
    volatile SIZE_T inUse;

    INT32 localSocket;
    KVS_SOCKET_PROTOCOL protocol;
    KvsIpAddress peerIpAddr;
    KvsIpAddress hostIpAddr;

    BOOL secureConnection;
    PTlsSession pTlsSession;
    PDtlsSession pDtlsSession;

    MUTEX lock;

    ConnectionDataAvailableFunc dataAvailableCallbackFn;
    UINT64 dataAvailableCallbackCustomData;
    UINT64 tlsHandshakeStartTime;

    /* Hostname for TLS/DTLS verification */
    PCHAR hostname;
};
typedef struct __SocketConnection* PSocketConnection;

/**
 * Create a SocketConnection object and store it in PSocketConnection. creates a socket based on KVS_SOCKET_PROTOCOL
 * specified, and bind it to the host IP address. If the protocol is tcp, then peer IP address is required and it will
 * try to establish the tcp connection.
 *
 * @param - KVS_IP_FAMILY_TYPE - IN - Family for the socket. Must be one of KVS_IP_FAMILY_TYPE
 * @param - KVS_SOCKET_PROTOCOL - IN - socket protocol. TCP or UDP
 * @param - PKvsIpAddress - IN - host IP address to bind to (OPTIONAL)
 * @param - PKvsIpAddress - IN - peer IP address to connect in case of TCP (OPTIONAL)
 * @param - UINT64 - IN - data available callback custom data
 * @param - ConnectionDataAvailableFunc - IN - data available callback (OPTIONAL)
 * @param - UINT32 - IN - send buffer size in bytes
 * @param - PSocketConnection* - OUT - the resulting SocketConnection struct
 *
 * @return - STATUS - status of execution
 */
STATUS createSocketConnection(KVS_IP_FAMILY_TYPE, KVS_SOCKET_PROTOCOL, PKvsIpAddress, PKvsIpAddress, UINT64, ConnectionDataAvailableFunc, UINT32,
                              PSocketConnection*);

/**
 * Free the SocketConnection struct. If the connection listener still holds the socket after
 * KVS_ICE_TURN_CONNECTION_SHUTDOWN_TIMEOUT, the listener frees it when it releases it.
 * The caller's pointer is set to NULL in both cases.
 *
 * @param - PSocketConnection* - IN - SocketConnection to be freed
 *
 * @return - STATUS - status of execution
 */
STATUS freeSocketConnection(PSocketConnection*);

/**
 * Called by the connection listener when it no longer uses a socket it gathered for a poll.
 * Frees the socket if freeSocketConnection timed out waiting for this release.
 *
 * @param - PSocketConnection - IN - SocketConnection the listener held
 */
VOID socketConnectionRelease(PSocketConnection);

/**
 * Close and free a socket connection that nothing else holds.
 *
 * @param - PSocketConnection - IN - SocketConnection to close and free
 */
VOID socketConnectionFreeResources(PSocketConnection);

/**
 * Given a created SocketConnection, initialize TLS or DTLS handshake depending on the socket protocol
 *
 * @param - PSocketConnection - IN - the SocketConnection struct
 * @param - BOOL - IN - will SocketConnection act as server during the TLS or DTLS handshake
 * @param - TIMER_QUEUE_HANDLE - IN - timer queue used by DTLS to schedule handshake retransmissions. Ignored for
 * TCP/TLS sockets.
 * @param - PUINT16 - IN - OPTIONAL - the DTLS key exchange groups (MAX_DTLS_KEY_EXCHANGE_GROUPS entries, see
 * KvsRtcConfiguration.dtlsKeyExchangeGroups); NULL keeps the crypto library's defaults. Ignored for TCP/TLS sockets.
 *
 * @return - STATUS - status of execution
 */
STATUS socketConnectionInitSecureConnection(PSocketConnection, BOOL, TIMER_QUEUE_HANDLE, PUINT16);

/**
 * Given a created SocketConnection, send data through the underlying socket. If socket type is UDP, then destination
 * address is required. If socket type is tcp, destination address is ignored and data is send to the peer address provided
 * at SocketConnection creation. If socketConnectionInitSecureConnection has been called then data will be encrypted,
 * otherwise data will be sent as is.
 *
 * @param - PSocketConnection - IN - the SocketConnection struct
 * @param - PBYTE - IN - buffer containing unencrypted data
 * @param - UINT32 - IN - length of buffer
 * @param - PKvsIpAddress - IN - destination address. Required only if socket type is UDP.
 *
 * @return - STATUS - status of execution
 */
STATUS socketConnectionSendData(PSocketConnection, PBYTE, UINT32, PKvsIpAddress);

/**
 * If PSocketConnection is not secure then nothing happens, otherwise assuming the bytes passed in are encrypted, and
 * the encryted data will be replaced with unencrypted data at function return.
 *
 * @param - PSocketConnection - IN - the SocketConnection struct
 * @param - PBYTE - IN/OUT - buffer containing encrypted data. Will contain unencrypted on successful return
 * @param - UINT32 - IN - available length of buffer
 * @param - PUINT32 - IN/OUT - length of encrypted data. Will contain length of decrypted data on successful return
 *
 * @return - STATUS - status of execution
 */
STATUS socketConnectionReadData(PSocketConnection, PBYTE, UINT32, PUINT32);

/**
 * Tear down any active TLS/DTLS session while keeping the underlying socket open.
 *
 * @param - PSocketConnection - IN - the SocketConnection struct
 *
 * @return - STATUS - status of execution
 */
STATUS socketConnectionShutdownSecureSession(PSocketConnection);

/**
 * Mark PSocketConnection as closed
 *
 * @param - PSocketConnection - IN - the SocketConnection struct
 *
 * @return - STATUS - status of execution
 */
STATUS socketConnectionClosed(PSocketConnection);

/**
 * Check if PSocketConnection is closed
 *
 * @param - PSocketConnection - IN - the SocketConnection struct
 *
 * @return - BOOL - whether connection is closed
 */
BOOL socketConnectionIsClosed(PSocketConnection);

/**
 * Return whether socket has been connected. Return TRUE for UDP sockets.
 * Return TRUE for TCP sockets once the connection has been established, otherwise return FALSE.
 *
 * @param - PSocketConnection - IN - the SocketConnection struct
 *
 * @return - STATUS - status of execution
 */
BOOL socketConnectionIsConnected(PSocketConnection);

// internal functions
STATUS socketSendDataWithRetry(PSocketConnection, PBYTE, UINT32, PKvsIpAddress, PUINT32);

// TLS and DTLS session callbacks used by SocketConnection to forward encrypted records and react to handshake state
// changes. These are internal hooks for the secure transport path, not part of the public SocketConnection API.
STATUS socketConnectionTlsSessionOutBoundPacket(UINT64, PBYTE, UINT32);
VOID socketConnectionTlsSessionOnStateChange(UINT64, TLS_SESSION_STATE);
VOID socketConnectionDtlsSessionOnStateChange(UINT64, RTC_DTLS_TRANSPORT_STATE);
VOID socketConnectionDtlsSessionOutBoundPacket(UINT64, PBYTE, UINT32);

#ifdef __cplusplus
}
#endif
#endif /* __KINESIS_VIDEO_WEBRTC_SOCKET_CONNECTION__ */
