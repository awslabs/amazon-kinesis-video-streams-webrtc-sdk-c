#define LOG_CLASS "SCTP"
#include "../Include_i.h"

PSctpContext acquireSctpContext()
{
    ENTERS();
    static SctpContext s = {.lastTickTime = 0, .isSctpInitialized = FALSE, .contextRefCnt = 0, .sctpContextLock = INVALID_MUTEX_VALUE};
    ATOMIC_INCREMENT(&s.contextRefCnt);
    LEAVES();
    return &s;
}

VOID releaseSctpContext(PSctpContext pSctpContext)
{
    ENTERS();
    ATOMIC_DECREMENT(&pSctpContext->contextRefCnt);
    LEAVES();
}

// Initializes SCTP context, in particular the lastTickTime used for timer handling
STATUS createSctpContext()
{
    ENTERS();
    PSctpContext pSctpContext = acquireSctpContext();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    CHK_WARN(!ATOMIC_LOAD_BOOL(&pSctpContext->isSctpInitialized), retStatus, "SCTP context already initialized, nothing to do");
    CHK_ERR(!IS_VALID_MUTEX_VALUE(pSctpContext->sctpContextLock), retStatus, "Mutex seems to have been created already");

    pSctpContext->sctpContextLock = MUTEX_CREATE(TRUE);
    CHK_ERR(IS_VALID_MUTEX_VALUE(pSctpContext->sctpContextLock), STATUS_NULL_ARG, "Mutex creation failed");
    MUTEX_LOCK(pSctpContext->sctpContextLock);
    locked = TRUE;
    pSctpContext->lastTickTime = GETTIME();
    ATOMIC_STORE_BOOL(&pSctpContext->isSctpInitialized, TRUE);
    DLOGI("Initialized SCTP context instance");

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pSctpContext->sctpContextLock);
    }
    releaseSctpContext(pSctpContext);
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS cleanupSctpContext()
{
    ENTERS();
    UINT64 shutdownTimeout;
    STATUS retStatus = STATUS_SUCCESS;

    PSctpContext pSctpContext = acquireSctpContext();

    DLOGD("Releasing SCTP context instance from cleanupSctpContext");
    releaseSctpContext(pSctpContext);

    CHK_WARN(ATOMIC_LOAD_BOOL(&pSctpContext->isSctpInitialized), STATUS_INVALID_OPERATION, "SCTP context not initialized, nothing to clean up");

    ATOMIC_STORE_BOOL(&pSctpContext->isSctpInitialized, FALSE);

    shutdownTimeout = GETTIME() + SCTP_CONTEXT_REFERENCE_WAIT_TIMEOUT;
    while (ATOMIC_LOAD(&pSctpContext->contextRefCnt) > 0 && GETTIME() < shutdownTimeout) {
        DLOGV("Waiting on all references to be returned...%d", pSctpContext->contextRefCnt);
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    if (IS_VALID_MUTEX_VALUE(pSctpContext->sctpContextLock)) {
        MUTEX_FREE(pSctpContext->sctpContextLock);
        pSctpContext->sctpContextLock = INVALID_MUTEX_VALUE;
    }

    DLOGI("Destroyed SCTP context");

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS initSctpAddrConn(PSctpSession pSctpSession, struct sockaddr_conn* sconn)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    sconn->sconn_family = AF_CONN;
    putInt16((PINT16) &sconn->sconn_port, SCTP_ASSOCIATION_DEFAULT_PORT);
    sconn->sconn_addr = pSctpSession;

    LEAVES();
    return retStatus;
}

STATUS configureSctpSocket(struct socket* socket)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    struct linger linger_opt;
    struct sctp_event event;
    struct sctp_assoc_value streamReset;
    UINT32 i;
    UINT32 valueOn = 1;
    UINT16 event_types[] = {SCTP_ASSOC_CHANGE,          SCTP_PEER_ADDR_CHANGE,       SCTP_REMOTE_ERROR,      SCTP_SHUTDOWN_EVENT,
                            SCTP_ADAPTATION_INDICATION, SCTP_PARTIAL_DELIVERY_EVENT, SCTP_STREAM_RESET_EVENT};

    CHK(usrsctp_set_non_blocking(socket, 1) == 0, STATUS_SCTP_SESSION_SETUP_FAILED);

    // onSctpOutboundPacket must not be called after close
    linger_opt.l_onoff = 1;
    linger_opt.l_linger = 0;
    CHK(usrsctp_setsockopt(socket, SOL_SOCKET, SO_LINGER, &linger_opt, SIZEOF(linger_opt)) == 0, STATUS_SCTP_SESSION_SETUP_FAILED);

    // packets are generally sent as soon as possible and no unnecessary
    // delays are introduced, at the cost of more packets in the network.
    CHK(usrsctp_setsockopt(socket, IPPROTO_SCTP, SCTP_NODELAY, &valueOn, SIZEOF(valueOn)) == 0, STATUS_SCTP_SESSION_SETUP_FAILED);

    MEMSET(&event, 0, SIZEOF(event));
    event.se_assoc_id = SCTP_FUTURE_ASSOC;
    event.se_on = 1;
    for (i = 0; i < (UINT32) (SIZEOF(event_types) / SIZEOF(UINT16)); i++) {
        event.se_type = event_types[i];
        CHK(usrsctp_setsockopt(socket, IPPROTO_SCTP, SCTP_EVENT, &event, SIZEOF(struct sctp_event)) == 0, STATUS_SCTP_SESSION_SETUP_FAILED);
    }

    // A peer closes a data channel by resetting its outgoing stream (RFC 8831 section 6.7). Accept those requests.
    MEMSET(&streamReset, 0, SIZEOF(streamReset));
    streamReset.assoc_id = SCTP_FUTURE_ASSOC;
    streamReset.assoc_value = SCTP_ENABLE_RESET_STREAM_REQ;
    CHK(usrsctp_setsockopt(socket, IPPROTO_SCTP, SCTP_ENABLE_STREAM_RESET, &streamReset, SIZEOF(streamReset)) == 0, STATUS_SCTP_SESSION_SETUP_FAILED);

    struct sctp_initmsg initmsg;
    MEMSET(&initmsg, 0, SIZEOF(struct sctp_initmsg));
    initmsg.sinit_num_ostreams = SCTP_MAX_STREAMS;
    initmsg.sinit_max_instreams = SCTP_MAX_STREAMS;
    CHK(usrsctp_setsockopt(socket, IPPROTO_SCTP, SCTP_INITMSG, &initmsg, SIZEOF(struct sctp_initmsg)) == 0, STATUS_SCTP_SESSION_SETUP_FAILED);

    struct sctp_rtoinfo rtoinfo;
    MEMSET(&rtoinfo, 0, SIZEOF(struct sctp_rtoinfo));
    rtoinfo.srto_max = SCTP_RTO_MAX;
    CHK(usrsctp_setsockopt(socket, IPPROTO_SCTP, SCTP_RTOINFO, &rtoinfo, SIZEOF(rtoinfo)) == 0, STATUS_SCTP_SESSION_SETUP_FAILED);

CleanUp:
    LEAVES();
    return retStatus;
}

