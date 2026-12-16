#define LOG_CLASS "PeerConnection"

#include "../Include_i.h"

static volatile ATOMIC_BOOL gKvsWebRtcInitialized = (SIZE_T) FALSE;

// Function to get access to the Singleton instance
PWebRtcClientContext getWebRtcClientInstance()
{
    ENTERS();
    static WebRtcClientContext w = {.pStunIpAddrCtx = NULL, .stunCtxlock = INVALID_MUTEX_VALUE, .contextRefCnt = 0, .isContextInitialized = FALSE};
    ATOMIC_INCREMENT(&w.contextRefCnt);
    LEAVES();
    return &w;
}

VOID releaseHoldOnInstance(PWebRtcClientContext pWebRtcClientContext)
{
    ENTERS();
    ATOMIC_DECREMENT(&pWebRtcClientContext->contextRefCnt);
    LEAVES();
}

STATUS createWebRtcClientInstance()
{
    ENTERS();
    PWebRtcClientContext pWebRtcClientContext = getWebRtcClientInstance();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    CHK_WARN(!ATOMIC_LOAD_BOOL(&pWebRtcClientContext->isContextInitialized), retStatus, "WebRtc client context already initialized, nothing to do");
    CHK_ERR(!IS_VALID_MUTEX_VALUE(pWebRtcClientContext->stunCtxlock), retStatus, "Mutex seems to have been created already");

    pWebRtcClientContext->stunCtxlock = MUTEX_CREATE(TRUE);
    CHK_ERR(IS_VALID_MUTEX_VALUE(pWebRtcClientContext->stunCtxlock), STATUS_NULL_ARG, "Mutex creation failed");
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    locked = TRUE;
    CHK_WARN(pWebRtcClientContext->pStunIpAddrCtx == NULL, STATUS_INVALID_OPERATION, "STUN object already allocated");
    pWebRtcClientContext->pStunIpAddrCtx = (PStunIpAddrContext) MEMCALLOC(1, SIZEOF(StunIpAddrContext));
    CHK_ERR(pWebRtcClientContext->pStunIpAddrCtx != NULL, STATUS_NULL_ARG, "Memory allocation for WebRtc client object failed");
    pWebRtcClientContext->pStunIpAddrCtx->expirationDuration = 2 * HUNDREDS_OF_NANOS_IN_AN_HOUR;
    ATOMIC_STORE_BOOL(&pWebRtcClientContext->isContextInitialized, TRUE);
    DLOGI("Initialized WebRTC Client instance");
CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
    }
    releaseHoldOnInstance(pWebRtcClientContext);
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS allocateSrtp(PKvsPeerConnection pKvsPeerConnection)
{
    ENTERS();
    DtlsKeyingMaterial dtlsKeyingMaterial;
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    MEMSET(&dtlsKeyingMaterial, 0, SIZEOF(DtlsKeyingMaterial));

    CHK(pKvsPeerConnection != NULL, STATUS_SUCCESS);
    CHK_STATUS(dtlsSessionVerifyRemoteCertificateFingerprint(pKvsPeerConnection->pDtlsSession, pKvsPeerConnection->remoteCertificateFingerprint));
    CHK_STATUS(dtlsSessionPopulateKeyingMaterial(pKvsPeerConnection->pDtlsSession, &dtlsKeyingMaterial));

    MUTEX_LOCK(pKvsPeerConnection->pSrtpSessionLock);
    locked = TRUE;

    CHK_STATUS(
        initSrtpSession(ATOMIC_LOAD_BOOL(&pKvsPeerConnection->dtlsIsServer) ? dtlsKeyingMaterial.clientWriteKey : dtlsKeyingMaterial.serverWriteKey,
                        ATOMIC_LOAD_BOOL(&pKvsPeerConnection->dtlsIsServer) ? dtlsKeyingMaterial.serverWriteKey : dtlsKeyingMaterial.clientWriteKey,
                        dtlsKeyingMaterial.srtpProfile, &(pKvsPeerConnection->pSrtpSession)));

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->pSrtpSessionLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

#ifdef ENABLE_DATA_CHANNEL
STATUS allocateSctpSortDataChannelsDataCallback(UINT64 customData, PHashEntry pHashEntry)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PAllocateSctpSortDataChannelsData data = (PAllocateSctpSortDataChannelsData) customData;
    PKvsDataChannel pKvsDataChannel = (PKvsDataChannel) pHashEntry->value;
    BOOL exists = FALSE;

    CHK(customData != 0, STATUS_NULL_ARG);

    // Two passes over the creation-ordered table: negotiated channels first, keyed by the id the application
    // chose, then in-band channels on the even/odd ids of our DTLS role, skipping any id a negotiated channel took.
    if (data->negotiatedPass) {
        CHK(pKvsDataChannel->rtcDataChannelInit.negotiated, STATUS_SUCCESS);
        pKvsDataChannel->channelId = pKvsDataChannel->rtcDataChannelInit.id.value;
        CHK_STATUS(hashTableContains(data->pKvsPeerConnection->pDataChannels, pKvsDataChannel->channelId, &exists));
        CHK(!exists, STATUS_INVALID_ARG);
    } else {
        CHK(!pKvsDataChannel->rtcDataChannelInit.negotiated, STATUS_SUCCESS);
        do {
            CHK_STATUS(hashTableContains(data->pKvsPeerConnection->pDataChannels, data->currentDataChannelId, &exists));
            if (exists) {
                data->currentDataChannelId += 2;
            }
        } while (exists);
        pKvsDataChannel->channelId = data->currentDataChannelId;
        data->currentDataChannelId += 2;
    }
    pKvsDataChannel->dataChannel.id = pKvsDataChannel->channelId;
    pKvsDataChannel->rtcDataChannelDiagnostics.dataChannelIdentifier = pKvsDataChannel->channelId;
    CHK_STATUS(hashTablePut(data->pKvsPeerConnection->pDataChannels, pKvsDataChannel->channelId, (UINT64) pKvsDataChannel));

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

typedef struct {
    PKvsDataChannel* pChannels;
    UINT32 count;
    UINT32 capacity;
} AllocateSctpChannelList;

static STATUS allocateSctpCollectDataChannelCallback(UINT64 customData, PHashEntry pHashEntry)
{
    AllocateSctpChannelList* pList = (AllocateSctpChannelList*) customData;

    if (pList->count < pList->capacity) {
        pList->pChannels[pList->count++] = (PKvsDataChannel) pHashEntry->value;
    }
    return STATUS_SUCCESS;
}

// Announce (DCEP, in-band channels only) and open one channel. Runs without dataChannelsLock: it writes to
// the SCTP association and calls the application's onOpen, which may call back into the peer connection.
static STATUS allocateSctpOpenDataChannel(PKvsPeerConnection pKvsPeerConnection, PKvsDataChannel pKvsDataChannel)
{
    STATUS retStatus = STATUS_SUCCESS;
    BOOL fire = FALSE;
    RtcOnOpen onOpen = NULL;
    UINT64 onOpenCustomData = 0;

    // Negotiated channels are opened by the application on both sides; only in-band channels announce themselves
    if (!pKvsDataChannel->rtcDataChannelInit.negotiated) {
        ATOMIC_STORE_BOOL(&pKvsDataChannel->awaitingDcepAck, TRUE);
        CHK_STATUS(sctpSessionWriteDcep(pKvsPeerConnection->pSctpSession, pKvsDataChannel->channelId, pKvsDataChannel->dataChannel.name,
                                        STRLEN(pKvsDataChannel->dataChannel.name), &pKvsDataChannel->rtcDataChannelInit));
    }

    MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
    pKvsDataChannel->rtcDataChannelDiagnostics.state = RTC_DATA_CHANNEL_STATE_OPEN;
    fire = pKvsDataChannel->onOpen != NULL && !pKvsDataChannel->openFired;
    if (fire) {
        pKvsDataChannel->openFired = TRUE;
        onOpen = pKvsDataChannel->onOpen;
        onOpenCustomData = pKvsDataChannel->onOpenCustomData;
    }
    MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);

    if (fire) {
        onOpen(onOpenCustomData, &pKvsDataChannel->dataChannel);
    }

CleanUp:
    if (STATUS_FAILED(retStatus)) {
        // The peer never heard of the channel: it is closed rather than left connecting, and onOpen never fires
        DLOGE("Failed to open data channel \"%s\" on stream %" PRIu32 " with 0x%08" PRIx32 "; it is closed", pKvsDataChannel->dataChannel.name,
              pKvsDataChannel->channelId, retStatus);
        ATOMIC_STORE_BOOL(&pKvsDataChannel->awaitingDcepAck, FALSE);
        MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
        pKvsDataChannel->rtcDataChannelDiagnostics.state = RTC_DATA_CHANNEL_STATE_CLOSED;
        MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
    }
    return retStatus;
}

STATUS allocateSctp(PKvsPeerConnection pKvsPeerConnection)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    SctpSessionCallbacks sctpSessionCallbacks;
    AllocateSctpSortDataChannelsData data;

    BOOL locked = FALSE;
    PHashTable pKeyed = NULL;
    AllocateSctpChannelList list;
    UINT32 i, maxRecordPayloadSize, maxSctpPacketSize;

    MEMSET(&list, 0x00, SIZEOF(list));

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);
    data.unkeyedDataChannels = NULL;

    // The receiver passes each DTLS record to SCTP as one packet, so each SCTP packet must fit in one record
    CHK_STATUS(dtlsSessionGetMaxRecordPayloadSize(pKvsPeerConnection->pDtlsSession, &maxRecordPayloadSize));
    maxSctpPacketSize = MIN(DEFAULT_MTU_SIZE_BYTES, maxRecordPayloadSize);
    DLOGD("Sending SCTP packets of up to %u bytes", maxSctpPacketSize);

    MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
    locked = TRUE;

    // Re-key the DataChannel hashmap by stream id: negotiated channels keep the id the application chose,
    // in-band channels get the even (DTLS client) or odd (DTLS server) ids, RFC 8832 section 6.
    data.currentDataChannelId = ATOMIC_LOAD_BOOL(&pKvsPeerConnection->dtlsIsServer) ? 1 : 0;
    data.pKvsPeerConnection = pKvsPeerConnection;
    data.unkeyedDataChannels = pKvsPeerConnection->pDataChannels;
    CHK_STATUS(hashTableCreateWithParams(CODEC_HASH_TABLE_BUCKET_COUNT, CODEC_HASH_TABLE_BUCKET_LENGTH, &pKeyed));
    pKvsPeerConnection->pDataChannels = pKeyed;
    data.negotiatedPass = TRUE;
    CHK_STATUS(hashTableIterateEntries(data.unkeyedDataChannels, (UINT64) &data, allocateSctpSortDataChannelsDataCallback));
    data.negotiatedPass = FALSE;
    CHK_STATUS(hashTableIterateEntries(data.unkeyedDataChannels, (UINT64) &data, allocateSctpSortDataChannelsDataCallback));

    // Free unkeyed DataChannels (the channels themselves now live in the keyed table)
    CHK_LOG_ERR(hashTableClear(data.unkeyedDataChannels));
    CHK_LOG_ERR(hashTableFree(data.unkeyedDataChannels));
    data.unkeyedDataChannels = NULL;

    // Create the SCTP Session
    sctpSessionCallbacks.outboundPacketFunc = onSctpSessionOutboundPacket;
    sctpSessionCallbacks.dataChannelMessageFunc = onSctpSessionDataChannelMessage;
    sctpSessionCallbacks.dataChannelOpenFunc = onSctpSessionDataChannelOpen;
    sctpSessionCallbacks.dataChannelAckFunc = onSctpSessionDataChannelAck;
    sctpSessionCallbacks.customData = (UINT64) pKvsPeerConnection;
    CHK_STATUS(
        createSctpSession(&sctpSessionCallbacks, pKvsPeerConnection->timerQueueHandle, maxSctpPacketSize, &(pKvsPeerConnection->pSctpSession)));

    // Snapshot the channels to open; they are announced and opened once the lock is released (channels are
    // only freed with the peer connection, so the pointers stay valid)
    CHK_STATUS(hashTableGetCount(pKvsPeerConnection->pDataChannels, &list.capacity));
    if (list.capacity > 0) {
        CHK((list.pChannels = (PKvsDataChannel*) MEMCALLOC(list.capacity, SIZEOF(PKvsDataChannel))) != NULL, STATUS_NOT_ENOUGH_MEMORY);
        CHK_STATUS(hashTableIterateEntries(pKvsPeerConnection->pDataChannels, (UINT64) &list, allocateSctpCollectDataChannelCallback));
    }
    MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
    locked = FALSE;

    // A channel that fails to open is closed and the others still open; the association itself is up
    for (i = 0; i < list.count; i++) {
        allocateSctpOpenDataChannel(pKvsPeerConnection, list.pChannels[i]);
    }

CleanUp:
    SAFE_MEMFREE(list.pChannels);
    // Re-keying failed half way: every channel is still in the unkeyed table, which goes back so
    // freePeerConnection frees each channel once
    if (data.unkeyedDataChannels != NULL && pKvsPeerConnection != NULL) {
        if (pKeyed != NULL) {
            hashTableFree(pKeyed);
        }
        pKvsPeerConnection->pDataChannels = data.unkeyedDataChannels;
    }
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}
#endif

VOID onInboundPacket(UINT64 customData, PBYTE buff, UINT32 buffLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
    BOOL isDtlsConnected = FALSE;
    INT32 signedBuffLen = buffLen;

    CHK(signedBuffLen > 2 && pKvsPeerConnection != NULL, STATUS_SUCCESS);

    /*
     demux each packet off of its first byte
     https://tools.ietf.org/html/rfc5764#section-5.1.2
                  +----------------+
                  | 127 < B < 192 -+--> forward to RTP
                  |                |
      packet -->  |  19 < B < 64  -+--> forward to DTLS
                  |                |
                  |       B < 2   -+--> forward to STUN
                  +----------------+
    */
    if (buff[0] > 19 && buff[0] < 64) {
        // SPED acknowledges DTLS packets, embedded or not. Before processing, which decrypts in place.
        if (pKvsPeerConnection->spedEnabled) {
            CHK_LOG_ERR(dtlsInStunOnDtlsPacket(pKvsPeerConnection->pIceAgent->pDtlsInStun, buff, buffLen));
        }
        dtlsSessionProcessPacket(pKvsPeerConnection->pDtlsSession, buff, &signedBuffLen);

        CHK_STATUS(dtlsSessionIsInitFinished(pKvsPeerConnection->pDtlsSession, &isDtlsConnected));
        if (isDtlsConnected) {
            // Application data means the peer is done with the handshake too
            if (pKvsPeerConnection->spedEnabled && signedBuffLen > 0) {
                CHK_LOG_ERR(dtlsInStunOnApplicationData(pKvsPeerConnection->pIceAgent->pDtlsInStun));
            }
            if (pKvsPeerConnection->pSrtpSession == NULL) {
                CHK_STATUS(allocateSrtp(pKvsPeerConnection));
            }

#ifdef ENABLE_DATA_CHANNEL
            if (ATOMIC_LOAD_BOOL(&pKvsPeerConnection->sctpIsEnabled)) {
                if (pKvsPeerConnection->pSctpSession == NULL) {
                    CHK_STATUS(allocateSctp(pKvsPeerConnection));
                }

                if (signedBuffLen > 0) {
                    CHK_STATUS(putSctpPacket(pKvsPeerConnection->pSctpSession, buff, signedBuffLen));
                }
            }
#endif
            // A DTLS session started before ICE had a pair can not send yet: ICE READY sets CONNECTED then
            if (!ATOMIC_LOAD_BOOL(&pKvsPeerConnection->queueEarlyDtls)) {
                changePeerConnectionState(pKvsPeerConnection, RTC_PEER_CONNECTION_STATE_CONNECTED);
            }
        }

    } else if ((buff[0] > 127 && buff[0] < 192) && (pKvsPeerConnection->pSrtpSession != NULL)) {
        if (pKvsPeerConnection->spedEnabled) {
            CHK_LOG_ERR(dtlsInStunOnApplicationData(pKvsPeerConnection->pIceAgent->pDtlsInStun));
        }
        if (buff[1] >= 192 && buff[1] <= 223) {
            if (STATUS_FAILED(retStatus = decryptSrtcpPacket(pKvsPeerConnection->pSrtpSession, buff, &signedBuffLen))) {
                DLOGW("decryptSrtcpPacket failed with 0x%08x", retStatus);
                CHK(FALSE, STATUS_SUCCESS);
            }

            CHK_STATUS(onRtcpPacket(pKvsPeerConnection, buff, signedBuffLen));
        } else {
            CHK_STATUS(sendPacketToRtpReceiver(pKvsPeerConnection, buff, signedBuffLen));
        }
    }

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
}

