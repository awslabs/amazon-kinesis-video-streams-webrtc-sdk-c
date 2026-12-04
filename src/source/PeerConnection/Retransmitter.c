#define LOG_CLASS "Retransmitter"

#include "../Include_i.h"

STATUS createRetransmitter(UINT32 seqNumListLen, UINT32 validIndexListLen, PRetransmitter* ppRetransmitter)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PRetransmitter pRetransmitter = MEMALLOC(SIZEOF(Retransmitter) + SIZEOF(UINT16) * seqNumListLen + SIZEOF(UINT64) * validIndexListLen);
    CHK(pRetransmitter != NULL, STATUS_NOT_ENOUGH_MEMORY);
    pRetransmitter->sequenceNumberList = (PUINT16) (pRetransmitter + 1);
    pRetransmitter->seqNumListLen = seqNumListLen;
    pRetransmitter->validIndexList = (PUINT64) (pRetransmitter->sequenceNumberList + seqNumListLen);
    pRetransmitter->validIndexListLen = validIndexListLen;

CleanUp:
    if (STATUS_FAILED(retStatus) && pRetransmitter != NULL) {
        freeRetransmitter(&pRetransmitter);
        pRetransmitter = NULL;
    }
    if (ppRetransmitter != NULL) {
        *ppRetransmitter = pRetransmitter;
    }
    LEAVES();
    return retStatus;
}

STATUS freeRetransmitter(PRetransmitter* ppRetransmitter)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;

    CHK(ppRetransmitter != NULL, STATUS_NULL_ARG);
    SAFE_MEMFREE(*ppRetransmitter);
CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

// Put a packet taken out with rollingBufferExtractData() back at the index it came from. If that slot has been
// evicted in the meantime the packet is no longer buffered, so it is freed here. *ppRtpPacket is NULL on success.
static STATUS putBackPacketToRollingBuffer(PRtpRollingBuffer pRtpRollingBuffer, UINT64 index, PRtpPacket* ppRtpPacket)
{
    STATUS retStatus = rollingBufferInsertData(pRtpRollingBuffer->pRollingBuffer, index, (UINT64) *ppRtpPacket);

    if (retStatus == STATUS_ROLLING_BUFFER_NOT_IN_RANGE) {
        DLOGS("Retransmit STATUS_ROLLING_BUFFER_NOT_IN_RANGE free %lu by self", (*ppRtpPacket)->header.sequenceNumber);
        freeRtpPacket(ppRtpPacket);
        retStatus = STATUS_SUCCESS;
    } else if (STATUS_SUCCEEDED(retStatus)) {
        DLOGS("Retransmit add back to rolling %lu", (*ppRtpPacket)->header.sequenceNumber);
        *ppRtpPacket = NULL;
    }

    return retStatus;
}