STATUS initSctpSession()
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    usrsctp_init_nothreads(0, &onSctpOutboundPacket, NULL);

    // Disable Explicit Congestion Notification
    usrsctp_sysctl_set_sctp_ecn_enable(0);

    CHK_STATUS(createSctpContext());

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

VOID deinitSctpSession()
{
    // need to block until usrsctp_finish or sctp thread could be calling free objects and cause segfault
    while (usrsctp_finish() != 0) {
        THREAD_SLEEP(DEFAULT_USRSCTP_TEARDOWN_POLLING_INTERVAL);
    }

    cleanupSctpContext();
}

STATUS createSctpSession(PSctpSessionCallbacks pSctpSessionCallbacks, TIMER_QUEUE_HANDLE timerQueueHandle, UINT32 maxPacketSize,
                         PSctpSession* ppSctpSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PSctpSession pSctpSession = NULL;
    struct sockaddr_conn localConn, remoteConn;
    struct sctp_paddrparams params;
    struct sctp_assocparams assocParams;
    INT32 connectStatus = 0;

    CHK(ppSctpSession != NULL && pSctpSessionCallbacks != NULL, STATUS_NULL_ARG);
    CHK(maxPacketSize > SCTP_COMMON_HEADER_LENGTH, STATUS_INVALID_ARG);

    pSctpSession = (PSctpSession) MEMCALLOC(1, SIZEOF(SctpSession));
    CHK(pSctpSession != NULL, STATUS_NOT_ENOUGH_MEMORY);

    MEMSET(&params, 0x00, SIZEOF(struct sctp_paddrparams));
    MEMSET(&localConn, 0x00, SIZEOF(struct sockaddr_conn));
    MEMSET(&remoteConn, 0x00, SIZEOF(struct sockaddr_conn));
    MEMSET(&assocParams, 0x00, SIZEOF(struct sctp_assocparams));

    ATOMIC_STORE(&pSctpSession->shutdownStatus, SCTP_SESSION_ACTIVE);
    pSctpSession->sctpSessionCallbacks = *pSctpSessionCallbacks;

    CHK_STATUS(initSctpAddrConn(pSctpSession, &localConn));
    CHK_STATUS(initSctpAddrConn(pSctpSession, &remoteConn));

    // call the timer callback now to reset the last tick time for this session while ensuring that other sessions'
    // queued timer tasks are correctly advanced
    sctpTimerCallback(0, GETTIME(), (UINT64) pSctpSession);

    CHK((pSctpSession->socket = usrsctp_socket(AF_CONN, SOCK_STREAM, IPPROTO_SCTP, onSctpInboundPacket, NULL, 0, pSctpSession)) != NULL,
        STATUS_SCTP_SESSION_SETUP_FAILED);
    usrsctp_register_address(pSctpSession);
    CHK_STATUS(configureSctpSocket(pSctpSession->socket));

    CHK(usrsctp_bind(pSctpSession->socket, (struct sockaddr*) &localConn, SIZEOF(localConn)) == 0, STATUS_SCTP_SESSION_SETUP_FAILED);

    connectStatus = usrsctp_connect(pSctpSession->socket, (struct sockaddr*) &remoteConn, SIZEOF(remoteConn));
    CHK(connectStatus >= 0 || errno == EINPROGRESS, STATUS_SCTP_SESSION_SETUP_FAILED);

    memcpy(&params.spp_address, &remoteConn, SIZEOF(remoteConn));
    params.spp_flags = SPP_PMTUD_DISABLE;
    // usrsctp adds the SCTP common header to the path MTU
    params.spp_pathmtu = maxPacketSize - SCTP_COMMON_HEADER_LENGTH;
    params.spp_pathmaxrxt = SCTP_MAX_PATH_RETRANSMITS;
    CHK(usrsctp_setsockopt(pSctpSession->socket, IPPROTO_SCTP, SCTP_PEER_ADDR_PARAMS, &params, SIZEOF(params)) == 0,
        STATUS_SCTP_SESSION_SETUP_FAILED);

    assocParams.sasoc_asocmaxrxt = SCTP_MAX_ASSOCIATION_RETRANSMITS;
    CHK(usrsctp_setsockopt(pSctpSession->socket, IPPROTO_SCTP, SCTP_ASSOCINFO, &assocParams, SIZEOF(assocParams)) == 0,
        STATUS_SCTP_SESSION_SETUP_FAILED);

    pSctpSession->timerQueueHandle = timerQueueHandle;
    CHK_STATUS(timerQueueAddTimer(pSctpSession->timerQueueHandle, SCTP_TIMER_START_DELAY, SCTP_TIMER_INTERVAL, sctpTimerCallback,
                                  (UINT64) pSctpSession, &pSctpSession->timerTaskId));

CleanUp:
    if (STATUS_FAILED(retStatus)) {
        freeSctpSession(&pSctpSession);
    }

    *ppSctpSession = pSctpSession;

    LEAVES();
    return retStatus;
}