STATUS sendPacketToRtpReceiver(PKvsPeerConnection pKvsPeerConnection, PBYTE pBuffer, UINT32 bufferLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    PKvsRtpTransceiver pTransceiver;
    UINT64 item, now;
    UINT32 ssrc;
    PRtpPacket pRtpPacket = NULL;
    PBYTE pPayload = NULL;
    BOOL ownedByJitterBuffer = FALSE, discarded = FALSE;
    UINT64 packetsReceived = 0, packetsFailedDecryption = 0, lastPacketReceivedTimestamp = 0, headerBytesReceived = 0, bytesReceived = 0,
           packetsDiscarded = 0;
    INT64 arrival, r_ts, transit, delta;

    CHK(pKvsPeerConnection != NULL && pBuffer != NULL, STATUS_NULL_ARG);
    CHK(bufferLen >= MIN_HEADER_LENGTH, STATUS_INVALID_ARG);

    ssrc = getInt32(*(PUINT32) (pBuffer + SSRC_OFFSET));

    CHK_STATUS(doubleListGetHeadNode(pKvsPeerConnection->pTransceivers, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &item));
        pTransceiver = (PKvsRtpTransceiver) item;

        if (pTransceiver->jitterBufferSsrc == ssrc) {
            packetsReceived++;
            if (STATUS_FAILED(retStatus = decryptSrtpPacket(pKvsPeerConnection->pSrtpSession, pBuffer, (PINT32) &bufferLen))) {
                DLOGW("decryptSrtpPacket failed with 0x%08x", retStatus);
                packetsFailedDecryption++;
                CHK(FALSE, STATUS_SUCCESS);
            }
            now = GETTIME();
            CHK(NULL != (pPayload = (PBYTE) MEMALLOC(bufferLen)), STATUS_NOT_ENOUGH_MEMORY);
            MEMCPY(pPayload, pBuffer, bufferLen);
            CHK_STATUS(createRtpPacketFromBytes(pPayload, bufferLen, &pRtpPacket));
            // pRtpPacket took ownership of pPayload. Set pPayload to NULL to
            // avoid possible double-free.
            pPayload = NULL;
            pRtpPacket->receivedTime = now;

            // https://tools.ietf.org/html/rfc3550#section-6.4.1
            // https://tools.ietf.org/html/rfc3550#appendix-A.8
            // interarrival jitter
            // arrival, the current time in the same units.
            // r_ts, the timestamp from   the incoming packet
            arrival = KVS_CONVERT_TIMESCALE(now, HUNDREDS_OF_NANOS_IN_A_SECOND, pTransceiver->pJitterBuffer->clockRate);
            r_ts = pRtpPacket->header.timestamp;
            transit = arrival - r_ts;
            delta = transit - pTransceiver->pJitterBuffer->transit;
            pTransceiver->pJitterBuffer->transit = transit;
            pTransceiver->pJitterBuffer->jitter += (1. / 16.) * ((DOUBLE) ABS(delta) - pTransceiver->pJitterBuffer->jitter);

            headerBytesReceived += RTP_HEADER_LEN(pRtpPacket);
            bytesReceived += pRtpPacket->rawPacketLength - RTP_HEADER_LEN(pRtpPacket);

            CHK_STATUS(jitterBufferPush(pTransceiver->pJitterBuffer, pRtpPacket, &discarded));
            if (discarded) {
                packetsDiscarded++;
            }
            lastPacketReceivedTimestamp = KVS_CONVERT_TIMESCALE(now, HUNDREDS_OF_NANOS_IN_A_SECOND, 1000);
            ownedByJitterBuffer = TRUE;
            CHK(FALSE, STATUS_SUCCESS);
        }
        pCurNode = pCurNode->pNext;
    }

    DLOGW("No transceiver to handle inbound ssrc %u", ssrc);

CleanUp:
    if (packetsReceived > 0) {
        MUTEX_LOCK(pTransceiver->statsLock);
        pTransceiver->inboundStats.received.packetsReceived += packetsReceived;
        pTransceiver->inboundStats.packetsFailedDecryption += packetsFailedDecryption;
        pTransceiver->inboundStats.lastPacketReceivedTimestamp = lastPacketReceivedTimestamp;
        pTransceiver->inboundStats.headerBytesReceived += headerBytesReceived;
        pTransceiver->inboundStats.bytesReceived += bytesReceived;
        pTransceiver->inboundStats.received.jitter = pTransceiver->pJitterBuffer->jitter / pTransceiver->pJitterBuffer->clockRate;
        pTransceiver->inboundStats.received.packetsDiscarded += packetsDiscarded;
        MUTEX_UNLOCK(pTransceiver->statsLock);
    }
    if (!ownedByJitterBuffer) {
        SAFE_MEMFREE(pPayload);
        freeRtpPacket(&pRtpPacket);
        CHK_LOG_ERR(retStatus);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS changePeerConnectionState(PKvsPeerConnection pKvsPeerConnection, RTC_PEER_CONNECTION_STATE newState)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;
    RtcOnConnectionStateChange onConnectionStateChange = NULL;
    UINT64 customData = 0;
    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pKvsPeerConnection->peerConnectionObjLock);
    locked = TRUE;
    switch (newState) {
        case RTC_PEER_CONNECTION_STATE_CONNECTING:
            if (pKvsPeerConnection->iceConnectingStartTime == 0) {
                pKvsPeerConnection->iceConnectingStartTime = GETTIME();
            }
            break;
        case RTC_PEER_CONNECTION_STATE_CONNECTED:
            if (pKvsPeerConnection->iceConnectingStartTime != 0) {
                PROFILE_WITH_START_TIME_OBJ(pKvsPeerConnection->iceConnectingStartTime,
                                            pKvsPeerConnection->peerConnectionDiagnostics.iceHolePunchingTime, "ICE Hole Punching Time");
                pKvsPeerConnection->iceConnectingStartTime = 0;
            }
            break;
        default:
            break;
    }

    /* new and closed state are terminal*/
    CHK(pKvsPeerConnection->connectionState != newState && pKvsPeerConnection->connectionState != RTC_PEER_CONNECTION_STATE_FAILED &&
            pKvsPeerConnection->connectionState != RTC_PEER_CONNECTION_STATE_CLOSED,
        retStatus);

    pKvsPeerConnection->connectionState = newState;
    onConnectionStateChange = pKvsPeerConnection->onConnectionStateChange;
    customData = pKvsPeerConnection->onConnectionStateChangeCustomData;
    MUTEX_UNLOCK(pKvsPeerConnection->peerConnectionObjLock);
    locked = FALSE;

    if (onConnectionStateChange != NULL) {
        onConnectionStateChange(customData, newState);
    }

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->peerConnectionObjLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS onFrameReadyFunc(UINT64 customData, UINT16 startIndex, UINT16 endIndex, UINT32 frameSize)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsRtpTransceiver pTransceiver = (PKvsRtpTransceiver) customData;
    PRtpPacket pPacket = NULL;
    Frame frame;
    UINT64 hashValue;
    UINT32 filledSize = 0, index;

    CHK(pTransceiver != NULL, STATUS_NULL_ARG);

    // TODO: handle multi-packet frames
    retStatus = hashTableGet(pTransceiver->pJitterBuffer->pPkgBufferHashTable, startIndex, &hashValue);
    pPacket = (PRtpPacket) hashValue;
    if (retStatus == STATUS_SUCCESS || retStatus == STATUS_HASH_KEY_NOT_PRESENT) {
        retStatus = STATUS_SUCCESS;
    } else {
        CHK(FALSE, retStatus);
    }
    CHK(pPacket != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pTransceiver->statsLock);
    // https://www.w3.org/TR/webrtc-stats/#dom-rtcinboundrtpstreamstats-jitterbufferdelay
    pTransceiver->inboundStats.jitterBufferDelay += (DOUBLE) (GETTIME() - pPacket->receivedTime) / HUNDREDS_OF_NANOS_IN_A_SECOND;
    index = pTransceiver->inboundStats.jitterBufferEmittedCount;
    pTransceiver->inboundStats.jitterBufferEmittedCount++;
    if (MEDIA_STREAM_TRACK_KIND_VIDEO == pTransceiver->transceiver.receiver.track.kind) {
        pTransceiver->inboundStats.framesReceived++;
    }
    MUTEX_UNLOCK(pTransceiver->statsLock);

    if (frameSize > pTransceiver->peerFrameBufferSize) {
        MEMFREE(pTransceiver->peerFrameBuffer);
        pTransceiver->peerFrameBufferSize = (UINT32) (frameSize * PEER_FRAME_BUFFER_SIZE_INCREMENT_FACTOR);
        pTransceiver->peerFrameBuffer = (PBYTE) MEMALLOC(pTransceiver->peerFrameBufferSize);
        CHK(pTransceiver->peerFrameBuffer != NULL, STATUS_NOT_ENOUGH_MEMORY);
    }

    CHK_STATUS(jitterBufferFillFrameData(pTransceiver->pJitterBuffer, pTransceiver->peerFrameBuffer, frameSize, &filledSize, startIndex, endIndex));
    CHK(frameSize == filledSize, STATUS_INVALID_ARG_LEN);

    frame.version = FRAME_CURRENT_VERSION;
    frame.decodingTs = pPacket->header.timestamp * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
    frame.presentationTs = frame.decodingTs;
    frame.frameData = pTransceiver->peerFrameBuffer;
    frame.size = frameSize;
    frame.duration = 0;
    frame.index = index;
    // TODO: Fill frame flag and track id and index if we need to, currently those are not used by RtcRtpTransceiver
    if (pTransceiver->onFrame != NULL) {
        pTransceiver->onFrame(pTransceiver->onFrameCustomData, &frame);
    }

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS onFrameDroppedFunc(UINT64 customData, UINT16 startIndex, UINT16 endIndex, UINT32 timestamp)
{
    ENTERS();
    UNUSED_PARAM(endIndex);
    STATUS retStatus = STATUS_SUCCESS;
    UINT64 hashValue = 0;
    PRtpPacket pPacket = NULL;
    PKvsRtpTransceiver pTransceiver = (PKvsRtpTransceiver) customData;
    DLOGW("Frame with timestamp %" PRIu32 " is dropped!", timestamp);
    CHK(pTransceiver != NULL, STATUS_NULL_ARG);
    if (pTransceiver->onFrameDropped != NULL) {
        pTransceiver->onFrameDropped(pTransceiver->onFrameDroppedCustomData, timestamp);
    }
    retStatus = hashTableGet(pTransceiver->pJitterBuffer->pPkgBufferHashTable, startIndex, &hashValue);
    pPacket = (PRtpPacket) hashValue;
    if (retStatus == STATUS_SUCCESS || retStatus == STATUS_HASH_KEY_NOT_PRESENT) {
        retStatus = STATUS_SUCCESS;
    } else {
        CHK(FALSE, retStatus);
    }
    CHK(pPacket != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pTransceiver->statsLock);
    // https://www.w3.org/TR/webrtc-stats/#dom-rtcinboundrtpstreamstats-jitterbufferdelay
    pTransceiver->inboundStats.jitterBufferDelay += (DOUBLE) (GETTIME() - pPacket->receivedTime) / HUNDREDS_OF_NANOS_IN_A_SECOND;
    pTransceiver->inboundStats.jitterBufferEmittedCount++;
    pTransceiver->inboundStats.received.framesDropped++;
    pTransceiver->inboundStats.received.fullFramesLost++;
    MUTEX_UNLOCK(pTransceiver->statsLock);

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

PVOID dtlsSessionStartThread(PVOID args)
{
    ENTERS();
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) args;
    if (pKvsPeerConnection != NULL) {
        dtlsSessionHandshakeInThread(pKvsPeerConnection->pDtlsSession, ATOMIC_LOAD_BOOL(&pKvsPeerConnection->dtlsIsServer));
    } else {
        DLOGE("Peer connection object NULL, cannot start DTLS handshake");
    }

    LEAVES();
    return NULL;
}

VOID onIceConnectionStateChange(UINT64 customData, UINT64 connectionState)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
    RTC_PEER_CONNECTION_STATE newConnectionState = RTC_PEER_CONNECTION_STATE_NEW;
    BOOL startDtlsSession = FALSE, dtlsConnected;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);

    switch (connectionState) {
        case ICE_AGENT_STATE_NEW:
            newConnectionState = RTC_PEER_CONNECTION_STATE_NEW;
            break;

        case ICE_AGENT_STATE_CHECK_CONNECTION:
            newConnectionState = RTC_PEER_CONNECTION_STATE_CONNECTING;
            break;

        case ICE_AGENT_STATE_CONNECTED:
            /* explicit fall-through */
        case ICE_AGENT_STATE_NOMINATING:
            newConnectionState = RTC_PEER_CONNECTION_STATE_CONNECTING;
            break;
        case ICE_AGENT_STATE_READY:
            /* start dtlsSession as soon as ice is connected */
            newConnectionState = RTC_PEER_CONNECTION_STATE_CONNECTING;
            startDtlsSession = TRUE;
            break;

        case ICE_AGENT_STATE_DISCONNECTED:
            DLOGD("ice agent disconnected");
            newConnectionState = RTC_PEER_CONNECTION_STATE_DISCONNECTED;
            break;

        case ICE_AGENT_STATE_FAILED:
            newConnectionState = RTC_PEER_CONNECTION_STATE_FAILED;
            break;

        default:
            DLOGW("Unknown ice agent state %" PRIu64, connectionState);
            break;
    }

    if (startDtlsSession) {
        CHK_STATUS(sendEarlyDtls(pKvsPeerConnection));
        CHK_STATUS(dtlsSessionIsInitFinished(pKvsPeerConnection->pDtlsSession, &dtlsConnected));
        if (dtlsConnected) {
            // In ICE restart scenario, DTLS handshake is not going to be reset. Therefore, we need to check
            // if the DTLS state has been connected.
            newConnectionState = RTC_PEER_CONNECTION_STATE_CONNECTED;
        } else {
            // PeerConnection's state changes to CONNECTED only when DTLS state is also connected. So, we need
            // wait until DTLS state changes to CONNECTED.
            //
            // Reference: https://w3c.github.io/webrtc-pc/#rtcpeerconnectionstate-enum
#if defined(ENABLE_KVS_THREADPOOL) && defined(KVS_USE_OPENSSL)
            // Not for a session started before ICE had a pair: its timer drives the handshake already
            if (!ATOMIC_LOAD_BOOL(&pKvsPeerConnection->pDtlsSession->isStarted)) {
                CHK_STATUS(threadpoolContextPush(dtlsSessionStartThread, (PVOID) pKvsPeerConnection));
            }
#else
            CHK_STATUS(dtlsSessionStart(pKvsPeerConnection->pDtlsSession, ATOMIC_LOAD_BOOL(&pKvsPeerConnection->dtlsIsServer)));
#endif
        }
    }

    CHK_STATUS(changePeerConnectionState(pKvsPeerConnection, newConnectionState));

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
}

VOID onNewIceLocalCandidate(UINT64 customData, PCHAR candidateSdpStr)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
    BOOL locked = FALSE;
    CHAR jsonStrBuffer[MAX_ICE_CANDIDATE_JSON_LEN];
    INT32 strCompleteLen = 0;
    PCHAR pIceCandidateStr = NULL;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);
    CHK(candidateSdpStr == NULL || STRLEN(candidateSdpStr) < MAX_SDP_ATTRIBUTE_VALUE_LENGTH, STATUS_INVALID_ARG);

    MUTEX_LOCK(pKvsPeerConnection->peerConnectionObjLock);
    locked = TRUE;

    // Checked under the lock: peerConnectionOnIceCandidate can (re)register the handler
    // concurrently with candidate gathering.
    CHK(pKvsPeerConnection->onIceCandidate != NULL, retStatus); // do nothing if onIceCandidate is not implemented

    if (candidateSdpStr != NULL) {
        strCompleteLen = SNPRINTF(jsonStrBuffer, ARRAY_SIZE(jsonStrBuffer), ICE_CANDIDATE_JSON_TEMPLATE, candidateSdpStr);
        CHK(strCompleteLen > 0, STATUS_INTERNAL_ERROR);
        CHK(strCompleteLen < (INT32) ARRAY_SIZE(jsonStrBuffer), STATUS_BUFFER_TOO_SMALL);
        pIceCandidateStr = jsonStrBuffer;
    }

    pKvsPeerConnection->onIceCandidate(pKvsPeerConnection->onIceCandidateCustomData, pIceCandidateStr);

CleanUp:
    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->peerConnectionObjLock);
    }

    LEAVES();
}

VOID onSctpSessionOutboundPacket(UINT64 customData, PBYTE pPacket, UINT32 packetLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    if (customData == 0) {
        return;
    }

    pKvsPeerConnection = (PKvsPeerConnection) customData;
    CHK_STATUS(dtlsSessionPutApplicationData(pKvsPeerConnection->pDtlsSession, pPacket, packetLen));

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
}