STATUS resendPacketOnNack(PRtcpPacket pRtcpPacket, PKvsPeerConnection pKvsPeerConnection)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    UINT32 senderSsrc = 0, receiverSsrc = 0;
    UINT32 filledLen = 0, validIndexListLen = 0;
    PKvsRtpTransceiver pSenderTranceiver = NULL;
    UINT64 item, index;
    UINT32 rtxTwccExtPayload = 0;
    STATUS tmpStatus = STATUS_SUCCESS;
    PRtpPacket pRtpPacket = NULL, pRtxRtpPacket = NULL, pSentPacket = NULL;
    PRetransmitter pRetransmitter = NULL;
    SIZE_T packedPayloadTypes;
    UINT8 payloadType, rtxPayloadType;
    UINT16 twccExtId = 0;
    // stats
    UINT32 retransmittedPacketsSent = 0, retransmittedBytesSent = 0, nackCount = 0;

    CHK(pKvsPeerConnection != NULL && pRtcpPacket != NULL, STATUS_NULL_ARG);
    CHK_STATUS(rtcpNackListGet(pRtcpPacket->payload, pRtcpPacket->payloadLength, &senderSsrc, &receiverSsrc, NULL, &filledLen));

    tmpStatus = findTransceiverBySsrc(pKvsPeerConnection, &pSenderTranceiver, receiverSsrc);
    if (STATUS_NOT_FOUND == tmpStatus) {
        CHK_STATUS_ERR(findTransceiverBySsrc(pKvsPeerConnection, &pSenderTranceiver, senderSsrc), STATUS_RTCP_INPUT_SSRC_INVALID,
                       "Receiving NACK for non existing ssrcs: senderSsrc %lu receiverSsrc %lu", senderSsrc, receiverSsrc);
    }
    CHK_STATUS(tmpStatus);

    pRetransmitter = pSenderTranceiver->sender.retransmitter;
    // TODO it is not very clear from the spec whether nackCount is number of packets received or number of rtp packets lost reported in nack packets
    nackCount++;

    CHK_ERR(pRetransmitter != NULL, STATUS_INVALID_OPERATION,
            "Sender re-transmitter is not created successfully for an existing ssrcs: senderSsrc %lu receiverSsrc %lu", senderSsrc, receiverSsrc);

    // Re-negotiation (signaling thread) rewrites the sender payload types while this runs on
    // the RTCP thread; take one consistent snapshot (see Rtp.h).
    packedPayloadTypes = ATOMIC_LOAD(&pSenderTranceiver->atomicSenderPayloadTypes);
    payloadType = KVS_RTP_TRANSCEIVER_UNPACK_PAYLOAD_TYPE(packedPayloadTypes);
    rtxPayloadType = KVS_RTP_TRANSCEIVER_UNPACK_RTX_PAYLOAD_TYPE(packedPayloadTypes);
    twccExtId = (UINT16) ATOMIC_LOAD(&pKvsPeerConnection->twccExtId);

    filledLen = pRetransmitter->seqNumListLen;
    CHK_STATUS(rtcpNackListGet(pRtcpPacket->payload, pRtcpPacket->payloadLength, &senderSsrc, &receiverSsrc, pRetransmitter->sequenceNumberList,
                               &filledLen));
    validIndexListLen = pRetransmitter->validIndexListLen;
    CHK_STATUS(rtpRollingBufferGetValidSeqIndexList(pSenderTranceiver->sender.packetBuffer, pRetransmitter->sequenceNumberList, filledLen,
                                                    pRetransmitter->validIndexList, &validIndexListLen));
    for (index = 0; index < validIndexListLen; index++) {
        retStatus = rollingBufferExtractData(pSenderTranceiver->sender.packetBuffer->pRollingBuffer, pRetransmitter->validIndexList[index], &item);
        pRtpPacket = (PRtpPacket) item;
        CHK(retStatus == STATUS_SUCCESS, retStatus);

        if (pRtpPacket != NULL && pRtpPacket->header.sequenceNumber != GET_UINT16_SEQ_NUM(pRetransmitter->validIndexList[index])) {
            // A rolling buffer index is the packet's extended sequence number (see RtpRollingBuffer.h). A slot holding
            // another packet means the buffer is out of step with the sender's sequence numbers, and resending it would
            // put a packet the receiver did not ask for on the wire. Put it back and skip it. Once out of step the buffer
            // stays that way, so this runs for every NACKed packet: log at debug level.
            DLOGD("Retransmit skipped: rolling buffer index %" PRIu64 " holds seq %u", pRetransmitter->validIndexList[index],
                  pRtpPacket->header.sequenceNumber);
            CHK_STATUS(putBackPacketToRollingBuffer(pSenderTranceiver->sender.packetBuffer, pRetransmitter->validIndexList[index], &pRtpPacket));
            continue;
        }

        if (pRtpPacket != NULL) {
            if (payloadType == rtxPayloadType) {
                // RTX was not negotiated for this codec: fall back to resending the original packet as-is on the
                // original SSRC/PT (not RFC 4588 RTX). See setTransceiverPayloadTypes() for the negotiation-time log.
                DLOGS("Retransmit fallback (no RTX) for ssrc %lu seq %lu pt %u", pRtpPacket->header.ssrc, pRtpPacket->header.sequenceNumber,
                      payloadType);
                retStatus = iceAgentSendPacket(pKvsPeerConnection->pIceAgent, pRtpPacket->pRawPacket, pRtpPacket->rawPacketLength);
            } else {
                // Allocate a fresh transport wide sequence number for the retransmission instead of
                // letting it inherit the original packet's. Only do so when the original carries the
                // TWCC extension: a number taken here but never sent would be reported as lost.
                rtxTwccExtPayload = 0;
                if (twccExtId != 0 && pRtpPacket->header.extension && pRtpPacket->header.extensionProfile == TWCC_EXT_PROFILE) {
                    rtxTwccExtPayload = TWCC_PAYLOAD(twccExtId, (UINT16) ATOMIC_INCREMENT(&pKvsPeerConnection->transportWideSequenceNumber));
                }
                CHK_STATUS(constructRetransmitRtpPacketFromBytes(pRtpPacket->pRawPacket, pRtpPacket->rawPacketLength,
                                                                 pSenderTranceiver->sender.rtxSequenceNumber, rtxPayloadType,
                                                                 pSenderTranceiver->sender.rtxSsrc, rtxTwccExtPayload, &pRtxRtpPacket));
                pSenderTranceiver->sender.rtxSequenceNumber++;
                retStatus = writeRtpPacket(pKvsPeerConnection, pRtxRtpPacket);
            }
            // resendPacket. Stats and TWCC use the packet that went out: the RTX packet, or the original on the fallback path.
            pSentPacket = (pRtxRtpPacket != NULL) ? pRtxRtpPacket : pRtpPacket;
            if (STATUS_SUCCEEDED(retStatus)) {
                pSentPacket->sentTime = GETTIME();
                retransmittedPacketsSent++;
                retransmittedBytesSent += pSentPacket->rawPacketLength - RTP_HEADER_LEN(pSentPacket);
                DLOGV("Resent packet ssrc %lu seq %lu succeeded", pRtpPacket->header.ssrc, pRtpPacket->header.sequenceNumber);
                twccManagerOnPacketSent(pKvsPeerConnection, pSentPacket);
            } else {
                DLOGV("Resent packet ssrc %lu seq %lu failed 0x%08x", pRtpPacket->header.ssrc, pRtpPacket->header.sequenceNumber, retStatus);
            }
            CHK_STATUS(putBackPacketToRollingBuffer(pSenderTranceiver->sender.packetBuffer, pRetransmitter->validIndexList[index], &pRtpPacket));
            freeRtpPacket(&pRtxRtpPacket);
        }
    }

CleanUp:
    if (pSenderTranceiver != NULL) {
        MUTEX_LOCK(pSenderTranceiver->statsLock);
        pSenderTranceiver->outboundStats.nackCount += nackCount;
        pSenderTranceiver->outboundStats.retransmittedPacketsSent += retransmittedPacketsSent;
        pSenderTranceiver->outboundStats.retransmittedBytesSent += retransmittedBytesSent;
        MUTEX_UNLOCK(pSenderTranceiver->statsLock);
    } else {
        DLOGD("Retransmit pSenderTranceiver is NULL");
    }

    CHK_LOG_ERR(retStatus);
    if (pRtpPacket != NULL) {
        // free the packet as it is not put back into rolling buffer
        freeRtpPacket(&pRtpPacket);
        pRtpPacket = NULL;
    }

    LEAVES();
    return retStatus;
}