STATUS freeSctpSession(PSctpSession* ppSctpSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PSctpSession pSctpSession;
    UINT64 shutdownTimeout;

    CHK(ppSctpSession != NULL, STATUS_NULL_ARG);

    pSctpSession = *ppSctpSession;

    CHK(pSctpSession != NULL, retStatus);

    // Cancel the periodic timer before shutting down the socket
    if (IS_VALID_TIMER_QUEUE_HANDLE(pSctpSession->timerQueueHandle)) {
        timerQueueCancelTimer(pSctpSession->timerQueueHandle, pSctpSession->timerTaskId, (UINT64) pSctpSession);
    }

    usrsctp_deregister_address(pSctpSession);
    /* handle issue mentioned here: https://github.com/sctplab/usrsctp/issues/147
     * the change in shutdownStatus will trigger onSctpOutboundPacket to return -1 */
    ATOMIC_STORE(&pSctpSession->shutdownStatus, SCTP_SESSION_SHUTDOWN_INITIATED);

    if (pSctpSession->socket != NULL) {
        usrsctp_set_ulpinfo(pSctpSession->socket, NULL);
        usrsctp_shutdown(pSctpSession->socket, SHUT_RDWR);
        usrsctp_close(pSctpSession->socket);
    }

    shutdownTimeout = GETTIME() + DEFAULT_SCTP_SHUTDOWN_TIMEOUT;
    while (ATOMIC_LOAD(&pSctpSession->shutdownStatus) != SCTP_SESSION_SHUTDOWN_COMPLETED && GETTIME() < shutdownTimeout) {
        THREAD_SLEEP(DEFAULT_USRSCTP_TEARDOWN_POLLING_INTERVAL);
    }

    SAFE_MEMFREE(*ppSctpSession);

    *ppSctpSession = NULL;

CleanUp:

    LEAVES();
    return retStatus;
}