VOID onSctpSessionDataChannelMessage(UINT64 customData, UINT32 channelId, BOOL isBinary, PBYTE pMessage, UINT32 pMessageLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
    PKvsDataChannel pKvsDataChannel = NULL;
    UINT64 hashValue = 0;
    RtcOnMessage onMessage = NULL;
    UINT64 onMessageCustomData = 0;

    CHK(pKvsPeerConnection != NULL, STATUS_INTERNAL_ERROR);

    MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
    retStatus = hashTableGet(pKvsPeerConnection->pDataChannels, channelId, &hashValue);
    pKvsDataChannel = (PKvsDataChannel) hashValue;
    if (retStatus == STATUS_SUCCESS || retStatus == STATUS_HASH_KEY_NOT_PRESENT) {
        retStatus = STATUS_SUCCESS;
    }
    if (STATUS_SUCCEEDED(retStatus) && pKvsDataChannel != NULL) {
        // Any message on the stream lifts the ordered-until-ACK rule, as the ACK does
        ATOMIC_STORE_BOOL(&pKvsDataChannel->awaitingDcepAck, FALSE);
        pKvsDataChannel->rtcDataChannelDiagnostics.messagesReceived++;
        pKvsDataChannel->rtcDataChannelDiagnostics.bytesReceived += pMessageLen;
        onMessage = pKvsDataChannel->onMessage;
        onMessageCustomData = pKvsDataChannel->onMessageCustomData;
    }
    MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
    CHK_STATUS(retStatus);
    CHK(pKvsDataChannel != NULL, STATUS_INTERNAL_ERROR);
    if (onMessage == NULL) {
        // Created without callbacks: a peer can send before dataChannelOnMessage is called
        DLOGW("Data channel %" PRIu32 " has no onMessage callback; message dropped. Use createDataChannelWithCallbacks to "
              "receive from the first message",
              channelId);
        CHK(FALSE, STATUS_SUCCESS);
    }
    onMessage(onMessageCustomData, &pKvsDataChannel->dataChannel, isBinary, pMessage, pMessageLen);

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
}

VOID onSctpSessionDataChannelAck(UINT64 customData, UINT32 channelId)
{
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
    UINT64 hashValue = 0;

    if (pKvsPeerConnection == NULL) {
        return;
    }
    MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
    if (hashTableGet(pKvsPeerConnection->pDataChannels, channelId, &hashValue) == STATUS_SUCCESS && hashValue != 0) {
        ATOMIC_STORE_BOOL(&((PKvsDataChannel) hashValue)->awaitingDcepAck, FALSE);
    }
    MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
}

STATUS onSctpSessionDataChannelOpen(UINT64 customData, UINT32 channelId, PBYTE pName, UINT32 nameLen, PRtcDataChannelInit pRtcDataChannelInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
    PKvsDataChannel pKvsDataChannel = NULL;
    BOOL exists = FALSE;

    CHK(pKvsPeerConnection != NULL && pRtcDataChannelInit != NULL, STATUS_NULL_ARG);
    // A stream already in use, by a local negotiated channel or an earlier OPEN, is not acknowledged, whether or not the
    // application takes remote channels. Closing the peer's channel needs a stream reset, which is not supported.
    MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
    retStatus = hashTableContains(pKvsPeerConnection->pDataChannels, channelId, &exists);
    MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
    CHK_STATUS(retStatus);
    CHK_ERR(!exists, STATUS_HASH_KEY_ALREADY_PRESENT, "Peer opened data channel on stream %" PRIu32 ", which is already in use; not acknowledged",
            channelId);
    // No onDataChannel: the application takes no remote channels, and the peer is acknowledged as before
    CHK(pKvsPeerConnection->onDataChannel != NULL, STATUS_SUCCESS);
    CHK(nameLen <= MAX_DATA_CHANNEL_NAME_LEN, STATUS_INVALID_ARG);

    pKvsDataChannel = (PKvsDataChannel) MEMCALLOC(1, SIZEOF(KvsDataChannel));
    CHK(pKvsDataChannel != NULL, STATUS_NOT_ENOUGH_MEMORY);

    STRNCPY(pKvsDataChannel->dataChannel.name, (PCHAR) pName, nameLen);
    pKvsDataChannel->dataChannel.id = channelId;
    pKvsDataChannel->pRtcPeerConnection = (PRtcPeerConnection) pKvsPeerConnection;
    pKvsDataChannel->channelId = channelId;
    // The remote channel sends with the ordering and reliability its DATA_CHANNEL_OPEN announced
    pKvsDataChannel->rtcDataChannelInit = *pRtcDataChannelInit;

    pKvsDataChannel->rtcDataChannelDiagnostics.dataChannelIdentifier = channelId;
    pKvsDataChannel->rtcDataChannelDiagnostics.state = RTC_DATA_CHANNEL_STATE_OPEN;
    STRNCPY(pKvsDataChannel->rtcDataChannelDiagnostics.label, (PCHAR) pName, nameLen);
    MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
    retStatus = hashTablePut(pKvsPeerConnection->pDataChannels, channelId, (UINT64) pKvsDataChannel);
    MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
    if (retStatus == STATUS_HASH_KEY_ALREADY_PRESENT) {
        // A negotiated channel created on this id since the check above
        DLOGE("Peer opened data channel on stream %" PRIu32 ", which is already in use; not acknowledged", channelId);
    }
    CHK_STATUS(retStatus);
    pKvsPeerConnection->onDataChannel(pKvsPeerConnection->onDataChannelCustomData, &(pKvsDataChannel->dataChannel));

CleanUp:
    if (STATUS_FAILED(retStatus)) {
        SAFE_MEMFREE(pKvsDataChannel);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

// Keeps DTLS output written before ICE has a pair, see startDtlsSessionBeforeIce. Returns TRUE if it was taken.
static BOOL queueEarlyDtlsPacket(PKvsPeerConnection pKvsPeerConnection, PBYTE pBuffer, UINT32 bufferLen)
{
    BOOL queued = FALSE;
    PBYTE pPacket;

    // Without the lock for every packet once ICE has a pair; under it, sendEarlyDtls() may have just flushed the queue
    if (!ATOMIC_LOAD_BOOL(&pKvsPeerConnection->queueEarlyDtls)) {
        return FALSE;
    }
    MUTEX_LOCK(pKvsPeerConnection->earlyDtlsLock);
    if (ATOMIC_LOAD_BOOL(&pKvsPeerConnection->queueEarlyDtls)) {
        queued = TRUE;
        if (NULL != (pPacket = (PBYTE) MEMALLOC(bufferLen))) {
            // When full, the oldest packet goes: a resent flight repeats it, and the newest may be a flight the peer needs
            if (pKvsPeerConnection->earlyDtlsPacketCount == MAX_EARLY_DTLS_PACKETS) {
                DLOGW("Dropping the oldest of %u DTLS packets written before ICE has a pair", MAX_EARLY_DTLS_PACKETS);
                SAFE_MEMFREE(pKvsPeerConnection->earlyDtlsPackets[0]);
                MEMMOVE(&pKvsPeerConnection->earlyDtlsPackets[0], &pKvsPeerConnection->earlyDtlsPackets[1],
                        (MAX_EARLY_DTLS_PACKETS - 1) * SIZEOF(PBYTE));
                MEMMOVE(&pKvsPeerConnection->earlyDtlsPacketLengths[0], &pKvsPeerConnection->earlyDtlsPacketLengths[1],
                        (MAX_EARLY_DTLS_PACKETS - 1) * SIZEOF(UINT32));
                pKvsPeerConnection->earlyDtlsPacketCount--;
            }
            MEMCPY(pPacket, pBuffer, bufferLen);
            pKvsPeerConnection->earlyDtlsPackets[pKvsPeerConnection->earlyDtlsPacketCount] = pPacket;
            pKvsPeerConnection->earlyDtlsPacketLengths[pKvsPeerConnection->earlyDtlsPacketCount] = bufferLen;
            pKvsPeerConnection->earlyDtlsPacketCount++;
        } else {
            DLOGW("Dropping a DTLS packet written before ICE has a pair: out of memory");
        }
    }
    MUTEX_UNLOCK(pKvsPeerConnection->earlyDtlsLock);

    return queued;
}

STATUS startDtlsSessionBeforeIce(PKvsPeerConnection pKvsPeerConnection)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);
    CHK(!ATOMIC_LOAD_BOOL(&pKvsPeerConnection->pDtlsSession->isStarted), retStatus);

    // Without a pair there is nowhere to retransmit to
    CHK_STATUS(dtlsSessionSetRetransmitHold(pKvsPeerConnection->pDtlsSession, TRUE));
    ATOMIC_STORE_BOOL(&pKvsPeerConnection->queueEarlyDtls, TRUE);
    CHK_STATUS(dtlsSessionStart(pKvsPeerConnection->pDtlsSession, ATOMIC_LOAD_BOOL(&pKvsPeerConnection->dtlsIsServer)));

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS sendEarlyDtls(PKvsPeerConnection pKvsPeerConnection)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PBYTE packets[MAX_EARLY_DTLS_PACKETS];
    UINT32 lengths[MAX_EARLY_DTLS_PACKETS], count = 0, i, stashCount = 0;
    BOOL wasQueueing = FALSE;
    DtlsInStunPacket stash[DTLS_IN_STUN_MAX_TAKEN_PACKETS];

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pKvsPeerConnection->earlyDtlsLock);
    if (ATOMIC_EXCHANGE_BOOL(&pKvsPeerConnection->queueEarlyDtls, FALSE)) {
        wasQueueing = TRUE;
        count = pKvsPeerConnection->earlyDtlsPacketCount;
        MEMCPY(packets, pKvsPeerConnection->earlyDtlsPackets, count * SIZEOF(PBYTE));
        MEMCPY(lengths, pKvsPeerConnection->earlyDtlsPacketLengths, count * SIZEOF(UINT32));
        pKvsPeerConnection->earlyDtlsPacketCount = 0;
    }
    MUTEX_UNLOCK(pKvsPeerConnection->earlyDtlsLock);

    // SPED: the flight in the checks goes plain too, the peer may not have it yet. From now on checks and responses only
    // acknowledge: later flights go plain only, and the one in the checks would be stale.
    if (wasQueueing && pKvsPeerConnection->spedEnabled) {
        CHK_LOG_ERR(dtlsInStunTakeStash(pKvsPeerConnection->pIceAgent->pDtlsInStun, stash, &stashCount));
        for (i = 0; i < stashCount; i++) {
            CHK_LOG_ERR(iceAgentSendPacket(pKvsPeerConnection->pIceAgent, stash[i].pData, stash[i].length));
            SAFE_MEMFREE(stash[i].pData);
        }
    }

    for (i = 0; i < count; i++) {
        CHK_LOG_ERR(iceAgentSendPacket(pKvsPeerConnection->pIceAgent, packets[i], lengths[i]));
        SAFE_MEMFREE(packets[i]);
    }
    CHK_STATUS(dtlsSessionSetRetransmitHold(pKvsPeerConnection->pDtlsSession, FALSE));

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

VOID onDtlsOutboundPacket(UINT64 customData, PBYTE pBuffer, UINT32 bufferLen)
{
    ENTERS();
    PKvsPeerConnection pKvsPeerConnection = NULL;
    BOOL handshakeDone = FALSE;
    if (customData == 0) {
        return;
    }

    pKvsPeerConnection = (PKvsPeerConnection) customData;
    // SPED: while ICE has no pair, the handshake travels in the connectivity checks
    if (pKvsPeerConnection->spedEnabled && ATOMIC_LOAD_BOOL(&pKvsPeerConnection->queueEarlyDtls)) {
        dtlsSessionIsInitFinished(pKvsPeerConnection->pDtlsSession, &handshakeDone);
        if (!handshakeDone && dtlsInStunCapturePacket(pKvsPeerConnection->pIceAgent->pDtlsInStun, pBuffer, bufferLen)) {
            return;
        }
    }
    if (!queueEarlyDtlsPacket(pKvsPeerConnection, pBuffer, bufferLen)) {
        iceAgentSendPacket(pKvsPeerConnection->pIceAgent, pBuffer, bufferLen);
    }
    LEAVES();
}

// SPED: a flight is complete, or was sent again
VOID onDtlsHandshakeFlight(UINT64 customData, BOOL retransmission)
{
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;

    if (pKvsPeerConnection != NULL && pKvsPeerConnection->spedEnabled) {
        dtlsInStunEndFlight(pKvsPeerConnection->pIceAgent->pDtlsInStun, retransmission);
    }
}

VOID onDtlsStateChange(UINT64 customData, RTC_DTLS_TRANSPORT_STATE newDtlsState)
{
    ENTERS();
    PKvsPeerConnection pKvsPeerConnection = NULL;
    if (customData == 0) {
        return;
    }

    pKvsPeerConnection = (PKvsPeerConnection) customData;

    if (pKvsPeerConnection->spedEnabled) {
        if (newDtlsState == RTC_DTLS_TRANSPORT_STATE_CONNECTED) {
            dtlsInStunOnHandshakeComplete(pKvsPeerConnection->pIceAgent->pDtlsInStun, !ATOMIC_LOAD_BOOL(&pKvsPeerConnection->dtlsIsServer));
        } else if (newDtlsState == RTC_DTLS_TRANSPORT_STATE_FAILED) {
            dtlsInStunOnDtlsFailed(pKvsPeerConnection->pIceAgent->pDtlsInStun);
        }
    }

    switch (newDtlsState) {
        case RTC_DTLS_TRANSPORT_STATE_CONNECTED:
            pKvsPeerConnection->peerConnectionDiagnostics.dtlsSessionSetupTime = pKvsPeerConnection->pDtlsSession->dtlsSessionSetupTime;
            break;
        case RTC_DTLS_TRANSPORT_STATE_CLOSED:
            changePeerConnectionState(pKvsPeerConnection, RTC_PEER_CONNECTION_STATE_CLOSED);
            break;
        default:
            /* explicit ignore */
            break;
    }
    LEAVES();
}

/* Generate a printable string that does not
 * need to be escaped when encoding in JSON
 */
STATUS generateJSONSafeString(PCHAR pDst, UINT32 len)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 i = 0;

    CHK(pDst != NULL, STATUS_NULL_ARG);

    for (i = 0; i < len; i++) {
        pDst[i] = VALID_CHAR_SET_FOR_JSON[RAND() % (ARRAY_SIZE(VALID_CHAR_SET_FOR_JSON) - 1)];
    }

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS rtcpReportsCallback(UINT32 timerId, UINT64 currentTime, UINT64 customData)
{
    ENTERS();
    UNUSED_PARAM(timerId);
    STATUS retStatus = STATUS_SUCCESS;
    BOOL ready = FALSE, locked = FALSE;
    UINT64 ntpTime, rtpTime, delay;
    UINT32 packetCount, octetCount, packetLen, allocSize, ssrc;
    PBYTE rawPacket = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;

    PKvsRtpTransceiver pKvsRtpTransceiver = (PKvsRtpTransceiver) customData;
    CHK(pKvsRtpTransceiver != NULL && pKvsRtpTransceiver->pJitterBuffer != NULL && pKvsRtpTransceiver->pKvsPeerConnection != NULL, STATUS_NULL_ARG);
    pKvsPeerConnection = pKvsRtpTransceiver->pKvsPeerConnection;

    ssrc = pKvsRtpTransceiver->sender.ssrc;
    DLOGS("rtcpReportsCallback %" PRIu64 " ssrc: %u rtxssrc: %u", currentTime, ssrc, pKvsRtpTransceiver->sender.rtxSsrc);

    // check if ice agent is connected, reschedule in 200msec if not
    // pSrtpSession is written under pSrtpSessionLock when DTLS completes (allocateSrtp),
    // which can happen concurrently with this timer callback.
    MUTEX_LOCK(pKvsPeerConnection->pSrtpSessionLock);
    ready = pKvsPeerConnection->pSrtpSession != NULL;
    MUTEX_UNLOCK(pKvsPeerConnection->pSrtpSessionLock);
    ready = ready && currentTime - pKvsRtpTransceiver->sender.firstFrameWallClockTime >= 2500 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
    if (!ready) {
        DLOGD("sender report no frames sent %u", ssrc);
    } else {
        // create rtcp sender report packet
        // https://tools.ietf.org/html/rfc3550#section-6.4.1
        ntpTime = convertTimestampToNTP(currentTime);
        rtpTime = pKvsRtpTransceiver->sender.rtpTimeOffset +
            CONVERT_TIMESTAMP_TO_RTP(pKvsRtpTransceiver->pJitterBuffer->clockRate, currentTime - pKvsRtpTransceiver->sender.firstFrameWallClockTime);
        MUTEX_LOCK(pKvsRtpTransceiver->statsLock);
        packetCount = pKvsRtpTransceiver->outboundStats.sent.packetsSent;
        octetCount = pKvsRtpTransceiver->outboundStats.sent.bytesSent;
        MUTEX_UNLOCK(pKvsRtpTransceiver->statsLock);
        DLOGD("sender report %u %" PRIu64 " %" PRIu64 " : %u packets %u bytes", ssrc, ntpTime, rtpTime, packetCount, octetCount);
        packetLen = RTCP_PACKET_HEADER_LEN + 24;

        // srtp_protect_rtcp() in encryptRtcpPacket() assumes memory availability to write 10 bytes of authentication tag and
        // SRTP_MAX_TRAILER_LEN + 4 following the actual rtcp Packet payload
        allocSize = packetLen + SRTP_AUTH_TAG_OVERHEAD + SRTP_MAX_TRAILER_LEN + 4;
        CHK(NULL != (rawPacket = (PBYTE) MEMALLOC(allocSize)), STATUS_NOT_ENOUGH_MEMORY);
        rawPacket[0] = RTCP_PACKET_VERSION_VAL << 6;
        rawPacket[RTCP_PACKET_TYPE_OFFSET] = RTCP_PACKET_TYPE_SENDER_REPORT;
        putUnalignedInt16BigEndian(rawPacket + RTCP_PACKET_LEN_OFFSET,
                                   (packetLen / RTCP_PACKET_LEN_WORD_SIZE) - 1); // The length of this RTCP packet in 32-bit words minus one
        putUnalignedInt32BigEndian(rawPacket + 4, ssrc);
        putUnalignedInt64BigEndian(rawPacket + 8, ntpTime);
        putUnalignedInt32BigEndian(rawPacket + 16, rtpTime);
        putUnalignedInt32BigEndian(rawPacket + 20, packetCount);
        putUnalignedInt32BigEndian(rawPacket + 24, octetCount);

        // A libsrtp session is not thread safe, and every stream it clones from the outbound template shares that
        // template's RTCP auth and cipher contexts. writeFrame(), the retransmitter and transceiverSendPictureLoss()
        // encrypt under pSrtpSessionLock on other threads, so the sender report has to be encrypted under it too.
        MUTEX_LOCK(pKvsPeerConnection->pSrtpSessionLock);
        locked = TRUE;
        CHK_STATUS(encryptRtcpPacket(pKvsPeerConnection->pSrtpSession, rawPacket, (PINT32) &packetLen));
        CHK_STATUS(iceAgentSendPacket(pKvsPeerConnection->pIceAgent, rawPacket, packetLen));
        MUTEX_UNLOCK(pKvsPeerConnection->pSrtpSessionLock);
        locked = FALSE;
    }

    delay = 100 + (RAND() % 200);
    DLOGS("next sender report %u in %" PRIu64 " msec", ssrc, delay);
    // reschedule timer with 200msec +- 100ms
    CHK_STATUS(timerQueueAddTimer(pKvsPeerConnection->timerQueueHandle, delay * HUNDREDS_OF_NANOS_IN_A_MILLISECOND,
                                  TIMER_QUEUE_SINGLE_INVOCATION_PERIOD, rtcpReportsCallback, (UINT64) pKvsRtpTransceiver,
                                  &pKvsRtpTransceiver->rtcpReportsTimerId));

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->pSrtpSessionLock);
    }
    CHK_LOG_ERR(retStatus);
    SAFE_MEMFREE(rawPacket);

    LEAVES();
    return retStatus;
}