// Send parameters for one message on a channel, from that channel's own ordering and reliability settings
VOID sctpSessionSetSendInfo(struct sctp_sendv_spa* pSpa, UINT32 streamId, BOOL isBinary, PRtcDataChannelInit pRtcDataChannelInit, BOOL forceOrdered)
{
    MEMSET(pSpa, 0x00, SIZEOF(struct sctp_sendv_spa));

    pSpa->sendv_flags |= SCTP_SEND_SNDINFO_VALID;
    pSpa->sendv_sndinfo.snd_sid = streamId;
    putInt32((PINT32) &pSpa->sendv_sndinfo.snd_ppid, isBinary ? SCTP_PPID_BINARY : SCTP_PPID_STRING);

    if (pRtcDataChannelInit == NULL) {
        return;
    }
    if (!pRtcDataChannelInit->ordered && !forceOrdered) {
        pSpa->sendv_sndinfo.snd_flags |= SCTP_UNORDERED;
    }
    // Same precedence as the DATA_CHANNEL_OPEN this channel announces; usrsctp ignores sendv_prinfo without PRINFO_VALID
    if (!NULLABLE_CHECK_EMPTY(pRtcDataChannelInit->maxRetransmits)) {
        pSpa->sendv_flags |= SCTP_SEND_PRINFO_VALID;
        pSpa->sendv_prinfo.pr_policy = SCTP_PR_SCTP_RTX;
        pSpa->sendv_prinfo.pr_value = pRtcDataChannelInit->maxRetransmits.value;
    } else if (!NULLABLE_CHECK_EMPTY(pRtcDataChannelInit->maxPacketLifeTime)) {
        pSpa->sendv_flags |= SCTP_SEND_PRINFO_VALID;
        pSpa->sendv_prinfo.pr_policy = SCTP_PR_SCTP_TTL;
        pSpa->sendv_prinfo.pr_value = pRtcDataChannelInit->maxPacketLifeTime.value;
    }
}

STATUS sctpSessionWriteMessage(PSctpSession pSctpSession, UINT32 streamId, BOOL isBinary, PBYTE pMessage, UINT32 pMessageLen,
                               PRtcDataChannelInit pRtcDataChannelInit, BOOL forceOrdered)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    struct sctp_sendv_spa spa;

    CHK(pSctpSession != NULL && pMessage != NULL, STATUS_NULL_ARG);

    sctpSessionSetSendInfo(&spa, streamId, isBinary, pRtcDataChannelInit, forceOrdered);
    CHK(usrsctp_sendv(pSctpSession->socket, pMessage, pMessageLen, NULL, 0, &spa, SIZEOF(spa), SCTP_SENDV_SPA, 0) > 0, STATUS_SCTP_SENDV_FAILED);

CleanUp:
    LEAVES();
    return retStatus;
}