// Not thread safe
STATUS getStunAddr(PStunIpAddrContext pStunIpAddrCtx)
{
    ENTERS();
    INT32 errCode;
    STATUS retStatus = STATUS_SUCCESS;
    struct addrinfo *rp, *res;
    struct sockaddr_in* ipv4Addr;
    struct sockaddr_in6* ipv6Addr;
    BOOL ipv4Resolved = FALSE;
    BOOL ipv6Resolved = FALSE;

    // Initialize IP address families to a sentinel value
    // to indicate that they are not set.
    pStunIpAddrCtx->kvsIpAddresses.ipv4Address.family = KVS_IP_FAMILY_TYPE_NOT_SET;
    pStunIpAddrCtx->kvsIpAddresses.ipv6Address.family = KVS_IP_FAMILY_TYPE_NOT_SET;
    pStunIpAddrCtx->kvsIpAddresses.ipv4Address.port = 0;
    pStunIpAddrCtx->kvsIpAddresses.ipv6Address.port = 0;

    BOOL useDualStackMode = isEnvVarEnabled(USE_DUAL_STACK_ENDPOINTS_ENV_VAR);

    // Don't attempt to resolve IPv6 address if not in dual-stack mode.
    if (!useDualStackMode) {
        ipv6Resolved = TRUE;
    }
    struct addrinfo hints;
    MEMSET(&hints, 0, SIZEOF(hints));
    hints.ai_family = useDualStackMode ? AF_UNSPEC : AF_INET;
    // Limit results to one entry per address; does not change the transport used for DNS.
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = useDualStackMode ? AI_ADDRCONFIG : 0;

    DLOGD("Resolving STUN server address for hostname: %s", pStunIpAddrCtx->hostname);

    errCode = getaddrinfo(pStunIpAddrCtx->hostname, NULL, &hints, &res);
    if (errCode != 0) {
        DLOGI("Failed to resolve hostname with errcode: %d", errCode);
        retStatus = STATUS_RESOLVE_HOSTNAME_FAILED;
    } else {
        for (rp = res; rp != NULL && !(ipv4Resolved && ipv6Resolved); rp = rp->ai_next) {
            if (!ipv4Resolved && rp->ai_family == AF_INET) {
                DLOGD("Found an IPv4 STUN addresss for hostname: %s", pStunIpAddrCtx->hostname);
                ipv4Addr = (struct sockaddr_in*) rp->ai_addr;
                pStunIpAddrCtx->kvsIpAddresses.ipv4Address.family = KVS_IP_FAMILY_TYPE_IPV4;
                MEMCPY(pStunIpAddrCtx->kvsIpAddresses.ipv4Address.address, &ipv4Addr->sin_addr, IPV4_ADDRESS_LENGTH);
                ipv4Resolved = TRUE;
            } else if (!ipv6Resolved && rp->ai_family == AF_INET6) {
                DLOGD("Found an IPv6 STUN addresss for hostname: %s", pStunIpAddrCtx->hostname);
                ipv6Addr = (struct sockaddr_in6*) rp->ai_addr;
                pStunIpAddrCtx->kvsIpAddresses.ipv6Address.family = KVS_IP_FAMILY_TYPE_IPV6;
                MEMCPY(pStunIpAddrCtx->kvsIpAddresses.ipv6Address.address, &ipv6Addr->sin6_addr, IPV6_ADDRESS_LENGTH);
                ipv6Resolved = TRUE;
            } else {
                DLOGD("Invalid family STUN addresss for hostname: %s", pStunIpAddrCtx->hostname);
            }
        }
        freeaddrinfo(res);
    }
    if (!(ipv4Resolved || ipv6Resolved)) {
        retStatus = STATUS_RESOLVE_HOSTNAME_FAILED;
    }

    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

STATUS onSetStunServerIp(UINT64 customData, PCHAR url, PDualKvsIpAddresses pIpAddresses)
{
    ENTERS();
    UNUSED_PARAM(customData);
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;
    StunIpAddrContext newStunIpAddrCtx;
    PWebRtcClientContext pWebRtcClientContext = getWebRtcClientInstance();
    CHK_WARN(ATOMIC_LOAD_BOOL(&pWebRtcClientContext->isContextInitialized), STATUS_NULL_ARG, "WebRTC Client object Object not initialized");

    UINT64 currentTime = GETTIME();

    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    locked = TRUE;

    // resolveStunIceServerIp() builds the cached hostname from AWS_DEFAULT_REGION, and the region of the channel can be
    // different. While no peer connection uses the cached hostname, cache the one that is asked for instead.
    if (STRCMP(url, pWebRtcClientContext->pStunIpAddrCtx->hostname) != 0 && !pWebRtcClientContext->pStunIpAddrCtx->hostnameInUse) {
        newStunIpAddrCtx = *pWebRtcClientContext->pStunIpAddrCtx;
        SNPRINTF(newStunIpAddrCtx.hostname, SIZEOF(newStunIpAddrCtx.hostname), "%s", url);
        if (getStunAddr(&newStunIpAddrCtx) == STATUS_SUCCESS &&
            (newStunIpAddrCtx.kvsIpAddresses.ipv4Address.family != KVS_IP_FAMILY_TYPE_NOT_SET ||
             newStunIpAddrCtx.kvsIpAddresses.ipv6Address.family != KVS_IP_FAMILY_TYPE_NOT_SET)) {
            newStunIpAddrCtx.isIpInitialized = TRUE;
            newStunIpAddrCtx.startTime = GETTIME();
            // The status stops resolveStunIceServerIp() from replacing the hostname
            newStunIpAddrCtx.status = STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED;
            *pWebRtcClientContext->pStunIpAddrCtx = newStunIpAddrCtx;
            DLOGI("Cached the STUN server address for %s", url);
        } else {
            // Keep the cached hostname, so later peer connections do not repeat a failing lookup under the lock
            pWebRtcClientContext->pStunIpAddrCtx->hostnameInUse = TRUE;
        }
    }

    // This covers a situation where say we receive a URL that is not the default STUN or the hostname is not populated
    // pWebRtcClientContext->pStunIpAddrCtx->status needs to be set to ensure we do not go ahead with resolution on thread
    // in case we receive the request early on
    if (STRCMP(url, pWebRtcClientContext->pStunIpAddrCtx->hostname) != 0) {
        retStatus = STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED;
        // This is to ensure we do not go ahead with STUN resolution if this call is already made
        pWebRtcClientContext->pStunIpAddrCtx->status = STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED;
    } else {
        pWebRtcClientContext->pStunIpAddrCtx->hostnameInUse = TRUE;
        if (pWebRtcClientContext->pStunIpAddrCtx->isIpInitialized) {
            DLOGI("Initialized successfully");
            if (currentTime > (pWebRtcClientContext->pStunIpAddrCtx->startTime + pWebRtcClientContext->pStunIpAddrCtx->expirationDuration)) {
                DLOGI("Expired...need to refresh STUN address");
                // Reset start time
                pWebRtcClientContext->pStunIpAddrCtx->startTime = 0;
                CHK_ERR(getStunAddr(pWebRtcClientContext->pStunIpAddrCtx) == STATUS_SUCCESS, retStatus, "Failed to resolve after cache expiry");
                // Restart the cache validity window so subsequent peer connections reuse the refreshed address
                pWebRtcClientContext->pStunIpAddrCtx->startTime = GETTIME();
            }
            MEMCPY(&pIpAddresses->ipv4Address, &pWebRtcClientContext->pStunIpAddrCtx->kvsIpAddresses.ipv4Address,
                   SIZEOF(pWebRtcClientContext->pStunIpAddrCtx->kvsIpAddresses.ipv4Address));
            MEMCPY(&pIpAddresses->ipv6Address, &pWebRtcClientContext->pStunIpAddrCtx->kvsIpAddresses.ipv6Address,
                   SIZEOF(pWebRtcClientContext->pStunIpAddrCtx->kvsIpAddresses.ipv6Address));
        } else {
            DLOGE("Initialization failed");
        }
    }
CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
    }
    DLOGD("Exiting from stun server IP callback");
    releaseHoldOnInstance(pWebRtcClientContext);
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

PVOID resolveStunIceServerIp(PVOID args)
{
    ENTERS();
    UNUSED_PARAM(args);
    PWebRtcClientContext pWebRtcClientContext = getWebRtcClientInstance();
    BOOL locked = FALSE;
    CHAR addressResolvedIPv4[KVS_IP_ADDRESS_STRING_BUFFER_LEN + 1] = {'\0'};
    CHAR addressResolvedIPv6[KVS_IP_ADDRESS_STRING_BUFFER_LEN + 1] = {'\0'};
    PCHAR pRegion;
    PCHAR pHostnamePostfix;
    UINT64 stunDnsResolutionStartTime = 0;

    if (ATOMIC_LOAD_BOOL(&pWebRtcClientContext->isContextInitialized)) {
        MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
        locked = TRUE;
        if (pWebRtcClientContext->pStunIpAddrCtx == NULL) {
            DLOGE("Failed to resolve STUN IP address because webrtc client instance was not created");
        } else {
            if (pWebRtcClientContext->pStunIpAddrCtx->status != STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED) {
                if ((pRegion = GETENV(DEFAULT_REGION_ENV_VAR)) == NULL) {
                    pRegion = DEFAULT_AWS_REGION;
                }

                if (isEnvVarEnabled(USE_DUAL_STACK_ENDPOINTS_ENV_VAR)) {
                    if (STRSTR(pRegion, "cn-")) {
                        pHostnamePostfix = KINESIS_VIDEO_DUALSTACK_STUN_URL_POSTFIX_CN;
                    } else {
                        pHostnamePostfix = KINESIS_VIDEO_DUALSTACK_STUN_URL_POSTFIX;
                    }
                } else {
                    if (STRSTR(pRegion, "cn-")) {
                        pHostnamePostfix = KINESIS_VIDEO_STUN_URL_POSTFIX_CN;
                    } else {
                        pHostnamePostfix = KINESIS_VIDEO_STUN_URL_POSTFIX;
                    }
                }

                SNPRINTF(pWebRtcClientContext->pStunIpAddrCtx->hostname, SIZEOF(pWebRtcClientContext->pStunIpAddrCtx->hostname),
                         (STRNCMP(pRegion, AWS_GOV_CLOUD_REGION_PREFIX, STRLEN(AWS_GOV_CLOUD_REGION_PREFIX)) == 0 ||
                          STRNCMP(pRegion, AWS_ISO_REGION_PREFIX, STRLEN(AWS_ISO_REGION_PREFIX)) == 0 ||
                          STRNCMP(pRegion, AWS_ISO_B_REGION_PREFIX, STRLEN(AWS_ISO_B_REGION_PREFIX)) == 0)
                             ? KINESIS_VIDEO_STUNS_URL_WITHOUT_PORT
                             : KINESIS_VIDEO_STUN_URL_WITHOUT_PORT,
                         pRegion, pHostnamePostfix);
                stunDnsResolutionStartTime = GETTIME();
                if (getStunAddr(pWebRtcClientContext->pStunIpAddrCtx) == STATUS_SUCCESS) {
                    if (pWebRtcClientContext->pStunIpAddrCtx->kvsIpAddresses.ipv4Address.family != KVS_IP_FAMILY_TYPE_NOT_SET) {
                        // If the IPv4 family is set, then there must have been an IPv4 address resolved.
                        getIpAddrStr(&pWebRtcClientContext->pStunIpAddrCtx->kvsIpAddresses.ipv4Address, addressResolvedIPv4,
                                     ARRAY_SIZE(addressResolvedIPv4));
                        DLOGI("ICE Server address for %s with getaddrinfo: %s", pWebRtcClientContext->pStunIpAddrCtx->hostname, addressResolvedIPv4);
                        pWebRtcClientContext->pStunIpAddrCtx->isIpInitialized = TRUE;
                    }
                    if (pWebRtcClientContext->pStunIpAddrCtx->kvsIpAddresses.ipv6Address.family != KVS_IP_FAMILY_TYPE_NOT_SET) {
                        // If the IPv6 family is set, then there must have been an IPv6 address resolved.
                        getIpAddrStr(&pWebRtcClientContext->pStunIpAddrCtx->kvsIpAddresses.ipv6Address, addressResolvedIPv6,
                                     ARRAY_SIZE(addressResolvedIPv6));
                        DLOGI("ICE Server address for %s with getaddrinfo: %s", pWebRtcClientContext->pStunIpAddrCtx->hostname, addressResolvedIPv6);
                        pWebRtcClientContext->pStunIpAddrCtx->isIpInitialized = TRUE;
                    }

                } else {
                    DLOGE("Failed to resolve %s", pWebRtcClientContext->pStunIpAddrCtx->hostname);
                }
                pWebRtcClientContext->pStunIpAddrCtx->startTime = GETTIME();
                PROFILE_WITH_START_TIME_OBJ(stunDnsResolutionStartTime, pWebRtcClientContext->pStunIpAddrCtx->stunDnsResolutionTime,
                                            "STUN DNS resolution time taken");
            } else {
                DLOGW("Request already received to get the URL before resolution could even start...allowing higher layers to handle resolution");
            }
        }
        if (locked) {
            MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
        }
    } else {
        DLOGW("STUN DNS thread invoked without context being initialized");
    }
    releaseHoldOnInstance(pWebRtcClientContext);
    DLOGD("Exiting from stun server IP resolution thread");

    LEAVES();
    return NULL;
}

STATUS createPeerConnection(PRtcConfiguration pConfiguration, PRtcPeerConnection* ppPeerConnection)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    IceAgentCallbacks iceAgentCallbacks;
    DtlsSessionCallbacks dtlsSessionCallbacks;
    DtlsSessionOptions dtlsSessionOptions;
    PConnectionListener pConnectionListener = NULL;
    UINT64 startTime = 0;
    UINT64 startTimeInMacro = 0;

    CHK(pConfiguration != NULL && ppPeerConnection != NULL, STATUS_NULL_ARG);

    startTime = GETTIME();
    MEMSET(&iceAgentCallbacks, 0, SIZEOF(IceAgentCallbacks));
    MEMSET(&dtlsSessionCallbacks, 0, SIZEOF(DtlsSessionCallbacks));

    pKvsPeerConnection = (PKvsPeerConnection) MEMCALLOC(1, SIZEOF(KvsPeerConnection));
    CHK(pKvsPeerConnection != NULL, STATUS_NOT_ENOUGH_MEMORY);

    CHK_STATUS(timerQueueCreate(&pKvsPeerConnection->timerQueueHandle));

    pKvsPeerConnection->peerConnection.version = PEER_CONNECTION_CURRENT_VERSION;

    CHK_STATUS(generateJSONSafeString(pKvsPeerConnection->localIceUfrag, LOCAL_ICE_UFRAG_LEN));
    CHK_STATUS(generateJSONSafeString(pKvsPeerConnection->localIcePwd, LOCAL_ICE_PWD_LEN));
    CHK_STATUS(generateJSONSafeString(pKvsPeerConnection->localCNAME, LOCAL_CNAME_LEN));

    MEMSET(&dtlsSessionOptions, 0x00, SIZEOF(dtlsSessionOptions));
    dtlsSessionOptions.validationMode = DTLS_SESSION_VALIDATION_MODE_RELAXED;
    MEMCPY(dtlsSessionOptions.keyExchangeGroups, pConfiguration->kvsRtcConfiguration.dtlsKeyExchangeGroups,
           SIZEOF(dtlsSessionOptions.keyExchangeGroups));
    PROFILE_CALL(CHK_STATUS(createDtlsSessionWithOptions(&dtlsSessionCallbacks, pKvsPeerConnection->timerQueueHandle,
                                                         pConfiguration->kvsRtcConfiguration.generatedCertificateBits,
                                                         pConfiguration->kvsRtcConfiguration.generateRSACertificate, pConfiguration->certificates,
                                                         &dtlsSessionOptions, &pKvsPeerConnection->pDtlsSession)),
                 "Create DTLS Session object");
    CHK_STATUS(dtlsSessionOnOutBoundData(pKvsPeerConnection->pDtlsSession, (UINT64) pKvsPeerConnection, onDtlsOutboundPacket));
    CHK_STATUS(dtlsSessionOnStateChange(pKvsPeerConnection->pDtlsSession, (UINT64) pKvsPeerConnection, onDtlsStateChange));

    CHK_STATUS(hashTableCreateWithParams(CODEC_HASH_TABLE_BUCKET_COUNT, CODEC_HASH_TABLE_BUCKET_LENGTH, &pKvsPeerConnection->pCodecTable));
    CHK_STATUS(hashTableCreateWithParams(CODEC_HASH_TABLE_BUCKET_COUNT, CODEC_HASH_TABLE_BUCKET_LENGTH, &pKvsPeerConnection->pDataChannels));
    CHK_STATUS(hashTableCreateWithParams(RTX_HASH_TABLE_BUCKET_COUNT, RTX_HASH_TABLE_BUCKET_LENGTH, &pKvsPeerConnection->pRtxTable));
    CHK_STATUS(doubleListCreate(&(pKvsPeerConnection->pTransceivers)));
    CHK_STATUS(doubleListCreate(&(pKvsPeerConnection->pFakeTransceivers)));
    CHK_STATUS(doubleListCreate(&(pKvsPeerConnection->pAnswerTransceivers)));

    pKvsPeerConnection->pSrtpSessionLock = MUTEX_CREATE(TRUE);
    pKvsPeerConnection->peerConnectionObjLock = MUTEX_CREATE(FALSE);
    pKvsPeerConnection->earlyDtlsLock = MUTEX_CREATE(FALSE);
    pKvsPeerConnection->dataChannelsLock = MUTEX_CREATE(TRUE);
    pKvsPeerConnection->connectionState = RTC_PEER_CONNECTION_STATE_NONE;
    pKvsPeerConnection->MTU = pConfiguration->kvsRtcConfiguration.maximumTransmissionUnit == 0
        ? DEFAULT_MTU_SIZE_BYTES
        : pConfiguration->kvsRtcConfiguration.maximumTransmissionUnit;
    ATOMIC_STORE_BOOL(&pKvsPeerConnection->sctpIsEnabled, FALSE);
    pKvsPeerConnection->keepTransceiverAddOrder = pConfiguration->kvsRtcConfiguration.keepTransceiverAddOrder;

    iceAgentCallbacks.customData = (UINT64) pKvsPeerConnection;
    iceAgentCallbacks.inboundPacketFn = onInboundPacket;
    iceAgentCallbacks.connectionStateChangedFn = onIceConnectionStateChange;
    iceAgentCallbacks.newLocalCandidateFn = onNewIceLocalCandidate;
#ifdef ENABLE_KVS_THREADPOOL
    iceAgentCallbacks.setStunServerIpFn = onSetStunServerIp;
#endif

    PROFILE_CALL(CHK_STATUS(createConnectionListener(&pConnectionListener)), "Create connection listener");
    // IceAgent will own the lifecycle of pConnectionListener;
    PROFILE_CALL(CHK_STATUS(createIceAgent(pKvsPeerConnection->localIceUfrag, pKvsPeerConnection->localIcePwd, &iceAgentCallbacks, pConfiguration,
                                           pKvsPeerConnection->timerQueueHandle, pConnectionListener, &pKvsPeerConnection->pIceAgent)),
                 "Create ICE agent object");

    NULLABLE_SET_EMPTY(pKvsPeerConnection->canTrickleIce);

    if (pConfiguration->kvsRtcConfiguration.enableSped) {
        if (dtlsSpedSupported()) {
            CHK_STATUS(iceAgentEnableDtlsInStun(pKvsPeerConnection->pIceAgent));
            CHK_STATUS(dtlsSessionOnHandshakeFlight(pKvsPeerConnection->pDtlsSession, (UINT64) pKvsPeerConnection, onDtlsHandshakeFlight));
            pKvsPeerConnection->spedEnabled = TRUE;
        } else {
            DLOGW("SPED needs mbedTLS or OpenSSL 1.1.0 or later, continuing without it");
        }
    }

    if (!pConfiguration->kvsRtcConfiguration.disableSenderSideBandwidthEstimation) {
        pKvsPeerConnection->twccLock = MUTEX_CREATE(TRUE);
        pKvsPeerConnection->pTwccManager = (PTwccManager) MEMCALLOC(1, SIZEOF(TwccManager));
        CHK(pKvsPeerConnection->pTwccManager != NULL, STATUS_NOT_ENOUGH_MEMORY);
        CHK_STATUS(hashTableCreateWithParams(TWCC_HASH_TABLE_BUCKET_COUNT, TWCC_HASH_TABLE_BUCKET_LENGTH,
                                             &pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable));
    }

    *ppPeerConnection = (PRtcPeerConnection) pKvsPeerConnection;

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus)) {
        freePeerConnection((PRtcPeerConnection*) &pKvsPeerConnection);
    } else {
        PROFILE_WITH_START_TIME_OBJ(startTime, pKvsPeerConnection->peerConnectionDiagnostics.peerConnectionCreationTime,
                                    "Peer connection object creation time");
    }

    LEAVES();
    return retStatus;
}

STATUS freeHashEntry(UINT64 customData, PHashEntry pHashEntry)
{
    ENTERS();
    UNUSED_PARAM(customData);
    MEMFREE((PVOID) pHashEntry->value);

    LEAVES();
    return STATUS_SUCCESS;
}

/*
 * NOT thread-safe
 */
STATUS freePeerConnection(PRtcPeerConnection* ppPeerConnection)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    PDoubleListNode pCurNode = NULL;
    UINT64 item = 0;
    UINT64 startTime;
    UINT32 twccHashTableCount = 0, i;
    BOOL twccLocked = FALSE;

    CHK(ppPeerConnection != NULL, STATUS_NULL_ARG);

    pKvsPeerConnection = (PKvsPeerConnection) *ppPeerConnection;

    CHK(pKvsPeerConnection != NULL, retStatus);

    startTime = GETTIME();
    /* Shut down the ICE agent first: mark its sockets closed and release TURN allocations.
     * The connection listener is joined below, before anything on the receive path is freed. */
    CHK_LOG_ERR(iceAgentShutdown(pKvsPeerConnection->pIceAgent));

    // free timer queue first to remove liveness provided by timer
    if (IS_VALID_TIMER_QUEUE_HANDLE(pKvsPeerConnection->timerQueueHandle)) {
        timerQueueShutdown(pKvsPeerConnection->timerQueueHandle);
    }

    /* iceAgentShutdown() only marks the sockets closed. The connection listener thread can still be delivering
     * packets, both the current one and any already queued, into the jitter buffer, a frame callback, RTCP/NACK
     * handling, DTLS or SCTP, so join the thread before freeing any of them. The ICE agent itself is still
     * freed last, because the DTLS handshake thread can send through it. */
    if (pKvsPeerConnection->pIceAgent != NULL) {
        CHK_LOG_ERR(iceAgentStopConnectionListener(pKvsPeerConnection->pIceAgent));
    }

    /* Free structs that have their own thread. SCTP has threads created by SCTP library. Free SCTP first so it
     * wont try to send anything through ICE. */
#ifdef ENABLE_DATA_CHANNEL
    CHK_LOG_ERR(freeSctpSession(&pKvsPeerConnection->pSctpSession));
#endif

    // free transceivers
    CHK_LOG_ERR(doubleListGetHeadNode(pKvsPeerConnection->pTransceivers, &pCurNode));
    while (pCurNode != NULL) {
        CHK_LOG_ERR(doubleListGetNodeData(pCurNode, &item));
        CHK_LOG_ERR(freeKvsRtpTransceiver((PKvsRtpTransceiver*) &item));

        pCurNode = pCurNode->pNext;
    }

    CHK_LOG_ERR(doubleListGetHeadNode(pKvsPeerConnection->pFakeTransceivers, &pCurNode));
    while (pCurNode != NULL) {
        CHK_LOG_ERR(doubleListGetNodeData(pCurNode, &item));
        CHK_LOG_ERR(freeKvsRtpTransceiver((PKvsRtpTransceiver*) &item));

        pCurNode = pCurNode->pNext;
    }

    // Free DataChannels
    if (IS_VALID_MUTEX_VALUE(pKvsPeerConnection->dataChannelsLock)) {
        MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
    }
    CHK_LOG_ERR(hashTableIterateEntries(pKvsPeerConnection->pDataChannels, 0, freeHashEntry));
    CHK_LOG_ERR(hashTableFree(pKvsPeerConnection->pDataChannels));
    pKvsPeerConnection->pDataChannels = NULL;
    if (IS_VALID_MUTEX_VALUE(pKvsPeerConnection->dataChannelsLock)) {
        MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
    }

    // free rest of structs
    CHK_LOG_ERR(freeSrtpSession(&pKvsPeerConnection->pSrtpSession));
    CHK_LOG_ERR(freeDtlsSession(&pKvsPeerConnection->pDtlsSession));
    // Since ICE agent has a callback invoked from DTLS during handshake,
    // it is safer to free the ICE agent after DTLS session
    CHK_LOG_ERR(freeIceAgent(&pKvsPeerConnection->pIceAgent));
    CHK_LOG_ERR(doubleListFree(pKvsPeerConnection->pTransceivers));
    CHK_LOG_ERR(doubleListFree(pKvsPeerConnection->pFakeTransceivers));
    CHK_LOG_ERR(doubleListFree(pKvsPeerConnection->pAnswerTransceivers));
    CHK_LOG_ERR(hashTableFree(pKvsPeerConnection->pCodecTable));
    CHK_LOG_ERR(hashTableFree(pKvsPeerConnection->pRtxTable));
    if (IS_VALID_MUTEX_VALUE(pKvsPeerConnection->pSrtpSessionLock)) {
        MUTEX_FREE(pKvsPeerConnection->pSrtpSessionLock);
    }

    if (IS_VALID_MUTEX_VALUE(pKvsPeerConnection->peerConnectionObjLock)) {
        MUTEX_FREE(pKvsPeerConnection->peerConnectionObjLock);
    }

    for (i = 0; i < pKvsPeerConnection->earlyDtlsPacketCount; i++) {
        SAFE_MEMFREE(pKvsPeerConnection->earlyDtlsPackets[i]);
    }
    if (IS_VALID_MUTEX_VALUE(pKvsPeerConnection->earlyDtlsLock)) {
        MUTEX_FREE(pKvsPeerConnection->earlyDtlsLock);
    }
    if (IS_VALID_MUTEX_VALUE(pKvsPeerConnection->dataChannelsLock)) {
        MUTEX_FREE(pKvsPeerConnection->dataChannelsLock);
    }

    if (IS_VALID_TIMER_QUEUE_HANDLE(pKvsPeerConnection->timerQueueHandle)) {
        timerQueueFree(&pKvsPeerConnection->timerQueueHandle);
    }

    if (pKvsPeerConnection->pTwccManager != NULL) {
        MUTEX_LOCK(pKvsPeerConnection->twccLock);
        twccLocked = TRUE;

        if (STATUS_SUCCEEDED(hashTableGetCount(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, &twccHashTableCount))) {
            DLOGI("Number of TWCC info packets in memory: %d", twccHashTableCount);
        }

        CHK_LOG_ERR(hashTableIterateEntries(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, 0, freeHashEntry));
        CHK_LOG_ERR(hashTableFree(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable));

        SAFE_MEMFREE(pKvsPeerConnection->pTwccManager);
    }

    // Incase the `RemoteSessionDescription` has not already been freed.
    SAFE_MEMFREE(pKvsPeerConnection->pRemoteSessionDescription);

    if (IS_VALID_MUTEX_VALUE(pKvsPeerConnection->twccLock)) {
        if (twccLocked) {
            MUTEX_UNLOCK(pKvsPeerConnection->twccLock);
            // Not currently used since twccLock is freed immediately after. No jumps to CleanUp.
            // twccLocked = FALSE;
        }
        MUTEX_FREE(pKvsPeerConnection->twccLock);
        pKvsPeerConnection->twccLock = INVALID_MUTEX_VALUE;
    }

    PROFILE_WITH_START_TIME_OBJ(startTime, pKvsPeerConnection->peerConnectionDiagnostics.freePeerConnectionTime, "Free peer connection");
    SAFE_MEMFREE(*ppPeerConnection);

CleanUp:

    LEAVES();
    return retStatus;
}

STATUS peerConnectionOnIceCandidate(PRtcPeerConnection pRtcPeerConnection, UINT64 customData, RtcOnIceCandidate rtcOnIceCandidate)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pRtcPeerConnection;
    BOOL locked = FALSE;

    CHK(pKvsPeerConnection != NULL && rtcOnIceCandidate != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pKvsPeerConnection->peerConnectionObjLock);
    locked = TRUE;

    pKvsPeerConnection->onIceCandidate = rtcOnIceCandidate;
    pKvsPeerConnection->onIceCandidateCustomData = customData;

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->peerConnectionObjLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS peerConnectionOnDataChannel(PRtcPeerConnection pRtcPeerConnection, UINT64 customData, RtcOnDataChannel rtcOnDataChannel)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pRtcPeerConnection;
    BOOL locked = FALSE;

    CHK(pKvsPeerConnection != NULL && rtcOnDataChannel != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pKvsPeerConnection->peerConnectionObjLock);
    locked = TRUE;

    pKvsPeerConnection->onDataChannel = rtcOnDataChannel;
    pKvsPeerConnection->onDataChannelCustomData = customData;

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->peerConnectionObjLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS peerConnectionOnConnectionStateChange(PRtcPeerConnection pRtcPeerConnection, UINT64 customData,
                                             RtcOnConnectionStateChange rtcOnConnectionStateChange)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pRtcPeerConnection;
    BOOL locked = FALSE;

    CHK(pKvsPeerConnection != NULL && rtcOnConnectionStateChange != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pKvsPeerConnection->peerConnectionObjLock);
    locked = TRUE;

    pKvsPeerConnection->onConnectionStateChange = rtcOnConnectionStateChange;
    pKvsPeerConnection->onConnectionStateChangeCustomData = customData;

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->peerConnectionObjLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS peerConnectionOnSenderBandwidthEstimation(PRtcPeerConnection pRtcPeerConnection, UINT64 customData,
                                                 RtcOnSenderBandwidthEstimation rtcOnSenderBandwidthEstimation)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pRtcPeerConnection;
    BOOL locked = FALSE;

    CHK(pKvsPeerConnection != NULL && rtcOnSenderBandwidthEstimation != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pKvsPeerConnection->peerConnectionObjLock);
    locked = TRUE;

    pKvsPeerConnection->onSenderBandwidthEstimation = rtcOnSenderBandwidthEstimation;
    pKvsPeerConnection->onSenderBandwidthEstimationCustomData = customData;

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->peerConnectionObjLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS peerConnectionGetLocalDescription(PRtcPeerConnection pRtcPeerConnection, PRtcSessionDescriptionInit pRtcSessionDescriptionInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PSessionDescription pSessionDescription = NULL;
    UINT32 serializeLen = 0;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pRtcPeerConnection;

    CHK(pRtcPeerConnection != NULL && pRtcSessionDescriptionInit != NULL, STATUS_NULL_ARG);

    CHK(NULL != (pSessionDescription = (PSessionDescription) MEMCALLOC(1, SIZEOF(SessionDescription))), STATUS_NOT_ENOUGH_MEMORY);

    if (pKvsPeerConnection->isOffer) {
        pRtcSessionDescriptionInit->type = SDP_TYPE_OFFER;
    } else {
        pRtcSessionDescriptionInit->type = SDP_TYPE_ANSWER;
    }

    CHK_STATUS(populateSessionDescription(pKvsPeerConnection, pKvsPeerConnection->pRemoteSessionDescription, pSessionDescription));
    CHK_STATUS(serializeSessionDescription(pSessionDescription, NULL, &serializeLen));
    CHK(serializeLen <= MAX_SESSION_DESCRIPTION_INIT_SDP_LEN, STATUS_NOT_ENOUGH_MEMORY);

    CHK_STATUS(serializeSessionDescription(pSessionDescription, pRtcSessionDescriptionInit->sdp, &serializeLen));

CleanUp:
    SAFE_MEMFREE(pSessionDescription);
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS peerConnectionGetCurrentLocalDescription(PRtcPeerConnection pRtcPeerConnection, PRtcSessionDescriptionInit pRtcSessionDescriptionInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PSessionDescription pSessionDescription = NULL;
    UINT32 serializeLen = 0;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pRtcPeerConnection;

    CHK(pRtcPeerConnection != NULL && pRtcSessionDescriptionInit != NULL, STATUS_NULL_ARG);
    // do nothing if remote session description hasn't been received
    CHK(pKvsPeerConnection->pRemoteSessionDescription != NULL, STATUS_SUCCESS);

    pSessionDescription = (PSessionDescription) MEMCALLOC(1, SIZEOF(SessionDescription));
    CHK(pSessionDescription != NULL, STATUS_NOT_ENOUGH_MEMORY);

    CHK_STATUS(populateSessionDescription(pKvsPeerConnection, pKvsPeerConnection->pRemoteSessionDescription, pSessionDescription));

    CHK_STATUS(serializeSessionDescription(pSessionDescription, NULL, &serializeLen));
    CHK(serializeLen <= MAX_SESSION_DESCRIPTION_INIT_SDP_LEN, STATUS_NOT_ENOUGH_MEMORY);

    CHK_STATUS(serializeSessionDescription(pSessionDescription, pRtcSessionDescriptionInit->sdp, &serializeLen));

CleanUp:
    CHK_LOG_ERR(retStatus);

    SAFE_MEMFREE(pSessionDescription);

    LEAVES();
    return retStatus;
}

/**
 *  @brief parses string of form "$number $whatever" returns $number as uint32
 *  @return 0 if value is not parsable or null
 */
UINT32 parseExtId(PCHAR extmapValue)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 extid;

    CHK(extmapValue != NULL, STATUS_NULL_ARG);
    CHK(STRCHR(extmapValue, ' ') != NULL, STATUS_INVALID_ARG);

    CHK_STATUS(STRTOUI32(extmapValue, STRCHR(extmapValue, ' '), 10, &extid));

CleanUp:
    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus)) {
        extid = 0;
    }

    LEAVES();
    return extid;
}