// https://tools.ietf.org/html/draft-ietf-rtcweb-data-protocol-09#section-5.1
//      0                   1                   2                   3
//      0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
//     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
//     |  Message Type |  Channel Type |            Priority           |
//     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
//     |                    Reliability Parameter                      |
//     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
//     |         Label Length          |       Protocol Length         |
//     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
//     \                                                               /
//     |                             Label                             |
//     /                                                               /
//     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
//     \                                                               /
//     |                            Protocol                           |
//     /                                                               /
//     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
STATUS sctpSessionWriteDcep(PSctpSession pSctpSession, UINT32 streamId, PCHAR pChannelName, UINT32 pChannelNameLen,
                            PRtcDataChannelInit pRtcDataChannelInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pSctpSession != NULL && pChannelName != NULL, STATUS_NULL_ARG);

    MEMSET(&pSctpSession->spa, 0x00, SIZEOF(struct sctp_sendv_spa));
    MEMSET(pSctpSession->packet, 0x00, SIZEOF(pSctpSession->packet));
    pSctpSession->packetSize = SCTP_DCEP_HEADER_LENGTH + pChannelNameLen;
    /* Setting the fields of DATA_CHANNEL_OPEN message */

    pSctpSession->packet[0] = DCEP_DATA_CHANNEL_OPEN; // message type

    // Set Channel type based on supplied parameters
    pSctpSession->packet[1] = DCEP_DATA_CHANNEL_RELIABLE_ORDERED;

    //   Set channel type and reliability parameters based on input
    //   SCTP allows fine tuning the channel robustness:
    //      1. Ordering: The data packets can be sent out in an ordered/unordered fashion
    //      2. Reliability: This determines how the retransmission of packets is handled.
    //   There are 2 parameters that can be fine tuned to achieve this:
    //      a. Number of retransmits
    //      b. Packet lifetime
    //   Default values for the parameters is 0. This falls back to reliable channel

    if (!pRtcDataChannelInit->ordered) {
        pSctpSession->packet[1] |= DCEP_DATA_CHANNEL_RELIABLE_UNORDERED;
    }
    if (pRtcDataChannelInit->maxRetransmits.value >= 0 && pRtcDataChannelInit->maxRetransmits.isNull == FALSE) {
        pSctpSession->packet[1] |= DCEP_DATA_CHANNEL_REXMIT;
        putUnalignedInt32BigEndian(pSctpSession->packet + SIZEOF(UINT32), pRtcDataChannelInit->maxRetransmits.value);
    } else if (pRtcDataChannelInit->maxPacketLifeTime.value >= 0 && pRtcDataChannelInit->maxPacketLifeTime.isNull == FALSE) {
        pSctpSession->packet[1] |= DCEP_DATA_CHANNEL_TIMED;
        putUnalignedInt32BigEndian(pSctpSession->packet + SIZEOF(UINT32), pRtcDataChannelInit->maxPacketLifeTime.value);
    }

    putUnalignedInt16BigEndian(pSctpSession->packet + SCTP_DCEP_LABEL_LEN_OFFSET, pChannelNameLen);
    MEMCPY(pSctpSession->packet + SCTP_DCEP_LABEL_OFFSET, pChannelName, pChannelNameLen);
    pSctpSession->spa.sendv_flags |= SCTP_SEND_SNDINFO_VALID;
    pSctpSession->spa.sendv_sndinfo.snd_sid = streamId;

    putInt32((PINT32) &pSctpSession->spa.sendv_sndinfo.snd_ppid, SCTP_PPID_DCEP);
    CHK(usrsctp_sendv(pSctpSession->socket, pSctpSession->packet, pSctpSession->packetSize, NULL, 0, &pSctpSession->spa, SIZEOF(pSctpSession->spa),
                      SCTP_SENDV_SPA, 0) > 0,
        STATUS_SCTP_SENDV_FAILED);
CleanUp:

    LEAVES();
    return retStatus;
}

INT32 onSctpOutboundPacket(PVOID addr, PVOID data, ULONG length, UINT8 tos, UINT8 set_df)
{
    UNUSED_PARAM(tos);
    UNUSED_PARAM(set_df);

    PSctpSession pSctpSession = (PSctpSession) addr;

    if (pSctpSession == NULL || ATOMIC_LOAD(&pSctpSession->shutdownStatus) == SCTP_SESSION_SHUTDOWN_INITIATED ||
        pSctpSession->sctpSessionCallbacks.outboundPacketFunc == NULL) {
        if (pSctpSession != NULL) {
            ATOMIC_STORE(&pSctpSession->shutdownStatus, SCTP_SESSION_SHUTDOWN_COMPLETED);
        }
        return -1;
    }

    pSctpSession->sctpSessionCallbacks.outboundPacketFunc(pSctpSession->sctpSessionCallbacks.customData, data, length);

    return 0;
}

STATUS putSctpPacket(PSctpSession pSctpSession, PBYTE buf, UINT32 bufLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    usrsctp_conninput(pSctpSession, buf, bufLen, 0);

    // Reset our side of the streams the peer reset in that packet, after usrsctp_conninput returns: usrsctp is still
    // handling the peer's request when it notifies us.
    if (pSctpSession->hasPendingStreamResets) {
        CHK_STATUS(sctpSessionResetPendingStreams(pSctpSession));
    }

CleanUp:
    LEAVES();
    return retStatus;
}

STATUS sctpTimerCallback(UINT32 timerID, UINT64 currentTime, UINT64 customData)
{
    UNUSED_PARAM(timerID);
    STATUS retStatus = STATUS_SUCCESS;
    PSctpSession pSctpSession = (PSctpSession) customData;
    UINT64 elapsedMs = 0;
    BOOL locked = FALSE;
    PSctpContext pSctpContext = acquireSctpContext();
    CHK_WARN(ATOMIC_LOAD_BOOL(&pSctpContext->isSctpInitialized), STATUS_NULL_ARG, "SCTP context not initialized, cannot run timer callback");

    CHK(pSctpSession != NULL, STATUS_NULL_ARG);
    CHK(ATOMIC_LOAD(&pSctpSession->shutdownStatus) == SCTP_SESSION_ACTIVE, retStatus);
    MUTEX_LOCK(pSctpContext->sctpContextLock);
    locked = TRUE;

    // The clock is shared by all sessions, but each session has its own timer queue, which reads currentTime before this lock is
    // taken. It can be older than the last tick, and the unsigned difference would then wrap and stop all pending SCTP timers.
    if (currentTime > pSctpContext->lastTickTime) {
        elapsedMs = (currentTime - pSctpContext->lastTickTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
    }
    pSctpContext->lastTickTime = currentTime;
    usrsctp_handle_timers((UINT32) elapsedMs);

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pSctpContext->sctpContextLock);
    }
    releaseSctpContext(pSctpContext);
    CHK_LOG_ERR(retStatus);

    return retStatus;
}

// Ordering and reliability of a remote channel, from its DATA_CHANNEL_OPEN (RFC 8832 section 5.1)
VOID dcepParseChannelParameters(PBYTE data, PRtcDataChannelInit pRtcDataChannelInit)
{
    BYTE channelType = data[1];
    UINT32 reliabilityParameter = (UINT32) getUnalignedInt32BigEndian((PINT32) (data + SIZEOF(UINT32)));
    UINT16 value = (UINT16) MIN(reliabilityParameter, (UINT32) MAX_UINT16);

    MEMSET(pRtcDataChannelInit, 0x00, SIZEOF(RtcDataChannelInit));
    pRtcDataChannelInit->ordered = (channelType & DCEP_DATA_CHANNEL_RELIABLE_UNORDERED) == 0;
    NULLABLE_SET_EMPTY(pRtcDataChannelInit->maxRetransmits);
    NULLABLE_SET_EMPTY(pRtcDataChannelInit->maxPacketLifeTime);
    NULLABLE_SET_EMPTY(pRtcDataChannelInit->id);
    if ((channelType & DCEP_DATA_CHANNEL_REXMIT) != 0) {
        NULLABLE_SET_VALUE(pRtcDataChannelInit->maxRetransmits, value);
    } else if ((channelType & DCEP_DATA_CHANNEL_TIMED) != 0) {
        NULLABLE_SET_VALUE(pRtcDataChannelInit->maxPacketLifeTime, value);
    }
}