// Whether an a=ice-options value lists SPED: "sped", or an earlier libwebrtc name for it, "goog-sped-v1" (Chrome 149 to
// 154) or "googspedv1" (Chrome 155), which goes to pKvsPeerConnection->remoteSpedLegacyOption
static BOOL iceOptionsHaveSped(PKvsPeerConnection pKvsPeerConnection, PCHAR pValue)
{
    static const PCHAR legacyOptions[] = {"goog-sped-v1", "googspedv1"};
    PCHAR pToken = pValue, pEnd;
    UINT32 length, i;
    BOOL sped = FALSE;

    while (*pToken != '\0') {
        while (*pToken == ' ') {
            pToken++;
        }
        for (pEnd = pToken; *pEnd != '\0' && *pEnd != ' '; pEnd++) {
        }
        length = (UINT32) (pEnd - pToken);
        if (length == 4 && STRNCMP(pToken, "sped", length) == 0) {
            sped = TRUE;
        }
        for (i = 0; i < ARRAY_SIZE(legacyOptions); i++) {
            if (length == STRLEN(legacyOptions[i]) && STRNCMP(pToken, legacyOptions[i], length) == 0) {
                STRCPY(pKvsPeerConnection->remoteSpedLegacyOption, legacyOptions[i]);
                sped = TRUE;
            }
        }
        pToken = pEnd;
    }

    return sped;
}

// SPED: once the descriptions allow it, starts DTLS with its handshake embedded in the ICE checks
static STATUS startSped(PKvsPeerConnection pKvsPeerConnection)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDtlsInStun pDtlsInStun;

    CHK(pKvsPeerConnection->spedEnabled && !ATOMIC_LOAD_BOOL(&pKvsPeerConnection->pDtlsSession->isStarted), retStatus);
    pDtlsInStun = pKvsPeerConnection->pIceAgent->pDtlsInStun;

    if (!pKvsPeerConnection->remoteSpedOffered) {
        // An answerer embeds only for an offer that announced SPED, as libwebrtc does
        CHK(pKvsPeerConnection->isOffer, retStatus);
        // An answer may say nothing: SPED is negotiated in-band, and some answerers carry no ice-option. The peer's first
        // check or response decides; one without the attributes falls back to plain DTLS
        DLOGI("The answer does not announce SPED: trying it in-band");
    }
    // An early check of the peer may have shown it does not embed after all
    CHK(dtlsInStunIsActive(pDtlsInStun), retStatus);

    // The handshake then runs plain once ICE is ready, as with a peer without SPED: no reason to fail the negotiation
    if (STATUS_FAILED(dtlsSessionEnableSped(pKvsPeerConnection->pDtlsSession))) {
        DLOGW("Could not set up SPED, continuing with plain DTLS");
        CHK_STATUS(dtlsInStunStop(pDtlsInStun));
        CHK(FALSE, retStatus);
    }
    DLOGI("Embedding the DTLS handshake in ICE checks (SPED)");
    CHK_STATUS(startDtlsSessionBeforeIce(pKvsPeerConnection));
    CHK_STATUS(dtlsInStunSetDtlsStarted(pDtlsInStun));

CleanUp:
    CHK_LOG_ERR(retStatus);

    return retStatus;
}

STATUS setRemoteDescription(PRtcPeerConnection pPeerConnection, PRtcSessionDescriptionInit pSessionDescriptionInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PCHAR remoteIceUfrag = NULL, remoteIcePwd = NULL;
    UINT32 i, j;
    PSessionDescription pSessionDescription;
    BOOL remoteHasTwccExtmap = FALSE, remoteHasTwccRtcpFb = FALSE;
    BOOL dtlsRoleFixed = FALSE;
    UINT16 remoteTwccExtId = 0;

    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    CHK(pPeerConnection != NULL && pSessionDescriptionInit != NULL, STATUS_NULL_ARG);

    /* The DTLS role is fixed for the lifetime of the connection (RFC 8842): once the handshake
     * has started - which may be before ICE has a pair - a re-negotiation setRemoteDescription must
     * not rewrite dtlsIsServer: the DTLS/ICE threads read it concurrently, and flipping the role
     * mid-session would be wrong. */
    if (pKvsPeerConnection->pDtlsSession != NULL) {
        dtlsRoleFixed = ATOMIC_LOAD_BOOL(&pKvsPeerConnection->pDtlsSession->isStarted);
    }

    // In master mode, this should be freed once `createAnswer` is invoked for the session.
    // In viewer mode, this should be freed once `setRemoteDescription` is completed for the session.
    // Free any previously allocated remote session description to support re-negotiation
    // (e.g. when setRemoteDescription is called again without a prior createAnswer call).
    SAFE_MEMFREE(pKvsPeerConnection->pRemoteSessionDescription);
    pKvsPeerConnection->pRemoteSessionDescription = (PSessionDescription) MEMCALLOC(1, SIZEOF(SessionDescription));
    pSessionDescription = pKvsPeerConnection->pRemoteSessionDescription;
    CHK(pSessionDescription != NULL, STATUS_NOT_ENOUGH_MEMORY);

    if (!dtlsRoleFixed) {
        ATOMIC_STORE_BOOL(&pKvsPeerConnection->dtlsIsServer, FALSE);
    }
    /* Assume cant trickle at first */
    NULLABLE_SET_VALUE(pKvsPeerConnection->canTrickleIce, FALSE);
    pKvsPeerConnection->remoteSpedOffered = FALSE;
    pKvsPeerConnection->remoteSpedLegacyOption[0] = '\0';

    CHK_STATUS(deserializeSessionDescription(pSessionDescription, pSessionDescriptionInit->sdp));

    for (i = 0; i < pSessionDescription->sessionAttributesCount; i++) {
        if (STRCMP(pSessionDescription->sdpAttributes[i].attributeName, "fingerprint") == 0) {
            // Modern peers (e.g. aiortc) advertise multiple `a=fingerprint:` lines per session — sha-256, sha-384,
            // sha-512 — in that order. `dtlsSessionVerifyRemoteCertificateFingerprint` compares the stored value
            // against a SHA-256 digest of the peer's certificate, so only the sha-256 line is usable here. Without
            // this filter the loop overwrites with each successive fingerprint, the sha-512 hex string wins, and
            // DTLS verification fails with `STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED`. Other algorithms
            // are silently skipped — RFC 8122 §5 permits multiple lines and selecting one of them.
            if (STRNCMP(pSessionDescription->sdpAttributes[i].attributeValue, DTLS_FINGERPRINT_SHA256_PREFIX, DTLS_FINGERPRINT_SHA256_PREFIX_LEN) ==
                0) {
                DLOGV("Found SHA-256 session-level fingerprint");
                /* The remote DTLS certificate fingerprint is immutable for the lifetime of the
                 * connection (RFC 8842): copy it once, on the first setRemoteDescription while the
                 * buffer is still empty, and never on a re-negotiation. The DTLS thread reads this
                 * buffer via strcmp while verifying; gating on dtlsRoleFixed still races that read
                 * (the handshake can finish between the snapshot above and this copy), whereas the
                 * emptiness check writes exactly once — before DTLS exists — and skips thereafter. */
                if (IS_EMPTY_STRING(pKvsPeerConnection->remoteCertificateFingerprint)) {
                    STRNCPY(pKvsPeerConnection->remoteCertificateFingerprint,
                            pSessionDescription->sdpAttributes[i].attributeValue + DTLS_FINGERPRINT_SHA256_PREFIX_LEN,
                            CERTIFICATE_FINGERPRINT_LENGTH);
                }
            } else {
                // Log just the algorithm name (everything up to the first space) — the hex hash that follows
                // is long and adds nothing to the diagnostic. Drop this `else` branch once the SDK supports
                // the other hash algorithms.
                PCHAR space = STRCHR(pSessionDescription->sdpAttributes[i].attributeValue, ' ');
                INT32 algoLen = (space != NULL) ? (INT32) (space - pSessionDescription->sdpAttributes[i].attributeValue)
                                                : (INT32) STRLEN(pSessionDescription->sdpAttributes[i].attributeValue);
                DLOGV("Ignoring unsupported session-level fingerprint algorithm: %.*s", algoLen,
                      pSessionDescription->sdpAttributes[i].attributeValue);
            }
        } else if (!dtlsRoleFixed && STRCMP(pSessionDescription->sdpAttributes[i].attributeName, "setup") == 0) {
            // possible values are actpass, passive and active. If the incoming SDP has active, it indicates it is taking up a client role
            // In case of actpass and passive, the other peer is taking up a server role and is waiting for incoming connection.
            // This holds for an offer as for an answer: an offer that is not actpass gets the opposite role in the answer.
            // Reference: https://www.rfc-editor.org/rfc/rfc4572#section-6.2
            ATOMIC_STORE_BOOL(&pKvsPeerConnection->dtlsIsServer, STRCMP(pSessionDescription->sdpAttributes[i].attributeValue, "active") == 0);
        } else if (STRCMP(pSessionDescription->sdpAttributes[i].attributeName, "ice-options") == 0) {
            if (STRSTR(pSessionDescription->sdpAttributes[i].attributeValue, "trickle") != NULL) {
                NULLABLE_SET_VALUE(pKvsPeerConnection->canTrickleIce, TRUE);
            }
            if (iceOptionsHaveSped(pKvsPeerConnection, pSessionDescription->sdpAttributes[i].attributeValue)) {
                pKvsPeerConnection->remoteSpedOffered = TRUE;
            }
        }
    }

    for (i = 0; i < pSessionDescription->mediaCount; i++) {
#ifdef ENABLE_DATA_CHANNEL
        if (STRNCMP(pSessionDescription->mediaDescriptions[i].mediaName, "application", SIZEOF("application") - 1) == 0) {
            if (!pKvsPeerConnection->isOffer && !ATOMIC_LOAD_BOOL(&pKvsPeerConnection->sctpIsEnabled)) {
                ATOMIC_STORE_BOOL(&pKvsPeerConnection->sctpIsEnabled, TRUE);
            }
        }
#endif

        for (j = 0; j < pSessionDescription->mediaDescriptions[i].mediaAttributesCount; j++) {
            if (STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeName, "ice-ufrag") == 0) {
                remoteIceUfrag = pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue;
            } else if (STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeName, "ice-pwd") == 0) {
                remoteIcePwd = pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue;
            } else if (STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeName, "candidate") == 0) {
                // Ignore the return value, we have candidates we don't support yet like TURN
                iceAgentAddRemoteCandidate(pKvsPeerConnection->pIceAgent, pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue);
            } else if (STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeName, "fingerprint") == 0) {
                // Only sha-256 — see the matching session-level fingerprint loop above for the rationale.
                if (STRNCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue, DTLS_FINGERPRINT_SHA256_PREFIX,
                            DTLS_FINGERPRINT_SHA256_PREFIX_LEN) == 0) {
                    DLOGV("Found SHA-256 media-level fingerprint");
                    // Write-once, same rationale as the session-level copy above.
                    if (IS_EMPTY_STRING(pKvsPeerConnection->remoteCertificateFingerprint)) {
                        STRNCPY(pKvsPeerConnection->remoteCertificateFingerprint,
                                pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue + DTLS_FINGERPRINT_SHA256_PREFIX_LEN,
                                CERTIFICATE_FINGERPRINT_LENGTH);
                    }
                } else {
                    // Drop this `else` branch once the SDK supports the other hash algorithms.
                    PCHAR space = STRCHR(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue, ' ');
                    INT32 algoLen = (space != NULL) ? (INT32) (space - pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue)
                                                    : (INT32) STRLEN(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue);
                    DLOGV("Ignoring unsupported media-level fingerprint algorithm: %.*s", algoLen,
                          pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue);
                }
            } else if (!dtlsRoleFixed && STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeName, "setup") == 0) {
                ATOMIC_STORE_BOOL(&pKvsPeerConnection->dtlsIsServer,
                                  STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue, "active") == 0);
            } else if (STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeName, "ice-options") == 0) {
                if (STRSTR(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue, "trickle") != NULL) {
                    NULLABLE_SET_VALUE(pKvsPeerConnection->canTrickleIce, TRUE);
                }
                if (iceOptionsHaveSped(pKvsPeerConnection, pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue)) {
                    pKvsPeerConnection->remoteSpedOffered = TRUE;
                }
                // This code is only here because Chrome does NOT adhere to the standard and adds ice-options as a media level attribute
                // The standard dictates clearly that it should be a session level attribute:  https://tools.ietf.org/html/rfc5245#page-76
            } else if (STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeName, "extmap") == 0 &&
                       STRSTR(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue, TWCC_EXT_URL) != NULL) {
                remoteHasTwccExtmap = TRUE;
                remoteTwccExtId = parseExtId(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue);
                pKvsPeerConnection->remoteTwccOfferedPerMedia[i] = TRUE;
            } else if (STRCMP(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeName, "rtcp-fb") == 0 &&
                       STRSTR(pSessionDescription->mediaDescriptions[i].sdpAttributes[j].attributeValue, TWCC_SDP_ATTR) != NULL) {
                remoteHasTwccRtcpFb = TRUE;
            }
        }
    }

    // Enable TWCC if all 3 conditions are met:
    // 1: remote has TWCC extmap line
    // 2: remote has rtcp-fb transport-cc line
    // 3: local configuration allows it
    if (pKvsPeerConnection->pTwccManager == NULL) {
        DLOGD("TWCC disabled by local configuration");
    } else if (remoteHasTwccExtmap && remoteHasTwccRtcpFb) {
        pKvsPeerConnection->twccExtId = remoteTwccExtId;
        DLOGD("TWCC enabled, ext id: %u", pKvsPeerConnection->twccExtId);
    } else {
        DLOGD("TWCC not advertised by remote (extmap=%s, rtcp-fb=%s), not enabling", remoteHasTwccExtmap ? "yes" : "no",
              remoteHasTwccRtcpFb ? "yes" : "no");
    }

    CHK(remoteIceUfrag != NULL && remoteIcePwd != NULL, STATUS_SESSION_DESCRIPTION_MISSING_ICE_VALUES);
    CHK(pKvsPeerConnection->remoteCertificateFingerprint[0] != '\0', STATUS_SESSION_DESCRIPTION_MISSING_CERTIFICATE_FINGERPRINT);

    if (!IS_EMPTY_STRING(pKvsPeerConnection->remoteIceUfrag) && !IS_EMPTY_STRING(pKvsPeerConnection->remoteIcePwd) &&
        STRNCMP(pKvsPeerConnection->remoteIceUfrag, remoteIceUfrag, MAX_ICE_UFRAG_LEN) != 0 &&
        STRNCMP(pKvsPeerConnection->remoteIcePwd, remoteIcePwd, MAX_ICE_PWD_LEN) != 0) {
        CHK_STATUS(generateJSONSafeString(pKvsPeerConnection->localIceUfrag, LOCAL_ICE_UFRAG_LEN));
        CHK_STATUS(generateJSONSafeString(pKvsPeerConnection->localIcePwd, LOCAL_ICE_PWD_LEN));
        CHK_STATUS(iceAgentRestart(pKvsPeerConnection->pIceAgent, pKvsPeerConnection->localIceUfrag, pKvsPeerConnection->localIcePwd));
        // This starts the gathering process timer callback that periodically checks for local candidate list
        CHK_STATUS(iceAgentStartGathering(pKvsPeerConnection->pIceAgent));
    }

    STRNCPY(pKvsPeerConnection->remoteIceUfrag, remoteIceUfrag, MAX_ICE_UFRAG_LEN);
    STRNCPY(pKvsPeerConnection->remoteIcePwd, remoteIcePwd, MAX_ICE_PWD_LEN);

    // SPED: an answerer checks as soon as ICE starts, before it creates the answer. Those checks announce SPED already, or
    // the offerer takes it for a peer without SPED.
    if (!pKvsPeerConnection->isOffer && pKvsPeerConnection->spedEnabled && pKvsPeerConnection->remoteSpedOffered &&
        !ATOMIC_LOAD_BOOL(&pKvsPeerConnection->pDtlsSession->isStarted) && !dtlsInStunIsActive(pKvsPeerConnection->pIceAgent->pDtlsInStun)) {
        CHK_STATUS(dtlsInStunStart(pKvsPeerConnection->pIceAgent->pDtlsInStun));
    }

    // This starts the state machine timer callback that transitions states periodically
    CHK_STATUS(iceAgentStartAgent(pKvsPeerConnection->pIceAgent, pKvsPeerConnection->remoteIceUfrag, pKvsPeerConnection->remoteIcePwd,
                                  pKvsPeerConnection->isOffer));

    // The answer settles SPED and the DTLS role for the offerer
    if (pKvsPeerConnection->isOffer) {
        CHK_STATUS(startSped(pKvsPeerConnection));
    }

    if (!pKvsPeerConnection->isOffer) {
        CHK_STATUS(setPayloadTypesFromOffer(pKvsPeerConnection->pCodecTable, pKvsPeerConnection->pRtxTable, pSessionDescription));
    }
    CHK_STATUS(setTransceiverPayloadTypes(pKvsPeerConnection->pCodecTable, pKvsPeerConnection->pRtxTable, pKvsPeerConnection->pTransceivers));

    /* Apply remote offer to transceiver directions (e.g. mark removed tracks INACTIVE) so the app sees updated state before createAnswer. */
    if (!pKvsPeerConnection->isOffer) {
        // Stores payload types for codecs that aren't recognized.
        PHashTable pUnknownCodecPayloadTypesTable = NULL;
        // Stores rtpmap information for unknown codecs.
        PHashTable pUnknownCodecRtpmapTable = NULL;
        // Bucket count is the number of m-lines in the session description, or MIN_HASH_BUCKET_COUNT, whichever is larger.
        UINT32 unknownHashTableBucketCount =
            pSessionDescription->mediaCount < MIN_HASH_BUCKET_COUNT ? MIN_HASH_BUCKET_COUNT : pSessionDescription->mediaCount;
        retStatus = hashTableCreateWithParams(unknownHashTableBucketCount, CODEC_RTPMAP_PAYLOAD_TYPES_HASH_TABLE_BUCKET_LENGTH,
                                              &pUnknownCodecPayloadTypesTable);
        if (STATUS_SUCCEEDED(retStatus)) {
            retStatus = hashTableCreateWithParams(unknownHashTableBucketCount, CODEC_RTPMAP_PAYLOAD_TYPES_HASH_TABLE_BUCKET_LENGTH,
                                                  &pUnknownCodecRtpmapTable);
        }
        if (STATUS_SUCCEEDED(retStatus)) {
            retStatus = findTransceiversByRemoteDescription(pKvsPeerConnection, pSessionDescription, pUnknownCodecPayloadTypesTable,
                                                            pUnknownCodecRtpmapTable);
        }
        CHK_LOG_ERR(hashTableFree(pUnknownCodecPayloadTypesTable));
        CHK_LOG_ERR(hashTableFree(pUnknownCodecRtpmapTable));
        CHK_STATUS(retStatus);
    }

    // Give each remote m-line's SSRC to the transceiver bound to that m-line. As answerer, that is pAnswerTransceivers.
    // As offerer, the answer mirrors our offer, which has one m-line per entry of pTransceivers.
    CHK_STATUS(setReceiversSsrc(pSessionDescription,
                                pKvsPeerConnection->isOffer ? pKvsPeerConnection->pTransceivers : pKvsPeerConnection->pAnswerTransceivers,
                                pKvsPeerConnection->pCodecTable));

    if (NULL != GETENV(DEBUG_LOG_SDP)) {
        DLOGD("REMOTE_SDP:%s\n", pSessionDescriptionInit->sdp);
    }