STATUS handleDcepPacket(PSctpSession pSctpSession, UINT32 streamId, PBYTE data, SIZE_T length)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT16 labelLength = 0;
    UINT16 protocolLength = 0;
    struct sctp_sendv_spa ackSpa;
    BYTE ackPacket = DCEP_DATA_CHANNEL_ACK;
    RtcDataChannelInit rtcDataChannelInit;

    CHK(pSctpSession != NULL && pSctpSession->socket != NULL && data != NULL, STATUS_NULL_ARG);

    // The peer acknowledged a channel we opened in-band: it may now send unordered
    if (length >= 1 && data[0] == DCEP_DATA_CHANNEL_ACK) {
        if (pSctpSession->sctpSessionCallbacks.dataChannelAckFunc != NULL) {
            pSctpSession->sctpSessionCallbacks.dataChannelAckFunc(pSctpSession->sctpSessionCallbacks.customData, streamId);
        }
        CHK(FALSE, STATUS_SUCCESS);
    }

    // Assert that is DCEP of type DataChannelOpen
    CHK(length > SCTP_DCEP_HEADER_LENGTH && data[0] == DCEP_DATA_CHANNEL_OPEN, STATUS_SUCCESS);

    MEMCPY(&labelLength, data + 8, SIZEOF(UINT16));
    MEMCPY(&protocolLength, data + 10, SIZEOF(UINT16));
    putInt16((PINT16) &labelLength, labelLength);
    putInt16((PINT16) &protocolLength, protocolLength);

    CHK((labelLength + protocolLength + SCTP_DCEP_HEADER_LENGTH) <= length, STATUS_SCTP_INVALID_DCEP_PACKET);

    CHK(SCTP_MAX_ALLOWABLE_PACKET_LENGTH >= length, STATUS_SCTP_INVALID_DCEP_PACKET);

    // Take the channel first: one the receiver cannot open (its stream id is in use, say) MUST NOT be
    // acknowledged, RFC 8832 section 6
    dcepParseChannelParameters(data, &rtcDataChannelInit);
    CHK_STATUS(pSctpSession->sctpSessionCallbacks.dataChannelOpenFunc(pSctpSession->sctpSessionCallbacks.customData, streamId,
                                                                      data + SCTP_DCEP_HEADER_LENGTH, labelLength, &rtcDataChannelInit));

    // Send DATA_CHANNEL_ACK (RFC 8832 Section 5.2) back on the same stream
    // https://datatracker.ietf.org/doc/html/rfc8832#name-data_channel_ack-message
    //   0                   1                   2                   3
    //   0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
    //  +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
    //  |  Message Type |
    //  +-+-+-+-+-+-+-+-+
    MEMSET(&ackSpa, 0x00, SIZEOF(struct sctp_sendv_spa));
    ackSpa.sendv_flags |= SCTP_SEND_SNDINFO_VALID;
    ackSpa.sendv_sndinfo.snd_sid = streamId;
    putInt32((PINT32) &ackSpa.sendv_sndinfo.snd_ppid, SCTP_PPID_DCEP);

    DLOGD("Sending DATA_CHANNEL_ACK back to same stream (%u)", streamId);
    CHK(usrsctp_sendv(pSctpSession->socket, &ackPacket, 1, NULL, 0, &ackSpa, SIZEOF(ackSpa), SCTP_SENDV_SPA, 0) > 0, STATUS_SCTP_SENDV_FAILED);

CleanUp:

    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

INT32 onSctpInboundPacket(struct socket* sock, union sctp_sockstore addr, PVOID data, ULONG length, struct sctp_rcvinfo rcv, INT32 flags,
                          PVOID ulp_info)
{
    UNUSED_PARAM(sock);
    UNUSED_PARAM(addr);
    STATUS retStatus = STATUS_SUCCESS;
    PSctpSession pSctpSession = (PSctpSession) ulp_info;
    BOOL isBinary = FALSE;

    // A notification carries no PPID
    if ((flags & MSG_NOTIFICATION) != 0) {
        sctpSessionHandleNotification(pSctpSession, (union sctp_notification*) data, length);
        CHK(FALSE, retStatus);
    }

    rcv.rcv_ppid = ntohl(rcv.rcv_ppid);
    switch (rcv.rcv_ppid) {
        case SCTP_PPID_DCEP:
            CHK_STATUS(handleDcepPacket(pSctpSession, rcv.rcv_sid, data, length));
            break;
        case SCTP_PPID_BINARY:
        case SCTP_PPID_BINARY_EMPTY:
            isBinary = TRUE;
            // fallthrough
        case SCTP_PPID_STRING:
        case SCTP_PPID_STRING_EMPTY:
            pSctpSession->sctpSessionCallbacks.dataChannelMessageFunc(pSctpSession->sctpSessionCallbacks.customData, rcv.rcv_sid, isBinary, data,
                                                                      length);
            break;
        default:
            DLOGI("Unhandled PPID on incoming SCTP message %d", rcv.rcv_ppid);
            break;
    }

CleanUp:

    /*
     * IMPORTANT!!! The allocation is done in the sctp library using default allocator
     * so we need to use the default free API.
     */
    if (data != NULL) {
        free(data);
    }
    if (STATUS_FAILED(retStatus)) {
        return -1;
    }
    return 1;
}