CleanUp:
    if (pKvsPeerConnection != NULL && pKvsPeerConnection->isOffer) {
        SAFE_MEMFREE(pKvsPeerConnection->pRemoteSessionDescription);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS createOffer(PRtcPeerConnection pPeerConnection, PRtcSessionDescriptionInit pSessionDescriptionInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PSessionDescription pSessionDescription = NULL;
    UINT32 serializeLen = 0;

    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    CHK(pKvsPeerConnection != NULL && pSessionDescriptionInit != NULL, STATUS_NULL_ARG);

    // SessionDescription is large enough structure to not define on the stack and use heap memory
    pSessionDescription = (PSessionDescription) MEMCALLOC(1, SIZEOF(SessionDescription));
    CHK(pSessionDescription != NULL, STATUS_NOT_ENOUGH_MEMORY);

    pSessionDescriptionInit->type = SDP_TYPE_OFFER;
    pKvsPeerConnection->isOffer = TRUE;
    if (pSessionDescriptionInit->useTrickleIce) {
        NULLABLE_SET_VALUE(pKvsPeerConnection->canTrickleIce, TRUE);
    }

#ifdef ENABLE_DATA_CHANNEL
    ATOMIC_STORE_BOOL(&pKvsPeerConnection->sctpIsEnabled, TRUE);
#endif

    // SPED: the answerer may check us before we have its answer; announce SPED in those responses already
    if (pKvsPeerConnection->spedEnabled && !ATOMIC_LOAD_BOOL(&pKvsPeerConnection->pDtlsSession->isStarted)) {
        CHK_STATUS(dtlsInStunStart(pKvsPeerConnection->pIceAgent->pDtlsInStun));
    }

    CHK_STATUS(setPayloadTypesForOffer(pKvsPeerConnection->pCodecTable));
    CHK_STATUS(populateSessionDescription(pKvsPeerConnection, pKvsPeerConnection->pRemoteSessionDescription, pSessionDescription));
    CHK_STATUS(serializeSessionDescription(pSessionDescription, NULL, &serializeLen));
    CHK(serializeLen <= MAX_SESSION_DESCRIPTION_INIT_SDP_LEN, STATUS_NOT_ENOUGH_MEMORY);
    CHK_STATUS(serializeSessionDescription(pSessionDescription, pSessionDescriptionInit->sdp, &serializeLen));
    // If embedded SDK acts as the viewer
    if (NULL != GETENV(DEBUG_LOG_SDP)) {
        DLOGD("LOCAL_SDP:%s", pSessionDescriptionInit->sdp);
    }
CleanUp:
    SAFE_MEMFREE(pSessionDescription);
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS createAnswer(PRtcPeerConnection pPeerConnection, PRtcSessionDescriptionInit pSessionDescriptionInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    CHK(pKvsPeerConnection != NULL && pSessionDescriptionInit != NULL, STATUS_NULL_ARG);
    CHK(pKvsPeerConnection->pRemoteSessionDescription != NULL, STATUS_PEERCONNECTION_CREATE_ANSWER_WITHOUT_REMOTE_DESCRIPTION);

    pSessionDescriptionInit->type = SDP_TYPE_ANSWER;
    pKvsPeerConnection->isOffer = FALSE;

    CHK_STATUS(peerConnectionGetCurrentLocalDescription(pPeerConnection, pSessionDescriptionInit));
    // If embedded SDK acts as the master
    if (NULL != GETENV(DEBUG_LOG_SDP)) {
        DLOGD("LOCAL_SDP:%s", pSessionDescriptionInit->sdp);
    }

    // The peer checks us as soon as it has the answer, with SPED the DTLS handshake must be ready to go along
    CHK_STATUS(startSped(pKvsPeerConnection));

    // Once answer is created, remote SDP is not needed anymore. We also clear only if
    // answer SDP is successfully created
    SAFE_MEMFREE(pKvsPeerConnection->pRemoteSessionDescription);
CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS setLocalDescription(PRtcPeerConnection pPeerConnection, PRtcSessionDescriptionInit pSessionDescriptionInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    CHK(pKvsPeerConnection != NULL && pSessionDescriptionInit != NULL, STATUS_NULL_ARG);

    CHK_STATUS(iceAgentStartGathering(pKvsPeerConnection->pIceAgent));
CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS configureTransceiverRollingBuffer(PRtcRtpTransceiver pRtcRtpTransceiver, PRtcMediaStreamTrack pRtcMediaStreamTrack,
                                         DOUBLE rollingBufferDurationSec, DOUBLE rollingBufferBitratebps)
{
    STATUS retStatus = STATUS_SUCCESS;
    PKvsRtpTransceiver pKvsRtpTransceiver = (PKvsRtpTransceiver) pRtcRtpTransceiver;
    CHK_WARN(pKvsRtpTransceiver != NULL || pRtcMediaStreamTrack != NULL, STATUS_NULL_ARG,
             "Transceiver is not created. This needs to be invoked after addTransceiver is invoked");

    CHK_STATUS(setUpRollingBufferConfigInternal(pKvsRtpTransceiver, pRtcMediaStreamTrack, rollingBufferDurationSec, rollingBufferBitratebps));
CleanUp:
    return retStatus;
}

STATUS addTransceiver(PRtcPeerConnection pPeerConnection, PRtcMediaStreamTrack pRtcMediaStreamTrack, PRtcRtpTransceiverInit pRtcRtpTransceiverInit,
                      PRtcRtpTransceiver* ppRtcRtpTransceiver)
{
    UNUSED_PARAM(pRtcRtpTransceiverInit);
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsRtpTransceiver pKvsRtpTransceiver = NULL;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;
    PJitterBuffer pJitterBuffer = NULL;
    DepayRtpPayloadFunc depayFunc;
    UINT32 clockRate = 0;
    UINT32 ssrc = (UINT32) RAND(), rtxSsrc = (UINT32) RAND();
    RTC_RTP_TRANSCEIVER_DIRECTION direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    RtcMediaStreamTrack videoTrack;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);

    if (pRtcRtpTransceiverInit != NULL) {
        if (RTC_RTP_TRANSCEIVER_DIRECTION_UNINITIALIZED < pRtcRtpTransceiverInit->direction &&
            pRtcRtpTransceiverInit->direction < RTC_RTP_TRANSCEIVER_DIRECTION_MAX) {
            direction = pRtcRtpTransceiverInit->direction;
        } else {
            DLOGW("Unknown direction: %u, defaulting to sendrecv", (UINT32) pRtcRtpTransceiverInit->direction);
        }
    }

    if (direction == RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY && pRtcMediaStreamTrack == NULL) {
        MEMSET(&videoTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(videoTrack.streamId, "myKvsVideoStream");
        STRCPY(videoTrack.trackId, "myVideoTrack");
        pRtcMediaStreamTrack = &videoTrack;
        // rollingBufferDurationSec will be DEFAULT_ROLLING_BUFFER_DURATION_IN_SECONDS
        // rollingBufferBitratebps will be DEFAULT_EXPECTED_VIDEO_BIT_RATE
    }

    switch (pRtcMediaStreamTrack->codec) {
        case RTC_CODEC_OPUS:
            depayFunc = depayOpusFromRtpPayload;
            clockRate = OPUS_CLOCKRATE;
            break;

        case RTC_CODEC_MULAW:
        case RTC_CODEC_ALAW:
            depayFunc = depayG711FromRtpPayload;
            clockRate = PCM_CLOCKRATE;
            break;

        case RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE:
            depayFunc = depayH264FromRtpPayload;
            clockRate = VIDEO_CLOCKRATE;
            break;

        case RTC_CODEC_VP8:
            depayFunc = depayVP8FromRtpPayload;
            clockRate = VIDEO_CLOCKRATE;
            break;
        case RTC_CODEC_H265:
            depayFunc = depayH265FromRtpPayload;
            clockRate = VIDEO_CLOCKRATE;
            break;

        default:
            DLOGW("[TrackID: %s, StreamID: %s, kind: %d] contains unsupported codec: %d", pRtcMediaStreamTrack->trackId,
                  pRtcMediaStreamTrack->streamId, pRtcMediaStreamTrack->kind, pRtcMediaStreamTrack->codec);
            CHK(FALSE, STATUS_NOT_IMPLEMENTED);
    }

    // TODO: Add ssrc duplicate detection here not only relying on RAND()
    CHK_STATUS(createKvsRtpTransceiver(direction, pKvsPeerConnection, ssrc, rtxSsrc, pRtcMediaStreamTrack, NULL, pRtcMediaStreamTrack->codec,
                                       &pKvsRtpTransceiver));
    CHK_STATUS(createJitterBuffer(onFrameReadyFunc, onFrameDroppedFunc, depayFunc, DEFAULT_JITTER_BUFFER_MAX_LATENCY, clockRate,
                                  (UINT64) pKvsRtpTransceiver, &pJitterBuffer));
    CHK_STATUS(kvsRtpTransceiverSetJitterBuffer(pKvsRtpTransceiver, pJitterBuffer));

    // after pKvsRtpTransceiver is successfully created, jitterBuffer will be freed by pKvsRtpTransceiver.
    pJitterBuffer = NULL;

    // Offer m-lines are emitted and remote offer m-lines are matched by walking this list from the head.
    // keepTransceiverAddOrder appends, so m-lines bind in addTransceiver() order as browsers do (RFC 8829 5.2.1, 5.10).
    // Otherwise prepend, which keeps the legacy reverse add order that existing applications may rely on.
    if (pKvsPeerConnection->keepTransceiverAddOrder) {
        CHK_STATUS(doubleListInsertItemTail(pKvsPeerConnection->pTransceivers, (UINT64) pKvsRtpTransceiver));
    } else {
        CHK_STATUS(doubleListInsertItemHead(pKvsPeerConnection->pTransceivers, (UINT64) pKvsRtpTransceiver));
    }
    *ppRtcRtpTransceiver = (PRtcRtpTransceiver) pKvsRtpTransceiver;

    CHK_STATUS(timerQueueAddTimer(pKvsPeerConnection->timerQueueHandle, RTCP_FIRST_REPORT_DELAY, TIMER_QUEUE_SINGLE_INVOCATION_PERIOD,
                                  rtcpReportsCallback, (UINT64) pKvsRtpTransceiver, &pKvsRtpTransceiver->rtcpReportsTimerId));

    pKvsRtpTransceiver = NULL;

CleanUp:
    if (pJitterBuffer != NULL) {
        CHK_LOG_ERR(freeJitterBuffer(&pJitterBuffer));
    }

    if (pKvsRtpTransceiver != NULL) {
        CHK_LOG_ERR(freeKvsRtpTransceiver(&pKvsRtpTransceiver));
    }

    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS addSupportedCodec(PRtcPeerConnection pPeerConnection, RTC_CODEC rtcCodec)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);

    if (rtcCodec == RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE) {
        CHK_STATUS(hashTablePut(pKvsPeerConnection->pCodecTable, rtcCodec, DEFAULT_PAYLOAD_H264));
    } else if (rtcCodec == RTC_CODEC_VP8) {
        CHK_STATUS(hashTablePut(pKvsPeerConnection->pCodecTable, rtcCodec, DEFAULT_PAYLOAD_VP8));
    } else if (rtcCodec == RTC_CODEC_H265) {
        CHK_STATUS(hashTablePut(pKvsPeerConnection->pCodecTable, rtcCodec, DEFAULT_PAYLOAD_H265));
    } else if (rtcCodec == RTC_CODEC_OPUS) {
        CHK_STATUS(hashTablePut(pKvsPeerConnection->pCodecTable, rtcCodec, DEFAULT_PAYLOAD_OPUS));
    } else if (rtcCodec == RTC_CODEC_MULAW) {
        CHK_STATUS(hashTablePut(pKvsPeerConnection->pCodecTable, rtcCodec, DEFAULT_PAYLOAD_MULAW));
    } else if (rtcCodec == RTC_CODEC_ALAW) {
        CHK_STATUS(hashTablePut(pKvsPeerConnection->pCodecTable, rtcCodec, DEFAULT_PAYLOAD_ALAW));
    } else {
        CHK_STATUS(hashTablePut(pKvsPeerConnection->pCodecTable, rtcCodec, 0));
    }
CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS addIceCandidate(PRtcPeerConnection pPeerConnection, PCHAR pIceCandidate)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    CHK(pKvsPeerConnection != NULL && pIceCandidate != NULL, STATUS_NULL_ARG);
    DLOGD("%s", pIceCandidate);
    iceAgentAddRemoteCandidate(pKvsPeerConnection->pIceAgent, pIceCandidate);

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS restartIce(PRtcPeerConnection pPeerConnection)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);

    /* generate new local uFrag and uPwd and clear out remote uFrag and uPwd */
    CHK_STATUS(generateJSONSafeString(pKvsPeerConnection->localIceUfrag, LOCAL_ICE_UFRAG_LEN));
    CHK_STATUS(generateJSONSafeString(pKvsPeerConnection->localIcePwd, LOCAL_ICE_PWD_LEN));
    pKvsPeerConnection->remoteIceUfrag[0] = '\0';
    pKvsPeerConnection->remoteIcePwd[0] = '\0';
    CHK_STATUS(iceAgentRestart(pKvsPeerConnection->pIceAgent, pKvsPeerConnection->localIceUfrag, pKvsPeerConnection->localIcePwd));

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS closePeerConnection(PRtcPeerConnection pPeerConnection)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;
    UINT64 startTime = GETTIME();
    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);
    CHK_LOG_ERR(dtlsSessionShutdown(pKvsPeerConnection->pDtlsSession));
    CHK_LOG_ERR(iceAgentShutdown(pKvsPeerConnection->pIceAgent));
    PROFILE_WITH_START_TIME_OBJ(startTime, pKvsPeerConnection->peerConnectionDiagnostics.closePeerConnectionTime, "Close peer connection");

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

NullableBool canTrickleIceCandidates(PRtcPeerConnection pPeerConnection)
{
    ENTERS();
    NullableBool canTrickle = {FALSE, FALSE};
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);
    if (pKvsPeerConnection != NULL) {
        canTrickle = pKvsPeerConnection->canTrickleIce;
    }

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return canTrickle;
}

STATUS initKvsWebRtc(VOID)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    CHK(!ATOMIC_LOAD_BOOL(&gKvsWebRtcInitialized), retStatus);
    DLOGI("Initializing WebRTC library...");
    SRAND(GETTIME());

    CHK(srtp_init() == srtp_err_status_ok, STATUS_SRTP_INIT_FAILED);

    // init endianness handling
    initializeEndianness();

    KVS_CRYPTO_INIT();
    LOG_GIT_HASH();

#ifdef KVS_USE_AWS_LC
    /* Emit the crypto backend banner (version, FIPS state, PQC availability)
     * once, after crypto init so FIPS self-tests have already run. */
    awsLcLogCryptoBackend();
    /* A FIPS build must not run on a non-FIPS AWS-LC. */
    CHK_STATUS(awsLcCheckFipsMode());
#endif

    SET_INSTRUMENTED_ALLOCATORS();
#ifdef ENABLE_DATA_CHANNEL
    CHK_STATUS(initSctpSession());
#endif
#ifdef ENABLE_KVS_THREADPOOL
    DLOGI("KVS WebRtc library using thread pool");
    CHK_STATUS(createWebRtcClientInstance());
    CHK_STATUS(createThreadPoolContext());
    // The thread pool enables early STUN resolution. Resolve the managed STUN hostname in the background so later
    // ICE setup can reuse cached IPv4 and IPv6 addresses for the default STUN server.
    CHK_STATUS(threadpoolContextPush(resolveStunIceServerIp, NULL));
#endif
    ATOMIC_STORE_BOOL(&gKvsWebRtcInitialized, TRUE);

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS cleanupWebRtcClientInstance()
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    // Stun object cleanup
    PWebRtcClientContext pWebRtcClientContext = getWebRtcClientInstance();

    DLOGD("Releasing webrtc client context instance from cleanupWebRtcClientInstance");
    releaseHoldOnInstance(pWebRtcClientContext);

    CHK_WARN(ATOMIC_LOAD_BOOL(&pWebRtcClientContext->isContextInitialized), STATUS_INVALID_OPERATION,
             "WebRtc context not initialized, nothing to clean up");

    ATOMIC_STORE_BOOL(&pWebRtcClientContext->isContextInitialized, FALSE);

    while (ATOMIC_LOAD(&pWebRtcClientContext->contextRefCnt) > 0) {
        DLOGV("Waiting on all references to be returned...%d", pWebRtcClientContext->contextRefCnt);
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    /* Start of handling STUN object */
    // Need this check to ensure we do not clean up the object in the next
    // step while the resolve thread is ongoing
    CHK_WARN(pWebRtcClientContext->pStunIpAddrCtx != NULL, STATUS_NULL_ARG, "Destroying STUN object without setting up");
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    SAFE_MEMFREE(pWebRtcClientContext->pStunIpAddrCtx);
    pWebRtcClientContext->pStunIpAddrCtx = NULL;
    DLOGI("Destroyed STUN IP object");
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
    /* End of handling STUN object */

    if (IS_VALID_MUTEX_VALUE(pWebRtcClientContext->stunCtxlock)) {
        MUTEX_FREE(pWebRtcClientContext->stunCtxlock);
        pWebRtcClientContext->stunCtxlock = INVALID_MUTEX_VALUE;
    }

    DLOGI("Destroyed WebRtc client context");

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS deinitKvsWebRtc(VOID)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    CHK(ATOMIC_LOAD_BOOL(&gKvsWebRtcInitialized), retStatus);

#ifdef ENABLE_DATA_CHANNEL
    deinitSctpSession();
#endif

    srtp_shutdown();

#ifdef ENABLE_KVS_THREADPOOL
    cleanupWebRtcClientInstance();
    destroyThreadPoolContext();
    DLOGI("Destroyed threadpool");
    RESET_INSTRUMENTED_ALLOCATORS();
#endif
    ATOMIC_STORE_BOOL(&gKvsWebRtcInitialized, FALSE);
CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

// Not thread safe. Ensure this function is invoked in a guarded section
static STATUS twccRollingWindowDeletion(PKvsPeerConnection pKvsPeerConnection, PRtpPacket pRtpPacket, UINT16 endingSeqNum)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT16 updatedSeqNum = 0;
    PTwccRtpPacketInfo tempTwccRtpPktInfo = NULL;
    UINT64 ageOfOldest = 0, firstRtpTime = 0;
    UINT64 twccPacketValue = 0;
    BOOL isCheckComplete = FALSE;

    CHK(pKvsPeerConnection != NULL && pRtpPacket != NULL && pKvsPeerConnection->pTwccManager != NULL, STATUS_NULL_ARG);

    updatedSeqNum = pKvsPeerConnection->pTwccManager->firstSeqNumInRollingWindow;
    do {
        // If the seqNum is not present in the hash table, it is ok. We move on to the next
        if (STATUS_SUCCEEDED(hashTableGet(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, updatedSeqNum, &twccPacketValue))) {
            tempTwccRtpPktInfo = (PTwccRtpPacketInfo) twccPacketValue;
            if (tempTwccRtpPktInfo != NULL) {
                firstRtpTime = tempTwccRtpPktInfo->localTimeKvs;
                // Would be the case if the timestamps are not monotonically increasing.
                if (pRtpPacket->sentTime >= firstRtpTime) {
                    ageOfOldest = pRtpPacket->sentTime - firstRtpTime;
                    if (ageOfOldest > TWCC_ESTIMATOR_TIME_WINDOW) {
                        // If the seqNum is not present in the hash table, move on. However, this case should not happen
                        // given this function is holding the lock and tempTwccRtpPktInfo is populated because it exists
                        if (STATUS_SUCCEEDED(hashTableRemove(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, updatedSeqNum))) {
                            SAFE_MEMFREE(tempTwccRtpPktInfo);
                        }
                        updatedSeqNum++;
                    } else {
                        isCheckComplete = TRUE;
                    }
                } else {
                    // Move to the next seqNum to check if we can remove the next one atleast
                    DLOGV("Non-monotonic timestamp detected for RTP packet seqNum %d [ts: %" PRIu64 ". Current RTP packets' ts: %" PRIu64,
                          updatedSeqNum, firstRtpTime, pRtpPacket->sentTime);
                    updatedSeqNum++;
                }
            } else {
                CHK_STATUS(hashTableRemove(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, updatedSeqNum));
                updatedSeqNum++;
            }
        } else {
            updatedSeqNum++;
        }
        // reset before next iteration
        tempTwccRtpPktInfo = NULL;
    } while (!isCheckComplete && updatedSeqNum != (UINT16) (endingSeqNum + 1));

    // Update regardless. The loop checks until current RTP packets seq number irrespective of the failure
    pKvsPeerConnection->pTwccManager->firstSeqNumInRollingWindow = updatedSeqNum;
CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS twccManagerOnPacketSent(PKvsPeerConnection pKvsPeerConnection, PRtpPacket pRtpPacket)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;
    UINT16 seqNum = 0;
    PTwccRtpPacketInfo pTwccRtpPktInfo = NULL;
    PTwccRtpPacketInfo pStaleTwccRtpPktInfo = NULL;
    UINT64 staleTwccPktInfoValue = 0;

    CHK(pKvsPeerConnection != NULL && pRtpPacket != NULL, STATUS_NULL_ARG);
    // Skip TWCC tracking if no callback is set to consume the results
    CHK((pKvsPeerConnection->onSenderBandwidthEstimation != NULL || pKvsPeerConnection->onPeerCongestionFeedback != NULL ||
         pKvsPeerConnection->onTwccFeedbackReceived != NULL) &&
            pKvsPeerConnection->pTwccManager != NULL,
        STATUS_SUCCESS);
    CHK(TWCC_EXT_PROFILE == pRtpPacket->header.extensionProfile, STATUS_SUCCESS);

    MUTEX_LOCK(pKvsPeerConnection->twccLock);
    locked = TRUE;

    CHK((pTwccRtpPktInfo = MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo))) != NULL, STATUS_NOT_ENOUGH_MEMORY);

    pTwccRtpPktInfo->packetSize = pRtpPacket->payloadLength;
    pTwccRtpPktInfo->localTimeKvs = pRtpPacket->sentTime;
    pTwccRtpPktInfo->remoteTimeKvs = TWCC_PACKET_LOST_TIME;
    seqNum = TWCC_SEQNUM(pRtpPacket->header.extensionPayload);

    // hashTableUpsert overwrites the stored pointer without freeing it, so free any existing entry
    // first. A seqNum that is still in the table is reported again when a NACKed packet is
    // retransmitted, and when the transport wide sequence number wraps every 65536 packets onto an
    // entry the rolling window has not evicted. Each of those would otherwise leak one TwccRtpPacketInfo.
    if (STATUS_SUCCEEDED(hashTableGet(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, seqNum, &staleTwccPktInfoValue))) {
        pStaleTwccRtpPktInfo = (PTwccRtpPacketInfo) staleTwccPktInfoValue;
        SAFE_MEMFREE(pStaleTwccRtpPktInfo);
    }
    CHK_STATUS(hashTableUpsert(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, seqNum, (UINT64) pTwccRtpPktInfo));

    // Ensure twccRollingWindowDeletion is run in a guarded section
    CHK_STATUS(twccRollingWindowDeletion(pKvsPeerConnection, pRtpPacket, seqNum));
CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->twccLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS peerConnectionUpdateIceServers(PRtcPeerConnection pPeerConnection, PRtcIceServer pIceServers, UINT32 iceServersCount)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    CHK(pKvsPeerConnection != NULL && pIceServers != NULL, STATUS_NULL_ARG);
    CHK(iceServersCount > 0, STATUS_INVALID_ARG);

    DLOGI("Updating peer connection with %u new ICE servers", iceServersCount);

    /*
     * Dynamic ICE server update:
     * - Add new ICE servers to the ICE agent
     * - For TURN servers, new relay candidates will be created automatically
     * - New candidates will be gathered and made available for connectivity checks
     * - This enables progressive ICE server delivery without disrupting existing connections
     */
    CHK_STATUS(iceAgentAddIceServers(pKvsPeerConnection->pIceAgent, pIceServers, iceServersCount));

    DLOGI("Successfully updated peer connection ICE servers");

CleanUp:
    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

STATUS peerConnectionGetMetrics(PRtcPeerConnection pPeerConnection, PPeerConnectionMetrics pPeerConnectionMetrics)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;
    PWebRtcClientContext pWebRtcClientContext = getWebRtcClientInstance();

    CHK(pKvsPeerConnection != NULL && pPeerConnectionMetrics != NULL, STATUS_NULL_ARG);
    if (pPeerConnectionMetrics->version > PEER_CONNECTION_METRICS_CURRENT_VERSION) {
        DLOGW("Peer connection metrics object version invalid..setting to highest default version %d", PEER_CONNECTION_METRICS_CURRENT_VERSION);
        pPeerConnectionMetrics->version = PEER_CONNECTION_METRICS_CURRENT_VERSION;
    }
#ifdef ENABLE_KVS_THREADPOOL
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    if (pWebRtcClientContext->isContextInitialized) {
        if (pWebRtcClientContext->pStunIpAddrCtx->isIpInitialized) {
            pPeerConnectionMetrics->peerConnectionStats.stunDnsResolutionTime = pWebRtcClientContext->pStunIpAddrCtx->stunDnsResolutionTime;
        }
    }
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
#endif

    pPeerConnectionMetrics->peerConnectionStats.peerConnectionCreationTime = pKvsPeerConnection->peerConnectionDiagnostics.peerConnectionCreationTime;
    pPeerConnectionMetrics->peerConnectionStats.dtlsSessionSetupTime = pKvsPeerConnection->peerConnectionDiagnostics.dtlsSessionSetupTime;
    pPeerConnectionMetrics->peerConnectionStats.iceHolePunchingTime = pKvsPeerConnection->peerConnectionDiagnostics.iceHolePunchingTime;
    // Cannot record these 2 in here because peer connection object would become NULL after clearing. Need another strategy
    pPeerConnectionMetrics->peerConnectionStats.closePeerConnectionTime = pKvsPeerConnection->peerConnectionDiagnostics.closePeerConnectionTime;
    pPeerConnectionMetrics->peerConnectionStats.freePeerConnectionTime = pKvsPeerConnection->peerConnectionDiagnostics.freePeerConnectionTime;
CleanUp:
    releaseHoldOnInstance(pWebRtcClientContext);
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS iceAgentGetMetrics(PRtcPeerConnection pPeerConnection, PKvsIceAgentMetrics pKvsIceAgentMetrics)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;
    CHK(pKvsPeerConnection != NULL && pKvsIceAgentMetrics != NULL, STATUS_NULL_ARG);

    if (pKvsIceAgentMetrics->version > ICE_AGENT_METRICS_CURRENT_VERSION) {
        DLOGW("ICE agent metrics object version invalid..setting to highest default version %d", PEER_CONNECTION_METRICS_CURRENT_VERSION);
        pKvsIceAgentMetrics->version = ICE_AGENT_METRICS_CURRENT_VERSION;
    }
    CHK_STATUS(getIceAgentStats(pKvsPeerConnection->pIceAgent, pKvsIceAgentMetrics));
CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS setOnTwccFeedbackReceived(PRtcPeerConnection pPeerConnection, UINT64 customData, RtcOnTwccFeedbackReceived onTwccFbReceived)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;
    BOOL locked = FALSE;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);
    CHK_ERR(IS_VALID_MUTEX_VALUE(pKvsPeerConnection->twccLock), STATUS_INVALID_OPERATION,
            "TWCC is not enabled; enable sender-side bandwidth estimation to use this callback");

    MUTEX_LOCK(pKvsPeerConnection->twccLock);
    locked = TRUE;
    pKvsPeerConnection->onTwccFeedbackReceivedCustomData = customData;
    pKvsPeerConnection->onTwccFeedbackReceived = onTwccFbReceived;

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->twccLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS setOnPeerCongestionFeedbackFn(PRtcPeerConnection pPeerConnection, UINT64 customData, RtcOnPeerCongestionFeedback onPeerCongestionFeedback)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;
    BOOL locked = FALSE;

    CHK(pKvsPeerConnection != NULL, STATUS_NULL_ARG);
    CHK_ERR(IS_VALID_MUTEX_VALUE(pKvsPeerConnection->twccLock), STATUS_INVALID_OPERATION,
            "TWCC is not enabled; enable sender-side bandwidth estimation to use this callback");

    MUTEX_LOCK(pKvsPeerConnection->twccLock);
    locked = TRUE;
    pKvsPeerConnection->onPeerCongestionFeedbackCustomData = customData;
    pKvsPeerConnection->onPeerCongestionFeedback = onPeerCongestionFeedback;

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pKvsPeerConnection->twccLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}