VOID sctpSessionHandleNotification(PSctpSession pSctpSession, union sctp_notification* pNotification, ULONG length)
{
    struct sctp_stream_reset_event* pEvent;
    UINT32 i, count;
    UINT16 streamId;
    SctpSessionDataChannelCloseFunc closeFunc = pSctpSession->sctpSessionCallbacks.dataChannelCloseFunc;

    if (length < SIZEOF(struct sctp_stream_reset_event) || pNotification->sn_header.sn_type != SCTP_STREAM_RESET_EVENT) {
        return;
    }
    pEvent = &pNotification->sn_strreset_event;
    // Only the peer's reset of its outgoing streams closes channels. Our own reset completing is no event here.
    if ((pEvent->strreset_flags & SCTP_STREAM_RESET_INCOMING_SSN) == 0 ||
        (pEvent->strreset_flags & (SCTP_STREAM_RESET_DENIED | SCTP_STREAM_RESET_FAILED)) != 0 || closeFunc == NULL ||
        pEvent->strreset_length < SIZEOF(struct sctp_stream_reset_event)) {
        return;
    }
    count = (UINT32) ((MIN(pEvent->strreset_length, length) - SIZEOF(struct sctp_stream_reset_event)) / SIZEOF(UINT16));
    for (i = 0; i < count; i++) {
        streamId = pEvent->strreset_stream_list[i];
        // Reply with our reset only for an open channel. A stream we already reset ends the exchange.
        if (streamId < SCTP_MAX_STREAMS && closeFunc(pSctpSession->sctpSessionCallbacks.customData, streamId)) {
            pSctpSession->pendingStreamResets[streamId / 8] |= (BYTE) (1 << (streamId % 8));
            pSctpSession->hasPendingStreamResets = TRUE;
        }
    }
}

STATUS sctpSessionResetPendingStreams(PSctpSession pSctpSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PUINT16 pStreamIds = NULL;
    UINT32 i, count = 0;

    CHK(NULL != (pStreamIds = (PUINT16) MEMALLOC(SCTP_MAX_STREAMS * SIZEOF(UINT16))), STATUS_NOT_ENOUGH_MEMORY);
    for (i = 0; i < SCTP_MAX_STREAMS; i++) {
        if ((pSctpSession->pendingStreamResets[i / 8] & (1 << (i % 8))) != 0) {
            pStreamIds[count++] = (UINT16) i;
        }
    }
    // usrsctp queues the request while another one is outstanding. It fails only when the association can no longer
    // reset streams, so a retry would fail again. sctpSessionResetStreams logs the failure.
    if (count > 0) {
        sctpSessionResetStreams(pSctpSession, pStreamIds, count);
    }
    MEMSET(pSctpSession->pendingStreamResets, 0, SIZEOF(pSctpSession->pendingStreamResets));
    pSctpSession->hasPendingStreamResets = FALSE;

CleanUp:
    SAFE_MEMFREE(pStreamIds);
    LEAVES();
    return retStatus;
}

STATUS sctpSessionResetStreams(PSctpSession pSctpSession, PUINT16 pStreamIds, UINT32 count)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    struct sctp_reset_streams* pReset = NULL;
    UINT32 size;
    INT32 errorNum;

    CHK(pSctpSession != NULL && pStreamIds != NULL, STATUS_NULL_ARG);
    // Zero streams in a reset request means all streams
    CHK(count > 0 && count <= SCTP_MAX_STREAMS, STATUS_INVALID_ARG);

    size = SIZEOF(struct sctp_reset_streams) + count * SIZEOF(UINT16);
    CHK(NULL != (pReset = (struct sctp_reset_streams*) MEMCALLOC(1, size)), STATUS_NOT_ENOUGH_MEMORY);
    pReset->srs_flags = SCTP_STREAM_RESET_OUTGOING;
    pReset->srs_number_streams = (UINT16) count;
    MEMCPY(pReset->srs_stream_list, pStreamIds, count * SIZEOF(UINT16));
    if (usrsctp_setsockopt(pSctpSession->socket, IPPROTO_SCTP, SCTP_RESET_STREAMS, pReset, (socklen_t) size) != 0) {
        errorNum = errno;
        DLOGW("Resetting %" PRIu32 " outgoing SCTP streams failed with errno %d", count, errorNum);
        CHK(FALSE, STATUS_SCTP_STREAM_RESET_FAILED);
    }

CleanUp:
    SAFE_MEMFREE(pReset);
    LEAVES();
    return retStatus;
}
