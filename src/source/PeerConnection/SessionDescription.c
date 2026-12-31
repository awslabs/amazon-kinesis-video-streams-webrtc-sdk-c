#define LOG_CLASS "SessionDescription"
#include "../Include_i.h"

// Case-insensitive string contains
// Finds the first occurrence of the substring needle in the string haystack.
// The terminating null bytes are not compared.
PCHAR STRCASESTR(PCHAR haystack, PCHAR needle)
{
    if (haystack == NULL || needle == NULL) {
        return NULL;
    }

    UINT32 needleLen = STRLEN(needle);
    if (needleLen == 0) {
        return haystack;
    }

    PCHAR p = haystack;
    while (*p != '\0') {
        if (STRNCMPI(p, needle, needleLen) == 0) {
            return p;
        }
        p++;
    }
    return NULL;
}

STATUS serializeSessionDescriptionInit(PRtcSessionDescriptionInit pSessionDescriptionInit, PCHAR sessionDescriptionJSON,
                                       PUINT32 sessionDescriptionJSONLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PCHAR curr, tail, next;
    UINT32 lineLen, inputSize = 0, amountWritten;

    // NOTE: sessionDescriptionJSON can be NULL. In this case, no writing is actually done,
    // but the size that it would have written is returned.
    CHK(pSessionDescriptionInit != NULL && sessionDescriptionJSONLen != NULL, STATUS_NULL_ARG);

    inputSize = *sessionDescriptionJSONLen;
    *sessionDescriptionJSONLen = 0;

    amountWritten =
        SNPRINTF(sessionDescriptionJSON, sessionDescriptionJSON == NULL ? 0 : inputSize - *sessionDescriptionJSONLen,
                 SESSION_DESCRIPTION_INIT_TEMPLATE_HEAD, pSessionDescriptionInit->type == SDP_TYPE_OFFER ? SDP_OFFER_VALUE : SDP_ANSWER_VALUE);
    CHK(sessionDescriptionJSON == NULL || ((inputSize - *sessionDescriptionJSONLen) >= amountWritten), STATUS_BUFFER_TOO_SMALL);
    *sessionDescriptionJSONLen += amountWritten;

    curr = pSessionDescriptionInit->sdp;
    tail = pSessionDescriptionInit->sdp + STRLEN(pSessionDescriptionInit->sdp);

    while ((next = STRNCHR(curr, (UINT32) (tail - curr), '\n')) != NULL) {
        lineLen = (UINT32) (next - curr);

        if (lineLen > 0 && curr[lineLen - 1] == '\r') {
            lineLen--;
        }

        if (sessionDescriptionJSON == NULL) {
            amountWritten = SNPRINTF(NULL, 0, "%*.*s%s", (int) lineLen, (int) lineLen, curr, SESSION_DESCRIPTION_INIT_LINE_ENDING);
        } else {
            amountWritten = SNPRINTF(sessionDescriptionJSON + *sessionDescriptionJSONLen, inputSize - *sessionDescriptionJSONLen, "%*.*s%s",
                                     (int) lineLen, (int) lineLen, curr, SESSION_DESCRIPTION_INIT_LINE_ENDING);
        }
        CHK(sessionDescriptionJSON == NULL || ((inputSize - *sessionDescriptionJSONLen) >= amountWritten), STATUS_BUFFER_TOO_SMALL);

        *sessionDescriptionJSONLen += amountWritten;
        curr = next + 1;
    }

    if (sessionDescriptionJSON == NULL) {
        amountWritten = SNPRINTF(NULL, 0, SESSION_DESCRIPTION_INIT_TEMPLATE_TAIL);
    } else {
        amountWritten = SNPRINTF(sessionDescriptionJSON + *sessionDescriptionJSONLen, inputSize - *sessionDescriptionJSONLen,
                                 SESSION_DESCRIPTION_INIT_TEMPLATE_TAIL);
    }
    CHK(sessionDescriptionJSON == NULL || ((inputSize - *sessionDescriptionJSONLen) >= amountWritten), STATUS_BUFFER_TOO_SMALL);
    *sessionDescriptionJSONLen += (amountWritten + 1); // NULL terminator

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS deserializeSessionDescriptionInit(PCHAR sessionDescriptionJSON, UINT32 sessionDescriptionJSONLen,
                                         PRtcSessionDescriptionInit pSessionDescriptionInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    jsmntok_t tokens[MAX_JSON_TOKEN_COUNT];
    jsmn_parser parser;
    INT32 i, j, tokenCount, lineLen;
    PCHAR curr, next, tail;

    CHK(pSessionDescriptionInit != NULL && sessionDescriptionJSON != NULL, STATUS_NULL_ARG);
    MEMSET(pSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));

    jsmn_init(&parser);

    tokenCount = jsmn_parse(&parser, sessionDescriptionJSON, sessionDescriptionJSONLen, tokens, ARRAY_SIZE(tokens));
    CHK(tokenCount > 1, STATUS_INVALID_API_CALL_RETURN_JSON);
    CHK(tokens[0].type == JSMN_OBJECT, STATUS_SESSION_DESCRIPTION_INIT_NOT_OBJECT);

    for (i = 1; i < tokenCount; i += 2) {
        if (STRNCMP(SDP_TYPE_KEY, sessionDescriptionJSON + tokens[i].start, ARRAY_SIZE(SDP_TYPE_KEY) - 1) == 0) {
            if (STRNCMP(SDP_OFFER_VALUE, sessionDescriptionJSON + tokens[i + 1].start, ARRAY_SIZE(SDP_OFFER_VALUE) - 1) == 0) {
                pSessionDescriptionInit->type = SDP_TYPE_OFFER;
            } else if (STRNCMP(SDP_ANSWER_VALUE, sessionDescriptionJSON + tokens[i + 1].start, ARRAY_SIZE(SDP_ANSWER_VALUE) - 1) == 0) {
                pSessionDescriptionInit->type = SDP_TYPE_ANSWER;
            } else {
                CHK(FALSE, STATUS_SESSION_DESCRIPTION_INIT_INVALID_TYPE);
            }
        } else if (STRNCMP(SDP_KEY, sessionDescriptionJSON + tokens[i].start, ARRAY_SIZE(SDP_KEY) - 1) == 0) {
            UINT32 sdpTokenLen = tokens[i + 1].end - tokens[i + 1].start;
            if (sdpTokenLen > MAX_SESSION_DESCRIPTION_INIT_SDP_LEN) {
                DLOGE("Received SDP size (%u bytes) exceeds configured MAX_SESSION_DESCRIPTION_INIT_SDP_LEN (%u bytes). "
                      "Increase KVS_SIGNALING_MESSAGE_LEN in CMake to accommodate larger SDPs.",
                      sdpTokenLen, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
                CHK(FALSE, STATUS_SESSION_DESCRIPTION_INIT_MAX_SDP_LEN_EXCEEDED);
            }
            curr = sessionDescriptionJSON + tokens[i + 1].start;
            tail = sessionDescriptionJSON + tokens[i + 1].end;
            j = 0;

            // Unescape carriage return and line feed characters. The SDP that we receive at this point is in
            // JSON format, meaning that carriage return and line feed characters are escaped. So, to represent
            // these characters, a single escape character is prepended to each of them.
            //
            // When we store the sdp in memory, we want to recover the original format, without the escape characters.
            //
            // For example:
            //     \r becomes '\' and 'r'
            //     \n becomes '\' and 'n'
            while ((next = STRNSTR(curr, SESSION_DESCRIPTION_INIT_LINE_ENDING_WITHOUT_CR, tail - curr)) != NULL) {
                lineLen = (INT32) (next - curr);

                // Check if the SDP format is using \r\n or \n separator.
                // There are escape characters before \n and \r, so we need to move back 1 more character
                if (lineLen > 1 && curr[lineLen - 2] == '\\' && curr[lineLen - 1] == 'r') {
                    lineLen -= 2;
                }

                MEMCPY((pSessionDescriptionInit->sdp) + j, curr, lineLen * SIZEOF(CHAR));
                // Since we're adding 2 characters to the line, \r and \n (SDP record is separated by crlf),
                // we need to add 2 to the serialized line so that the next iteration will not overwrite
                // these 2 characters.
                j += (lineLen + 2);
                pSessionDescriptionInit->sdp[j - 2] = '\r';
                pSessionDescriptionInit->sdp[j - 1] = '\n';

                curr = next + 2;
            }
        }
    }

    CHK(pSessionDescriptionInit->sdp[0] != '\0', STATUS_SESSION_DESCRIPTION_INIT_MISSING_SDP);
    CHK(pSessionDescriptionInit->type != 0, STATUS_SESSION_DESCRIPTION_INIT_MISSING_TYPE);

CleanUp:

    LEAVES();
    return retStatus;
}

/*
 * Populate map with PayloadTypes if we are offering
 */
STATUS setPayloadTypesForOffer(PHashTable codecTable)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_MULAW, DEFAULT_PAYLOAD_MULAW));
    CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_ALAW, DEFAULT_PAYLOAD_ALAW));
    CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_VP8, DEFAULT_PAYLOAD_VP8));
    CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_OPUS, DEFAULT_PAYLOAD_OPUS));
    CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, DEFAULT_PAYLOAD_H264));
    CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_H265, DEFAULT_PAYLOAD_H265));

CleanUp:
    return retStatus;
}

/*
 * Populate map with PayloadTypes for codecs a KvsPeerConnection has enabled.
 *
 * Precondition: !pKvsPeerConnection->isOffer
 */
STATUS setPayloadTypesFromOffer(PHashTable codecTable, PHashTable rtxTable, PSessionDescription pSessionDescription)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PSdpMediaDescription pMediaDescription = NULL;
    UINT16 currentAttribute;
    UINT16 currentMedia;
    PCHAR attributeValue, end;
    UINT64 parsedPayloadType, hashmapPayloadType, fmtpVal, aptVal;
    UINT16 aptFmtpVals[MAX_SDP_FMTP_VALUES];
    UINT16 aptFmtVal;
    BOOL supportCodec;
    UINT32 tokenLen, i, aptFmtpValCount;
    PCHAR fmtp;
    UINT64 fmtpScore, bestFmtpScore;

    CHK(codecTable != NULL && rtxTable != NULL && pSessionDescription != NULL, STATUS_NULL_ARG);

    for (currentMedia = 0; currentMedia < pSessionDescription->mediaCount; currentMedia++) {
        pMediaDescription = &(pSessionDescription->mediaDescriptions[currentMedia]);
        aptFmtpValCount = 0;
        bestFmtpScore = 0;
        attributeValue = pMediaDescription->mediaName;
        do {
            if ((end = STRCHR(attributeValue, ' ')) != NULL) {
                tokenLen = (end - attributeValue);
            } else {
                tokenLen = STRLEN(attributeValue);
            }

            if (STRNCMP(DEFAULT_PAYLOAD_MULAW_STR, attributeValue, tokenLen) == 0) {
                CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_MULAW, DEFAULT_PAYLOAD_MULAW));
            } else if (STRNCMP(DEFAULT_PAYLOAD_ALAW_STR, attributeValue, tokenLen) == 0) {
                CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_ALAW, DEFAULT_PAYLOAD_ALAW));
            }

            if (end != NULL) {
                attributeValue = end + 1;
            }
        } while (end != NULL);

        for (currentAttribute = 0; currentAttribute < pMediaDescription->mediaAttributesCount; currentAttribute++) {
            attributeValue = pMediaDescription->sdpAttributes[currentAttribute].attributeValue;
            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_H265, &supportCodec));
            if (supportCodec && (end = STRSTR(attributeValue, H265_VALUE)) != NULL) {
                CHK_STATUS(STRTOUI64(attributeValue, end - 1, 10, &parsedPayloadType));
                DLOGV("Found H265 payload type %" PRId64 ".", parsedPayloadType);
                CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_H265, parsedPayloadType));
            }
            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, &supportCodec));
            if (supportCodec && (end = STRSTR(attributeValue, H264_VALUE)) != NULL) {
                CHK_STATUS(STRTOUI64(attributeValue, end - 1, 10, &parsedPayloadType));
                fmtp = fmtpForPayloadType(parsedPayloadType, pSessionDescription);
                fmtpScore = getH264FmtpScore(fmtp);
                // When there's no match, the last fmtp will be chosen. This will allow us to not break existing customers who might be using
                // flexible decoders which can infer the video profile from the SPS header.
                if (fmtpScore >= bestFmtpScore) {
                    DLOGV("Found H264 payload type %" PRId64 " with score %lu: %s", parsedPayloadType, fmtpScore, fmtp ? fmtp : "NULL");
                    CHK_STATUS(
                        hashTableUpsert(codecTable, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, parsedPayloadType));
                    bestFmtpScore = fmtpScore;
                }
            }

            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_OPUS, &supportCodec));
            if (supportCodec && (end = STRSTR(attributeValue, OPUS_VALUE)) != NULL) {
                CHK_STATUS(STRTOUI64(attributeValue, end - 1, 10, &parsedPayloadType));
                CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_OPUS, parsedPayloadType));
            }

            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_VP8, &supportCodec));
            if (supportCodec && (end = STRSTR(attributeValue, VP8_VALUE)) != NULL) {
                CHK_STATUS(STRTOUI64(attributeValue, end - 1, 10, &parsedPayloadType));
                CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_VP8, parsedPayloadType));
            }

            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_MULAW, &supportCodec));
            if (supportCodec && (end = STRSTR(attributeValue, MULAW_VALUE)) != NULL) {
                CHK_STATUS(STRTOUI64(attributeValue, end - 1, 10, &parsedPayloadType));
                CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_MULAW, parsedPayloadType));
            }

            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_ALAW, &supportCodec));
            if (supportCodec && (end = STRSTR(attributeValue, ALAW_VALUE)) != NULL) {
                CHK_STATUS(STRTOUI64(attributeValue, end - 1, 10, &parsedPayloadType));
                CHK_STATUS(hashTableUpsert(codecTable, RTC_CODEC_ALAW, parsedPayloadType));
            }

            if ((end = STRSTR(attributeValue, RTX_CODEC_VALUE)) != NULL) {
                CHK_STATUS(STRTOUI64(end + STRLEN(RTX_CODEC_VALUE), NULL, 10, &parsedPayloadType));
                if ((end = STRCHR(attributeValue, ' ')) != NULL) {
                    CHK_STATUS(STRTOUI64(attributeValue, end, 10, &fmtpVal));
                    CHK_ERR(aptFmtpValCount < ARRAY_SIZE(aptFmtpVals), STATUS_SESSION_DESCRIPTION_RTX_MAPPING_MAX_EXCEEDED,
                            "Media section %u has more than %u RTX apt mappings", currentMedia, (UINT32) ARRAY_SIZE(aptFmtpVals));
                    DLOGV("Found RTX payload type %" PRIu64 " with apt %" PRIu64 " in media section %u", fmtpVal, parsedPayloadType, currentMedia);
                    aptFmtpVals[aptFmtpValCount++] = (UINT32) ((fmtpVal << 8u) | parsedPayloadType);
                }
            }
        }

        for (i = 0; i < aptFmtpValCount; i++) {
            aptFmtVal = aptFmtpVals[i];
            fmtpVal = aptFmtVal >> 8u;
            aptVal = aptFmtVal & 0xFFu;

            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_H265, &supportCodec));
            if (supportCodec) {
                CHK_STATUS(hashTableGet(codecTable, RTC_CODEC_H265, &hashmapPayloadType));
                if (aptVal == hashmapPayloadType) {
                    CHK_STATUS(hashTableUpsert(rtxTable, RTC_RTX_CODEC_H265, fmtpVal));
                    DLOGV("h265 found apt type %" PRId64 " for fmtp %" PRId64, aptVal, fmtpVal);
                }
            }

            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, &supportCodec));
            if (supportCodec) {
                CHK_STATUS(hashTableGet(codecTable, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, &hashmapPayloadType));
                if (aptVal == hashmapPayloadType) {
                    CHK_STATUS(hashTableUpsert(rtxTable, RTC_RTX_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, fmtpVal));
                    DLOGV("found apt type %" PRId64 " for fmtp %" PRId64, aptVal, fmtpVal);
                }
            }

            CHK_STATUS(hashTableContains(codecTable, RTC_CODEC_VP8, &supportCodec));
            if (supportCodec) {
                CHK_STATUS(hashTableGet(codecTable, RTC_CODEC_VP8, &hashmapPayloadType));
                if (aptVal == hashmapPayloadType) {
                    CHK_STATUS(hashTableUpsert(rtxTable, RTC_RTX_CODEC_VP8, fmtpVal));
                }
            }
        }
    }

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

// Map the media codec to its RTX-table key.
// The rtxTable is keyed by the RTX codec enum (RTC_RTX_CODEC_*), which does NOT share the same
// numbering as the media codec enum (RTC_CODEC_*): e.g. H265 is RTC_CODEC_H265 (7) but
// RTC_RTX_CODEC_H265 (3), and VP8 is RTC_CODEC_VP8 (3) but RTC_RTX_CODEC_VP8 (2).
STATUS getRtxCodecKeyForCodec(RTC_CODEC codec, PUINT64 pRtxCodecKey)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pRtxCodecKey != NULL, STATUS_NULL_ARG);

    switch (codec) {
        case RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE:
            *pRtxCodecKey = RTC_RTX_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
            break;
        case RTC_CODEC_VP8:
            *pRtxCodecKey = RTC_RTX_CODEC_VP8;
            break;
        case RTC_CODEC_H265:
            *pRtxCodecKey = RTC_RTX_CODEC_H265;
            break;
        default:
            CHK_ERR(FALSE, STATUS_SESSION_DESCRIPTION_CODEC_NOT_MAPPED_TO_RTX, "No RTX codec mapping for codec %u", codec);
    }

CleanUp:
    LEAVES();
    return retStatus;
}

STATUS setTransceiverPayloadTypes(PHashTable codecTable, PHashTable rtxTable, PDoubleList pTransceivers)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    PKvsRtpTransceiver pKvsRtpTransceiver;
    UINT64 data;
    UINT64 rtxCodecKey;

    // Loop over Transceivers and set the payloadType (which what we got from the other side)
    // If a codec we want to send wasn't supported by the other return an error
    CHK_STATUS(doubleListGetHeadNode(pTransceivers, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pCurNode = pCurNode->pNext;
        pKvsRtpTransceiver = (PKvsRtpTransceiver) data;

        if (pKvsRtpTransceiver != NULL &&
            (pKvsRtpTransceiver->transceiver.direction == RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV ||
             pKvsRtpTransceiver->transceiver.direction == RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY)) {
            CHK_STATUS(hashTableGet(codecTable, pKvsRtpTransceiver->sender.track.codec, &data));
            pKvsRtpTransceiver->sender.payloadType = (UINT8) data;
            pKvsRtpTransceiver->sender.rtxPayloadType = (UINT8) data;

            // RTX is video-only (H.264/H.265/VP8). Audio (Opus/G.711) never negotiates RTX - the same as browsers -
            // so skip the RTX lookup and its logging for audio to avoid a misleading "RTX not resolved" warning.
            if (pKvsRtpTransceiver->sender.track.kind == MEDIA_STREAM_TRACK_KIND_VIDEO) {
                // Get the PayloadTypes from the rtxTable for the NACK.
                // If it's not in the table, will do a plain resend (same seqnum).
                if (getRtxCodecKeyForCodec(pKvsRtpTransceiver->sender.track.codec, &rtxCodecKey) == STATUS_SUCCESS &&
                    hashTableGet(rtxTable, rtxCodecKey, &data) == STATUS_SUCCESS) {
                    pKvsRtpTransceiver->sender.rtxPayloadType = (UINT8) data;
                }

                // Emit once per negotiation, whether RTX was resolved for this codec. When rtxPayloadType
                // stays equal to payloadType, retransmissions on NACK fall back to a plain resend on the original SSRC/PT
                // instead of being sent as RTX packets.
                if (pKvsRtpTransceiver->sender.rtxPayloadType != pKvsRtpTransceiver->sender.payloadType) {
                    DLOGD("RTX negotiated for codec %u: payloadType %u, rtxPayloadType %u", pKvsRtpTransceiver->sender.track.codec,
                          pKvsRtpTransceiver->sender.payloadType, pKvsRtpTransceiver->sender.rtxPayloadType);
                } else {
                    DLOGW("RTX not resolved for codec %u (no matching rtx/apt in remote SDP); NACKs will fall back to plain resend on payloadType %u",
                          pKvsRtpTransceiver->sender.track.codec, pKvsRtpTransceiver->sender.payloadType);
                }
            }

            // Publish to the atomic snapshot read by the media/RTCP threads (see Rtp.h).
            ATOMIC_STORE(&pKvsRtpTransceiver->atomicSenderPayloadTypes,
                         KVS_RTP_TRANSCEIVER_PACK_PAYLOAD_TYPES(pKvsRtpTransceiver->sender.payloadType, pKvsRtpTransceiver->sender.rtxPayloadType));
        }

        if (pKvsRtpTransceiver != NULL) {
            // Skip transceivers that already have rolling buffer and retransmitter allocated
            // (from a previous offer/answer exchange). During re-negotiation, media sender
            // threads may be actively using these buffers, so freeing and recreating them
            // would cause a use-after-free race condition. The existing buffers remain valid.
            if (pKvsRtpTransceiver->sender.packetBuffer != NULL && pKvsRtpTransceiver->sender.retransmitter != NULL) {
                // A codec change mid-session is not negotiated today; the buffer keeps its old
                // sizing (re-allocating it is the UAF above), so log rather than fail.
                if (pKvsRtpTransceiver->rollingBufferCodec != pKvsRtpTransceiver->sender.track.codec) {
                    DLOGW("Re-negotiation: transceiver codec changed (%" PRIu32 " -> %" PRIu32 ")", (UINT32) pKvsRtpTransceiver->rollingBufferCodec,
                          (UINT32) pKvsRtpTransceiver->sender.track.codec);
                } else {
                    DLOGD("Re-negotiation: reusing existing rolling buffer and retransmitter for transceiver");
                }
                continue;
            }

            if (pKvsRtpTransceiver->pRollingBufferConfig == NULL) {
                // Passing in 0,0. The default values will be set up since application has not set up rolling buffer config with the
                // configureTransceiverRollingBuffer() call
                DLOGI("Rolling buffer config not set up for tranceiver. Setting defaults.");
                CHK_STATUS(setUpRollingBufferConfigInternal(pKvsRtpTransceiver, &pKvsRtpTransceiver->sender.track, 0, 0));
            }

            DLOGI("Rolling buffer params: %lf sec, %lf bps", pKvsRtpTransceiver->pRollingBufferConfig->rollingBufferDurationSec,
                  pKvsRtpTransceiver->pRollingBufferConfig->rollingBufferBitratebps);
            UINT64 rollingBufferCapacity = (UINT64) (pKvsRtpTransceiver->pRollingBufferConfig->rollingBufferDurationSec *
                                                     pKvsRtpTransceiver->pRollingBufferConfig->rollingBufferBitratebps / 8 / DEFAULT_MTU_SIZE_BYTES);

            DLOGI("The rolling buffer is configured to store %" PRIu64 " packets", rollingBufferCapacity);
            CHK_STATUS(createRtpRollingBuffer(rollingBufferCapacity, &pKvsRtpTransceiver->sender.packetBuffer));
            CHK_STATUS(createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));

            // Remember what the capacity was sized for, so a re-negotiation can spot a codec change.
            pKvsRtpTransceiver->rollingBufferCodec = pKvsRtpTransceiver->sender.track.codec;
        }
    }

CleanUp:

    LEAVES();
    return retStatus;
}

PCHAR fmtpForPayloadType(UINT64 payloadType, PSessionDescription pSessionDescription)
{
    ENTERS();
    UINT32 currentMedia, currentAttribute;
    PSdpMediaDescription pMediaDescription = NULL;
    CHAR payloadStr[MAX_SDP_ATTRIBUTE_VALUE_LENGTH];
    INT32 amountWritten = 0;
    STATUS retStatus = STATUS_SUCCESS;
    PCHAR retVal = NULL;

    CHK(pSessionDescription != NULL, STATUS_NULL_ARG);

    MEMSET(payloadStr, 0x00, MAX_SDP_ATTRIBUTE_VALUE_LENGTH);
    amountWritten = SNPRINTF(payloadStr, SIZEOF(payloadStr), "%" PRId64, payloadType);

    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full payload type for fmtp could not be written");

    for (currentMedia = 0; currentMedia < pSessionDescription->mediaCount; currentMedia++) {
        pMediaDescription = &(pSessionDescription->mediaDescriptions[currentMedia]);
        for (currentAttribute = 0; currentAttribute < pMediaDescription->mediaAttributesCount; currentAttribute++) {
            if (STRCMP(pMediaDescription->sdpAttributes[currentAttribute].attributeName, "fmtp") == 0 &&
                STRNCMP(pMediaDescription->sdpAttributes[currentAttribute].attributeValue, payloadStr, STRLEN(payloadStr)) == 0) {
                retVal = pMediaDescription->sdpAttributes[currentAttribute].attributeValue + STRLEN(payloadStr) + 1;
                CHK(FALSE, STATUS_SUCCESS); // Break loop and go to CleanUp label
            }
        }
    }

CleanUp:
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retVal;
}

/*
 * Extracts a (hex) value after the provided prefix string. Returns true if
 * successful.
 */
BOOL readHexValue(PCHAR input, PCHAR prefix, PUINT32 value)
{
    PCHAR substr = STRSTR(input, prefix);
    if (substr != NULL && SSCANF(substr + STRLEN(prefix), "%" SCNx32, value) == 1) {
        return TRUE;
    }
    return FALSE;
}

/*
 * Scores the provided fmtp string based on this library's ability to
 * process various types of H264 streams. A score of 0 indicates an
 * incompatible fmtp line. Beyond this, a higher score indicates more
 * compatibility with the desired characteristics, packetization-mode=1,
 * level-asymmetry-allowed=1, and inbound match with our preferred
 * profile-level-id.
 *
 * At some future time, it may be worth expressing this as a true distance
 * function as defined here, although dealing with infinite floating point
 * values can get tricky:
 * https://www.w3.org/TR/mediacapture-streams/#dfn-fitness-distance
 */
UINT64 getH264FmtpScore(PCHAR fmtp)
{
    UINT32 profileId = 0, packetizationMode = 0, levelAsymmetry = 0;
    UINT64 score = 0;

    // No ftmp match found.
    if (fmtp == NULL) {
        return 0;
    }

    // Currently, the packetization mode must be 1, as the packetization logic
    // is currently not configurable, and sends both NALU and FU-A packets.
    // https://tools.ietf.org/html/rfc7742#section-6.2
    if (readHexValue(fmtp, "packetization-mode=", &packetizationMode) && packetizationMode == 1) {
        score++;
    }

    if (readHexValue(fmtp, "profile-level-id=", &profileId) &&
        (profileId & H264_FMTP_SUBPROFILE_MASK) == (H264_PROFILE_42E01F & H264_FMTP_SUBPROFILE_MASK) &&
        (profileId & H264_FMTP_PROFILE_LEVEL_MASK) <= (H264_PROFILE_42E01F & H264_FMTP_PROFILE_LEVEL_MASK)) {
        score++;
    }

    if (readHexValue(fmtp, "level-asymmetry-allowed=", &levelAsymmetry) && levelAsymmetry == 1) {
        score++;
    }

    return score;
}

// Populate a single media section from a PKvsRtpTransceiver
STATUS populateSingleMediaSection(PKvsPeerConnection pKvsPeerConnection, PKvsRtpTransceiver pKvsRtpTransceiver,
                                  PSdpMediaDescription pSdpMediaDescription, PSessionDescription pRemoteSessionDescription,
                                  PCHAR pCertificateFingerprint, UINT32 mediaSectionId, PCHAR pDtlsRole, PHashTable pUnknownCodecPayloadTypesTable,
                                  PHashTable pUnknownCodecRtpmapTable, UINT32 unknownCodecHashTableKey)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT64 payloadType, rtxPayloadType, rtpMapValue;
    BOOL containRtx = FALSE;
    BOOL directionFound = FALSE;
    UINT32 i, remoteAttributeCount, attributeCount = 0;
    PSdpMediaDescription pSdpMediaDescriptionRemote;
    PCHAR currentFmtp = NULL, rtpMapValueChar = NULL;
    CHAR remoteSdpAttributeValue[MAX_SDP_ATTRIBUTE_VALUE_LENGTH];
    INT32 amountWritten = 0;

    CHK(pKvsRtpTransceiver != NULL, STATUS_NULL_ARG);
    CHK(pKvsPeerConnection->isOffer || pRemoteSessionDescription != NULL, STATUS_NULL_ARG);

    // Set per-transceiver TWCC flag based on whether this m-line negotiated TWCC
    if (pKvsPeerConnection->twccExtId != 0) {
        pKvsRtpTransceiver->twccEnabled = pKvsPeerConnection->remoteTwccOfferedPerMedia[mediaSectionId];
    }

    PRtcMediaStreamTrack pRtcMediaStreamTrack = &(pKvsRtpTransceiver->sender.track);

    MEMSET(remoteSdpAttributeValue, 0, MAX_SDP_ATTRIBUTE_VALUE_LENGTH);

    if (pRtcMediaStreamTrack->codec == RTC_CODEC_UNKNOWN && pUnknownCodecPayloadTypesTable != NULL) {
        CHK_STATUS(hashTableGet(pUnknownCodecPayloadTypesTable, unknownCodecHashTableKey, &payloadType));
    } else {
        CHK_STATUS(hashTableGet(pKvsPeerConnection->pCodecTable, pRtcMediaStreamTrack->codec, &payloadType));
        if (!pKvsPeerConnection->isOffer) {
            currentFmtp = fmtpForPayloadType(payloadType, pRemoteSessionDescription);
        }
    }
    if (pRtcMediaStreamTrack->kind == MEDIA_STREAM_TRACK_KIND_VIDEO) {
        if (pRtcMediaStreamTrack->codec == RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE) {
            retStatus = hashTableGet(pKvsPeerConnection->pRtxTable, RTC_RTX_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE,
                                     &rtxPayloadType);
        } else if (pRtcMediaStreamTrack->codec == RTC_CODEC_VP8) {
            retStatus = hashTableGet(pKvsPeerConnection->pRtxTable, RTC_RTX_CODEC_VP8, &rtxPayloadType);
        } else if (pRtcMediaStreamTrack->codec == RTC_CODEC_H265) {
            retStatus = hashTableGet(pKvsPeerConnection->pRtxTable, RTC_RTX_CODEC_H265, &rtxPayloadType);
        } else {
            retStatus = STATUS_HASH_KEY_NOT_PRESENT;
        }
        CHK(retStatus == STATUS_SUCCESS || retStatus == STATUS_HASH_KEY_NOT_PRESENT, retStatus);
        containRtx = (retStatus == STATUS_SUCCESS);
        retStatus = STATUS_SUCCESS;
        if (containRtx) {
            amountWritten = SNPRINTF(pSdpMediaDescription->mediaName, SIZEOF(pSdpMediaDescription->mediaName),
                                     "video 9 UDP/TLS/RTP/SAVPF %" PRId64 " %" PRId64, payloadType, rtxPayloadType);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full video (with rtx) media name attribute could not be written");
        } else {
            amountWritten =
                SNPRINTF(pSdpMediaDescription->mediaName, SIZEOF(pSdpMediaDescription->mediaName), "video 9 UDP/TLS/RTP/SAVPF %" PRId64, payloadType);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full video media name attribute could not be written");
        }
    } else if (pRtcMediaStreamTrack->kind == MEDIA_STREAM_TRACK_KIND_AUDIO) {
        amountWritten =
            SNPRINTF(pSdpMediaDescription->mediaName, SIZEOF(pSdpMediaDescription->mediaName), "audio 9 UDP/TLS/RTP/SAVPF %" PRId64, payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full audio media name attribute could not be written");
    }

    CHK_STATUS(iceAgentPopulateSdpMediaDescriptionCandidates(pKvsPeerConnection->pIceAgent, pSdpMediaDescription, MAX_SDP_ATTRIBUTE_VALUE_LENGTH,
                                                             &attributeCount));

    if (containRtx) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "msid");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%s %sRTX",
                                 pRtcMediaStreamTrack->streamId, pRtcMediaStreamTrack->trackId);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full msid value (with rtx) could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc-group");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "FID %" PRIu32 " %" PRIu32,
                                 pKvsRtpTransceiver->sender.ssrc, pKvsRtpTransceiver->sender.rtxSsrc);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc-grp value (with rtx) could not be written");
        attributeCount++;
    } else {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "msid");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%s %s", pRtcMediaStreamTrack->streamId,
                                 pRtcMediaStreamTrack->trackId);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full msid value could not be written");
        attributeCount++;
    }

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " cname:%s",
                             pKvsRtpTransceiver->sender.ssrc, pKvsPeerConnection->localCNAME);
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc cname could not be written");
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " msid:%s %s",
                             pKvsRtpTransceiver->sender.ssrc, pRtcMediaStreamTrack->streamId, pRtcMediaStreamTrack->trackId);
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc msid could not be written");
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " mslabel:%s",
                             pKvsRtpTransceiver->sender.ssrc, pRtcMediaStreamTrack->streamId);
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc mslabel could not be written");
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " label:%s",
                             pKvsRtpTransceiver->sender.ssrc, pRtcMediaStreamTrack->trackId);
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc label could not be written");
    attributeCount++;

    if (containRtx) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " cname:%s",
                                 pKvsRtpTransceiver->sender.rtxSsrc, pKvsPeerConnection->localCNAME);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc cname (with rtx) could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " msid:%s %sRTX",
                                 pKvsRtpTransceiver->sender.rtxSsrc, pRtcMediaStreamTrack->streamId, pRtcMediaStreamTrack->trackId);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc msid (with rtx) could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " mslabel:%sRTX",
                                 pKvsRtpTransceiver->sender.rtxSsrc, pRtcMediaStreamTrack->streamId);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc mslabel (with rtx) could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " label:%sRTX",
                                 pKvsRtpTransceiver->sender.rtxSsrc, pRtcMediaStreamTrack->trackId);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ssrc label (with rtx) could not be written");
        attributeCount++;
    }

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, "9 IN IP4 0.0.0.0");
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ice-ufrag");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, pKvsPeerConnection->localIceUfrag);
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ice-pwd");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, pKvsPeerConnection->localIcePwd);
    attributeCount++;

    if (pKvsPeerConnection->canTrickleIce.value) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ice-options");
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, "trickle");
        attributeCount++;
    }

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "fingerprint");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, DTLS_FINGERPRINT_SHA256_PREFIX);
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue + DTLS_FINGERPRINT_SHA256_PREFIX_LEN, pCertificateFingerprint);
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "setup");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, pDtlsRole);
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "mid");

    if (!pKvsPeerConnection->isOffer) {
        // check all session attribute lines to see if a line with mid is present. If it is present, copy its content and break
        for (i = 0; i < pRemoteSessionDescription->mediaDescriptions[mediaSectionId].mediaAttributesCount; i++) {
            if (STRCMP(pRemoteSessionDescription->mediaDescriptions[mediaSectionId].sdpAttributes[i].attributeName, MID_KEY) == 0) {
                // The SDP parser truncates attribute values to MAX_SDP_ATTRIBUTE_VALUE_LENGTH characters,
                // so a mid of that length may have been truncated. Reject it as well.
                CHK_ERR(STRLEN(pRemoteSessionDescription->mediaDescriptions[mediaSectionId].sdpAttributes[i].attributeValue) <
                            ARRAY_SIZE(remoteSdpAttributeValue),
                        STATUS_SESSION_DESCRIPTION_MID_TOO_LONG, "Remote mid in media section %u is longer than %u characters", mediaSectionId,
                        (UINT32) ARRAY_SIZE(remoteSdpAttributeValue) - 1);
                STRCPY(remoteSdpAttributeValue, pRemoteSessionDescription->mediaDescriptions[mediaSectionId].sdpAttributes[i].attributeValue);
                DLOGV("Using remote mid %s for media section %u", remoteSdpAttributeValue, mediaSectionId);
                break;
            }
        }
    }

    // check if we already have a value for the "mid" session attribute from remote description. If we have it, we use it.
    // If we don't have it, we loop over, create and add them
    if (STRLEN(remoteSdpAttributeValue) > 0) {
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%s", remoteSdpAttributeValue);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Mid exists, but remote SDP value could not be written");
    } else {
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32, mediaSectionId);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full media section Id could not be written");
    }
    attributeCount++;

    if (pKvsPeerConnection->isOffer) {
        switch (pKvsRtpTransceiver->transceiver.direction) {
            case RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV:
                STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "sendrecv");
                break;
            case RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY:
                STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "sendonly");
                break;
            case RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY:
                STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "recvonly");
                break;
            default:
                // https://www.w3.org/TR/webrtc/#dom-rtcrtptransceiverdirection
                DLOGW("Incorrect/no transceiver direction set...this attribute will be set to inactive");
                STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "inactive");
        }
    } else {
        pSdpMediaDescriptionRemote = &pRemoteSessionDescription->mediaDescriptions[mediaSectionId];
        remoteAttributeCount = pSdpMediaDescriptionRemote->mediaAttributesCount;

        // in case of a missing m-line, we respond with the same m-line but direction set to inactive
        if (pKvsRtpTransceiver->transceiver.direction == RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE) {
            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "inactive");
            directionFound = TRUE;
        }

        // Compute the intersection of local and remote transceiver directions to determine the answer SDP direction.
        // Example:
        // If local transceiver supports "sendrecv" (audio) and "sendonly" (video), and remote offer supports "sendrecv" (audio)
        // and "recvonly" (video), the intersection yields "sendrecv" (audio) and "sendonly" (video) respectively.
        // This ensures the answer reflects the mutually compatible direction based on both peers' capabilities.
        for (i = 0; i < remoteAttributeCount && directionFound == FALSE; i++) {
            RTC_RTP_TRANSCEIVER_DIRECTION remoteDirection;
            if (STATUS_SUCCEEDED(parseTransceiverDirection(pSdpMediaDescriptionRemote->sdpAttributes[i].attributeName, &remoteDirection)) &&
                remoteDirection != RTC_RTP_TRANSCEIVER_DIRECTION_UNINITIALIZED) {
                RTC_RTP_TRANSCEIVER_DIRECTION intersection =
                    intersectTransceiverDirection(pKvsRtpTransceiver->transceiver.direction, remoteDirection);
                CHK_LOG_ERR(writeTransceiverDirection(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName,
                                                      SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName), intersection));
                directionFound = TRUE;
            }
        }
    }

    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-mux");
    attributeCount++;
    if (mediaSectionId != 0) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-rsize");
        attributeCount++;
    }

    if (pRtcMediaStreamTrack->codec == RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE) {
        // TODO: Need additional condition for a signaling channel with an ENABLED media storage configuration
        //
        // Advertise our own fmtp on both offer and answer. The previous
        // answer-path behavior echoed the peer's fmtp, which on Baseline-only
        // decoders (e.g. tinyh264 on ESP32-P4/S3) caused the SDK to accept
        // High/Main offers and then fail to decode the resulting stream.
        // Per RFC 6184 §8.2.2 profile-level-id and packetization-mode are
        // symmetric parameters; advertising them ourselves correctly reflects
        // what we will actually send. transceiverSetFmtp() lets callers pin
        // a different fmtp when their codec needs it.
        currentFmtp = pKvsRtpTransceiver->fmtpOverride[0] != '\0' ? pKvsRtpTransceiver->fmtpOverride : DEFAULT_H264_FMTP;
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " H264/90000", payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H264 payload type could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-fb");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " nack", payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H264 rtcp-fb nack value could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-fb");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " nack pli", payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H264 rtcp-fb nack-pli value could not be written");
        attributeCount++;

        if (currentFmtp != NULL) {
            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "fmtp");
            amountWritten =
                SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                         SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " %s", payloadType, currentFmtp);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H264 fmtp value could not be written");
            DLOGI("H264 fmtp advertised in %s: pt=%" PRId64 " %s", pKvsPeerConnection->isOffer ? "offer" : "answer", payloadType, currentFmtp);
            attributeCount++;
        }

        if (containRtx) {
            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
            amountWritten =
                SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                         SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " " RTX_VALUE, rtxPayloadType);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H264 rtpmap (with rtx) could not be written");
            attributeCount++;

            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "fmtp");
            amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                     SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " apt=%" PRId64 "",
                                     rtxPayloadType, payloadType);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H264 fmtp apt value (with rtx) could not be written");
            attributeCount++;
        }
    } else if (pRtcMediaStreamTrack->codec == RTC_CODEC_OPUS) {
        if (pKvsPeerConnection->isOffer) {
            currentFmtp = DEFAULT_OPUS_FMTP;
        }

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " opus/48000/2", payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full Opus rtpmap could not be written");
        attributeCount++;

        if (currentFmtp != NULL) {
            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "fmtp");
            amountWritten =
                SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                         SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " %s", payloadType, currentFmtp);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full Opus fmtp could not be written");
            attributeCount++;
        }
    } else if (pRtcMediaStreamTrack->codec == RTC_CODEC_VP8) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " " VP8_VALUE, payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full VP8 rtpmap could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-fb");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " nack pli", payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full VP8 rtcp-fb nack-pli value could not be written");
        attributeCount++;

        if (containRtx) {
            CHK_STATUS(hashTableGet(pKvsPeerConnection->pRtxTable, RTC_RTX_CODEC_VP8, &rtxPayloadType));
            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
            amountWritten =
                SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                         SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " " RTX_VALUE, rtxPayloadType);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full VP8 rtpmap payload type (with rtx) could not be written");
            attributeCount++;

            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "fmtp");
            amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                     SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " apt=%" PRId64 "",
                                     rtxPayloadType, payloadType);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full VP8 rtpmap fmtp apt value (with rtx) could not be written");
            attributeCount++;
        }
    } else if (pRtcMediaStreamTrack->codec == RTC_CODEC_MULAW) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " " MULAW_VALUE, payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full MULAW rtpmap could not be written");
        attributeCount++;
    } else if (pRtcMediaStreamTrack->codec == RTC_CODEC_ALAW) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " " ALAW_VALUE, payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full ALAW rtpmap could not be written");
        attributeCount++;
    } else if (pRtcMediaStreamTrack->codec == RTC_CODEC_H265) {
        if (pKvsPeerConnection->isOffer) {
            currentFmtp = DEFAULT_H265_FMTP;
        }
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " H265/90000", payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H265 rtpmap could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-fb");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " nack", payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H265 rtcp-fb nack value could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-fb");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " nack pli", payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H265 rtcp-fb nack-pli value could not be written");
        attributeCount++;

        // TODO: If level asymmetry is allowed, consider sending back DEFAULT_H265_FMTP instead of the received fmtp value.
        if (currentFmtp != NULL) {
            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "fmtp");
            amountWritten =
                SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                         SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " %s", payloadType, currentFmtp);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H265 fmtp value could not be written");
            attributeCount++;
        }

        if (containRtx) {
            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
            amountWritten =
                SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                         SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " " RTX_VALUE, rtxPayloadType);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H265 rtpmap (with rtx) could not be written");
            attributeCount++;

            STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "fmtp");
            amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                     SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " apt=%" PRId64 "",
                                     rtxPayloadType, payloadType);
            CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full H265 fmtp apt value (with rtx) could not be written");
            attributeCount++;
        }
    } else if (pRtcMediaStreamTrack->codec == RTC_CODEC_UNKNOWN) {
        CHK_STATUS(hashTableGet(pUnknownCodecRtpmapTable, unknownCodecHashTableKey, &rtpMapValue));
        rtpMapValueChar = (PCHAR) rtpMapValue;
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtpmap");
        amountWritten =
            SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                     SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " %s", payloadType, rtpMapValueChar);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full Unknown rtpmap could not be written");
        attributeCount++;
    }

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " cname:%s",
                             pKvsRtpTransceiver->sender.ssrc, pKvsPeerConnection->localCNAME);
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full transceiver ssrc cname could not be written");
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ssrc");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32 " msid:%s %s",
                             pKvsRtpTransceiver->sender.ssrc, pRtcMediaStreamTrack->streamId, pRtcMediaStreamTrack->trackId);
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full transceiver ssrc msid could not be written");
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-fb");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " goog-remb", payloadType);
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full rtcp-fb goog-remb could not be written");
    attributeCount++;

    if (pKvsPeerConnection->twccExtId != 0 && pKvsPeerConnection->remoteTwccOfferedPerMedia[mediaSectionId]) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp-fb");
        amountWritten =
            SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                     SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRId64 " " TWCC_SDP_ATTR, payloadType);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full rtcp-fb twcc could not be written");
        attributeCount++;

        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "extmap");
        amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                                 SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%u %s", pKvsPeerConnection->twccExtId,
                                 TWCC_EXT_URL);
        CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full extmap twcc could not be written");
        attributeCount++;
    }

    pSdpMediaDescription->mediaAttributesCount = attributeCount;

CleanUp:

    LEAVES();
    return retStatus;
}

STATUS populateSessionDescriptionDataChannel(PKvsPeerConnection pKvsPeerConnection, PSdpMediaDescription pSdpMediaDescription,
                                             PCHAR pCertificateFingerprint, UINT32 mediaSectionId, PCHAR pDtlsRole)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 attributeCount = 0;
    INT32 amountWritten = 0;

    amountWritten =
        SNPRINTF(pSdpMediaDescription->mediaName, SIZEOF(pSdpMediaDescription->mediaName), "application 9 UDP/DTLS/SCTP webrtc-datachannel");
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full data channel media name could not be written");

    CHK_STATUS(iceAgentPopulateSdpMediaDescriptionCandidates(pKvsPeerConnection->pIceAgent, pSdpMediaDescription, MAX_SDP_ATTRIBUTE_VALUE_LENGTH,
                                                             &attributeCount));

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "rtcp");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, "9 IN IP4 0.0.0.0");
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ice-ufrag");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, pKvsPeerConnection->localIceUfrag);
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ice-pwd");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, pKvsPeerConnection->localIcePwd);
    attributeCount++;

    if (pKvsPeerConnection->canTrickleIce.value) {
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "ice-options");
        STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, "trickle");
        attributeCount++;
    }

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "fingerprint");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, DTLS_FINGERPRINT_SHA256_PREFIX);
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue + DTLS_FINGERPRINT_SHA256_PREFIX_LEN, pCertificateFingerprint);
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "setup");
    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue, pDtlsRole);
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "mid");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "%" PRIu32, mediaSectionId);
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full data channel mid media section could not be written");
    attributeCount++;

    STRCPY(pSdpMediaDescription->sdpAttributes[attributeCount].attributeName, "sctp-port");
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue,
                             SIZEOF(pSdpMediaDescription->sdpAttributes[attributeCount].attributeValue), "5000");
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Full data channel sctp-port could not be written");
    attributeCount++;

    pSdpMediaDescription->mediaAttributesCount = attributeCount;

CleanUp:

    LEAVES();
    return retStatus;
}

// Answer an offered m-line that this build cannot take (a data channel without
// ENABLE_DATA_CHANNEL) as rejected: the offer's line with port 0, and the offer's mid.
// RFC 3264 section 6: the answer must keep one m-line per offered m-line.
static STATUS populateRejectedMediaSection(PSdpMediaDescription pRemoteMediaDescription, PSdpMediaDescription pSdpMediaDescription,
                                           UINT32 mediaSectionId)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PCHAR pPort, pAfterPort;
    UINT32 i;
    INT32 amountWritten = 0;

    // "<media> <port> <proto> <fmt>": keep <media>, <proto> and <fmt>, set the port to 0
    pPort = STRCHR(pRemoteMediaDescription->mediaName, ' ');
    CHK_ERR(pPort != NULL, STATUS_SDP_MEDIA_NAME_ERROR, "Offered m-line has no port: %s", pRemoteMediaDescription->mediaName);
    pAfterPort = STRCHR(pPort + 1, ' ');
    amountWritten =
        SNPRINTF(pSdpMediaDescription->mediaName, SIZEOF(pSdpMediaDescription->mediaName), "%.*s 0%s",
                 (int) (pPort - pRemoteMediaDescription->mediaName), pRemoteMediaDescription->mediaName, pAfterPort == NULL ? "" : pAfterPort);
    CHK_ERR(amountWritten > 0 && (UINT32) amountWritten < SIZEOF(pSdpMediaDescription->mediaName), STATUS_INTERNAL_ERROR,
            "Rejected m-line could not be written");

    STRCPY(pSdpMediaDescription->sdpAttributes[0].attributeName, MID_KEY);
    amountWritten = SNPRINTF(pSdpMediaDescription->sdpAttributes[0].attributeValue, SIZEOF(pSdpMediaDescription->sdpAttributes[0].attributeValue),
                             "%" PRIu32, mediaSectionId);
    for (i = 0; i < pRemoteMediaDescription->mediaAttributesCount; i++) {
        if (STRCMP(pRemoteMediaDescription->sdpAttributes[i].attributeName, MID_KEY) == 0 &&
            pRemoteMediaDescription->sdpAttributes[i].attributeValue[0] != '\0') {
            amountWritten =
                SNPRINTF(pSdpMediaDescription->sdpAttributes[0].attributeValue, SIZEOF(pSdpMediaDescription->sdpAttributes[0].attributeValue), "%s",
                         pRemoteMediaDescription->sdpAttributes[i].attributeValue);
            break;
        }
    }
    CHK_ERR(amountWritten > 0, STATUS_INTERNAL_ERROR, "Rejected m-line mid could not be written");
    pSdpMediaDescription->mediaAttributesCount = 1;

    DLOGI("Rejected offered m-line \"%s\" (mid %s): not supported in this build", pRemoteMediaDescription->mediaName,
          pSdpMediaDescription->sdpAttributes[0].attributeValue);

CleanUp:

    LEAVES();
    return retStatus;
}

// A rejected m-line has port 0
static BOOL isRejectedMediaSection(PSdpMediaDescription pSdpMediaDescription)
{
    PCHAR pPort = STRCHR(pSdpMediaDescription->mediaName, ' ');

    return pPort != NULL && pPort[1] == '0' && (pPort[2] == ' ' || pPort[2] == '\0');
}

// Whether the mid pMid, midLen characters long, is that of an m-line the answer rejects
static BOOL isRejectedMid(PSessionDescription pLocalSessionDescription, PCHAR pMid, UINT32 midLen)
{
    PSdpMediaDescription pMedia;
    UINT32 i, j;

    for (i = 0; i < pLocalSessionDescription->mediaCount; i++) {
        pMedia = &pLocalSessionDescription->mediaDescriptions[i];
        if (!isRejectedMediaSection(pMedia)) {
            continue;
        }
        for (j = 0; j < pMedia->mediaAttributesCount; j++) {
            if (STRCMP(pMedia->sdpAttributes[j].attributeName, MID_KEY) == 0 && STRLEN(pMedia->sdpAttributes[j].attributeValue) == midLen &&
                STRNCMP(pMedia->sdpAttributes[j].attributeValue, pMid, midLen) == 0) {
                return TRUE;
            }
        }
    }

    return FALSE;
}

// Append the offer's BUNDLE mids to the answer's "BUNDLE" value, less those of the m-lines the answer rejects.
// RFC 8843 section 7.3.3: a rejected m-line must not be in the answer's BUNDLE group.
static STATUS appendAnswerBundleMids(PSessionDescription pLocalSessionDescription, PCHAR pOfferMids, PCHAR pBundleValue)
{
    STATUS retStatus = STATUS_SUCCESS;
    PCHAR pMid = pOfferMids, pEnd, curr = pBundleValue + STRLEN(pBundleValue);
    UINT32 midLen, midCount = 0, rejectedCount = 0;

    while (*pMid != '\0') {
        if (*pMid == ' ') {
            pMid++;
            continue;
        }
        pEnd = STRCHR(pMid, ' ');
        midLen = (pEnd == NULL) ? (UINT32) STRLEN(pMid) : (UINT32) (pEnd - pMid);
        if (isRejectedMid(pLocalSessionDescription, pMid, midLen)) {
            rejectedCount++;
        } else {
            // A space, the mid and the terminating NUL
            CHK(midLen + 2 <= MAX_SDP_ATTRIBUTE_VALUE_LENGTH - (UINT32) (curr - pBundleValue), STATUS_BUFFER_TOO_SMALL);
            *curr++ = ' ';
            MEMCPY(curr, pMid, midLen);
            curr += midLen;
            *curr = '\0';
            midCount++;
        }
        pMid += midLen;
    }

    // RFC 8843 section 7.3.1: no BUNDLE group without a bundled m-line
    CHK_ERR(midCount > 0 || rejectedCount == 0, STATUS_INVALID_OPERATION,
            "The offer has no m-line this build can accept, for example a data-channel-only offer without data channels");

CleanUp:
    return retStatus;
}

VOID setLocalCandidateMid(PKvsPeerConnection pKvsPeerConnection, PSessionDescription pSessionDescription)
{
    PSdpMediaDescription pMedia;
    PCHAR pMid = "0";
    PCHAR pValue;
    UINT32 i, j, mLineIndex = 0;

    // With SCTP, nothing offered is rejected and the first m-line is taken as mid "0"
    if (pSessionDescription != NULL && !ATOMIC_LOAD_BOOL(&pKvsPeerConnection->sctpIsEnabled)) {
        for (i = 0; i < pSessionDescription->mediaCount; i++) {
            pMedia = &pSessionDescription->mediaDescriptions[i];
            if (isRejectedMediaSection(pMedia) || STRNCMP(pMedia->mediaName, "application", ARRAY_SIZE("application") - 1) == 0) {
                continue;
            }
            for (j = 0; j < pMedia->mediaAttributesCount; j++) {
                pValue = pMedia->sdpAttributes[j].attributeValue;
                if (STRCMP(pMedia->sdpAttributes[j].attributeName, MID_KEY) == 0) {
                    // The mid goes into JSON unescaped
                    if (pValue[0] != '\0' && STRLEN(pValue) <= MAX_ICE_CANDIDATE_MID_LEN && STRCHR(pValue, '"') == NULL &&
                        STRCHR(pValue, '\\') == NULL) {
                        pMid = pValue;
                        mLineIndex = i;
                    } else {
                        DLOGW("Candidates use mid \"0\": mid \"%s\" is empty, too long or not JSON-safe", pValue);
                    }
                    break;
                }
            }
            break;
        }
    }

    MUTEX_LOCK(pKvsPeerConnection->localCandidateMidLock);
    STRCPY(pKvsPeerConnection->localCandidateMid, pMid);
    pKvsPeerConnection->localCandidateMLineIndex = mLineIndex;
    MUTEX_UNLOCK(pKvsPeerConnection->localCandidateMidLock);
}

BOOL isPresentInRemote(PKvsRtpTransceiver pKvsRtpTransceiver, PSessionDescription pRemoteSessionDescription)
{
    PCHAR remoteAttributeValue, end;
    UINT32 remoteTokenLen, i;
    PSdpMediaDescription pRemoteMediaDescription;
    MEDIA_STREAM_TRACK_KIND localTrackKind = pKvsRtpTransceiver->sender.track.kind;
    BOOL wasFound = FALSE;

    for (i = 0; i < pRemoteSessionDescription->mediaCount && wasFound == FALSE; i++) {
        pRemoteMediaDescription = &pRemoteSessionDescription->mediaDescriptions[i];
        remoteAttributeValue = pRemoteMediaDescription->mediaName;

        if ((end = STRCHR(remoteAttributeValue, ' ')) != NULL) {
            remoteTokenLen = (end - remoteAttributeValue);
        } else {
            remoteTokenLen = STRLEN(remoteAttributeValue);
        }

        switch (localTrackKind) {
            case MEDIA_STREAM_TRACK_KIND_AUDIO:
                if (remoteTokenLen == (ARRAY_SIZE(MEDIA_SECTION_AUDIO_VALUE) - 1) &&
                    STRNCMP(MEDIA_SECTION_AUDIO_VALUE, remoteAttributeValue, remoteTokenLen) == 0) {
                    wasFound = TRUE;
                }
                break;
            case MEDIA_STREAM_TRACK_KIND_VIDEO:
                if (remoteTokenLen == (ARRAY_SIZE(MEDIA_SECTION_VIDEO_VALUE) - 1) &&
                    STRNCMP(MEDIA_SECTION_VIDEO_VALUE, remoteAttributeValue, remoteTokenLen) == 0) {
                    wasFound = TRUE;
                }
                break;
            default:
                DLOGW("Unknown track kind:  %d", localTrackKind);
        }
    }

    return wasFound;
}

// Populate the media sections of a SessionDescription with the current state of the KvsPeerConnection
STATUS populateSessionDescriptionMedia(PKvsPeerConnection pKvsPeerConnection, PSessionDescription pRemoteSessionDescription,
                                       PSessionDescription pLocalSessionDescription)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    CHAR certificateFingerprint[CERTIFICATE_FINGERPRINT_LENGTH];
    UINT64 data;
    PKvsRtpTransceiver pKvsRtpTransceiver;
    PCHAR pDtlsRole = NULL;
    PHashTable pUnknownCodecPayloadTypesTable = NULL, pUnknownCodecRtpmapTable = NULL;
    UINT32 unknownCodecHashTableKey = 0;
    UINT32 unknownHashTableBucketCount = 0;
    UINT32 remoteIdx = 0;
    PDoubleList pOfferedTransceivers = NULL, pOldAnswerTransceivers = NULL;

    CHK_STATUS(dtlsSessionGetLocalCertificateFingerprint(pKvsPeerConnection->pDtlsSession, certificateFingerprint, CERTIFICATE_FINGERPRINT_LENGTH));
    if (pKvsPeerConnection->isOffer) {
        pDtlsRole = DTLS_ROLE_ACTPASS;
        // Record the transceiver of each offered m-line, in m-line order. The answer mirrors this offer, so setRemoteDescription()
        // walks this list, not pTransceivers, which changes if the application adds a transceiver before the answer arrives.
        // peerConnectionGetLocalDescription() also runs this, so the list follows the last offer the SDK built.
        // Build the new list privately. It replaces pAnswerTransceivers only once the whole offer is built, at the end.
        CHK_STATUS(doubleListCreate(&pOfferedTransceivers));
        CHK_STATUS(doubleListGetHeadNode(pKvsPeerConnection->pTransceivers, &pCurNode));
        while (pCurNode != NULL) {
            CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
            pCurNode = pCurNode->pNext;
            pKvsRtpTransceiver = (PKvsRtpTransceiver) data;
            if (pKvsRtpTransceiver != NULL) {
                CHK_ERR(pLocalSessionDescription->mediaCount < MAX_SDP_SESSION_MEDIA_COUNT, STATUS_SESSION_DESCRIPTION_MAX_MEDIA_COUNT,
                        "Exceeded max media count while creating offer. Max: %u, current: %u", MAX_SDP_SESSION_MEDIA_COUNT,
                        pLocalSessionDescription->mediaCount);
                // If generating answer, need to check if Local Description is present in remote -- if not, we don't need to create a local
                // description for it or else our Answer will have an extra m-line, for offer the local is the offer itself, don't care about remote
                CHK_STATUS(populateSingleMediaSection(
                    pKvsPeerConnection, pKvsRtpTransceiver, &(pLocalSessionDescription->mediaDescriptions[pLocalSessionDescription->mediaCount]),
                    pRemoteSessionDescription, certificateFingerprint, pLocalSessionDescription->mediaCount, pDtlsRole, NULL, NULL, 0));
                pLocalSessionDescription->mediaCount++;
                CHK_STATUS(doubleListInsertItemTail(pOfferedTransceivers, (UINT64) pKvsRtpTransceiver));
            }
        }
    } else {
        pDtlsRole = DTLS_ROLE_ACTIVE;
        unknownHashTableBucketCount =
            pRemoteSessionDescription->mediaCount < MIN_HASH_BUCKET_COUNT ? MIN_HASH_BUCKET_COUNT : pRemoteSessionDescription->mediaCount;
        CHK_STATUS(hashTableCreateWithParams(unknownHashTableBucketCount, CODEC_RTPMAP_PAYLOAD_TYPES_HASH_TABLE_BUCKET_LENGTH,
                                             &pUnknownCodecPayloadTypesTable));
        CHK_STATUS(
            hashTableCreateWithParams(unknownHashTableBucketCount, CODEC_RTPMAP_PAYLOAD_TYPES_HASH_TABLE_BUCKET_LENGTH, &pUnknownCodecRtpmapTable));

        // this function creates a list of transceivers corresponding to each m-line and adds it answerTransceivers
        // if an m-line does not have a corresponding transceiver created by the user, we create a fake transceiver
        CHK_STATUS(findTransceiversByRemoteDescription(pKvsPeerConnection, pRemoteSessionDescription, pUnknownCodecPayloadTypesTable,
                                                       pUnknownCodecRtpmapTable));

        {
            UINT32 localTransceiverCount = 0, answerTransceiverCount = 0;
            doubleListGetNodeCount(pKvsPeerConnection->pTransceivers, &localTransceiverCount);
            doubleListGetNodeCount(pKvsPeerConnection->pAnswerTransceivers, &answerTransceiverCount);
            if (localTransceiverCount > answerTransceiverCount) {
                DLOGW("Only %u of %u local transceivers matched remote offer m-lines (%u media). "
                      "%u transceivers will not be negotiated. "
                      "Ensure the remote peer's offer includes a matching number of m-lines (e.g. addTransceiver() calls).",
                      answerTransceiverCount, localTransceiverCount, pRemoteSessionDescription->mediaCount,
                      localTransceiverCount - answerTransceiverCount);
            }
        }

        // Emit the answer's m-lines in the REMOTE offer's m-line order (RFC 3264:
        // the answer MUST mirror the offer's m-line order — strict peers such as
        // browsers reject a reordered answer with "The order of m-lines in answer
        // doesn't match order in offer"). pAnswerTransceivers holds one entry per
        // remote MEDIA m-line in offer order (user transceivers matched by
        // findTransceiversByRemoteDescription, fake transceivers for the rest),
        // so we interleave: an application m-line emits the datachannel section
        // at the offer's position; every other m-line consumes the next answer
        // transceiver. A media m-line arriving AFTER the datachannel (e.g.
        // Chrome's addTrack() on a connection that already has a datachannel)
        // is thereby answered in place instead of being reordered around it.
        CHK_STATUS(doubleListGetHeadNode(pKvsPeerConnection->pAnswerTransceivers, &pCurNode));
        for (remoteIdx = 0; remoteIdx < pRemoteSessionDescription->mediaCount; remoteIdx++) {
            CHK_ERR(pLocalSessionDescription->mediaCount < MAX_SDP_SESSION_MEDIA_COUNT, STATUS_SESSION_DESCRIPTION_MAX_MEDIA_COUNT,
                    "Exceeded max media count while creating answer. Max: %u, current: %u", MAX_SDP_SESSION_MEDIA_COUNT,
                    pLocalSessionDescription->mediaCount);

            if (STRNCMP(pRemoteSessionDescription->mediaDescriptions[remoteIdx].mediaName, "application", ARRAY_SIZE("application") - 1) == 0) {
                if (ATOMIC_LOAD_BOOL(&pKvsPeerConnection->sctpIsEnabled)) {
                    CHK_STATUS(populateSessionDescriptionDataChannel(
                        pKvsPeerConnection, &(pLocalSessionDescription->mediaDescriptions[pLocalSessionDescription->mediaCount]),
                        certificateFingerprint, pLocalSessionDescription->mediaCount, pDtlsRole));
                } else {
                    // Built without data channels: reject the m-line in place. Leaving it out
                    // makes browsers refuse the answer.
                    CHK_STATUS(populateRejectedMediaSection(&pRemoteSessionDescription->mediaDescriptions[remoteIdx],
                                                            &(pLocalSessionDescription->mediaDescriptions[pLocalSessionDescription->mediaCount]),
                                                            pLocalSessionDescription->mediaCount));
                }
                pLocalSessionDescription->mediaCount++;
                continue;
            }

            if (pCurNode == NULL) {
                break;
            }
            CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
            pCurNode = pCurNode->pNext;
            pKvsRtpTransceiver = (PKvsRtpTransceiver) data;
            if (pKvsRtpTransceiver != NULL) {
                if (isPresentInRemote(pKvsRtpTransceiver, pRemoteSessionDescription)) {
                    if (pKvsRtpTransceiver->sender.track.codec == RTC_CODEC_UNKNOWN) {
                        CHK_STATUS(populateSingleMediaSection(pKvsPeerConnection, pKvsRtpTransceiver,
                                                              &(pLocalSessionDescription->mediaDescriptions[pLocalSessionDescription->mediaCount]),
                                                              pRemoteSessionDescription, certificateFingerprint, pLocalSessionDescription->mediaCount,
                                                              pDtlsRole, pUnknownCodecPayloadTypesTable, pUnknownCodecRtpmapTable,
                                                              unknownCodecHashTableKey));
                        unknownCodecHashTableKey++;
                        // unknownCodecHashTableKey is the key for pUnknownCodecRtpmapTable and pUnknownCodecPayloadTypesTable
                        // a value for the same key in both hashtables corresponds to rtpmap and payloadtype for the same m-line / unknown codec

                    } else {
                        // in case of a user-added transceiver, the pUnknownCodecPayloadTypesTable, pUnknownCodecRtpmapTable are not populated by
                        // the function findTransceiversByRemoteDescription and are NULL
                        CHK_STATUS(populateSingleMediaSection(pKvsPeerConnection, pKvsRtpTransceiver,
                                                              &(pLocalSessionDescription->mediaDescriptions[pLocalSessionDescription->mediaCount]),
                                                              pRemoteSessionDescription, certificateFingerprint, pLocalSessionDescription->mediaCount,
                                                              pDtlsRole, NULL, NULL, 0));
                    }
                    pLocalSessionDescription->mediaCount++;
                }
            }
        }
    }

    // Offers place the datachannel m-line last, after all media m-lines. Answers
    // emit it at the offer's application position (above) instead — an answer
    // must never introduce an m-line the offer did not have.
    if (pKvsPeerConnection->isOffer && ATOMIC_LOAD_BOOL(&pKvsPeerConnection->sctpIsEnabled)) {
        CHK_ERR(pLocalSessionDescription->mediaCount < MAX_SDP_SESSION_MEDIA_COUNT, STATUS_SESSION_DESCRIPTION_MAX_MEDIA_COUNT,
                "Exceeded max media count while adding data channel. Max: %u, current: %u", MAX_SDP_SESSION_MEDIA_COUNT,
                pLocalSessionDescription->mediaCount);
        CHK_STATUS(populateSessionDescriptionDataChannel(pKvsPeerConnection,
                                                         &(pLocalSessionDescription->mediaDescriptions[pLocalSessionDescription->mediaCount]),
                                                         certificateFingerprint, pLocalSessionDescription->mediaCount, pDtlsRole));
        pLocalSessionDescription->mediaCount++;
    }

    if (pOfferedTransceivers != NULL) {
        // Swap the whole list in, so setRemoteDescription() walks either the old list or the new one, never a partial one.
        MUTEX_LOCK(pKvsPeerConnection->answerTransceiversLock);
        pOldAnswerTransceivers = pKvsPeerConnection->pAnswerTransceivers;
        pKvsPeerConnection->pAnswerTransceivers = pOfferedTransceivers;
        MUTEX_UNLOCK(pKvsPeerConnection->answerTransceiversLock);
        pOfferedTransceivers = NULL;
    }

CleanUp:

    // Neither list owns its transceivers. pOfferedTransceivers is left only if the offer failed, and the earlier list stays.
    CHK_LOG_ERR(doubleListFree(pOfferedTransceivers));
    CHK_LOG_ERR(doubleListFree(pOldAnswerTransceivers));

    if (pUnknownCodecPayloadTypesTable != NULL) {
        CHK_STATUS(hashTableFree(pUnknownCodecPayloadTypesTable));
    }
    if (pUnknownCodecRtpmapTable != NULL) {
        CHK_STATUS(hashTableFree(pUnknownCodecRtpmapTable));
    }

    LEAVES();
    return retStatus;
}

// Populate a SessionDescription with the current state of the KvsPeerConnection
STATUS populateSessionDescription(PKvsPeerConnection pKvsPeerConnection, PSessionDescription pRemoteSessionDescription,
                                  PSessionDescription pLocalSessionDescription)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    CHAR bundleValue[MAX_SDP_ATTRIBUTE_VALUE_LENGTH], wmsValue[MAX_SDP_ATTRIBUTE_VALUE_LENGTH],
        remoteSdpAttributeValue[MAX_SDP_ATTRIBUTE_VALUE_LENGTH];
    PCHAR curr = NULL;
    UINT32 i, sizeRemaining;
    INT32 charsCopied;
    PDoubleListNode pCurNode = NULL;
    UINT64 item = 0;
    PKvsRtpTransceiver pKvsRtpTransceiver = NULL;

    CHK(pKvsPeerConnection != NULL && pLocalSessionDescription != NULL, STATUS_NULL_ARG);
    CHK(pKvsPeerConnection->isOffer || pRemoteSessionDescription != NULL, STATUS_NULL_ARG);

    // Publish any direct application writes to transceiver.direction (the documented way to
    // pause/resume a track before re-negotiating) to the atomic snapshot the media path reads.
    // This runs on the negotiation thread, so the plain-field read here does not race the app.
    CHK_STATUS(doubleListGetHeadNode(pKvsPeerConnection->pTransceivers, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &item));
        pKvsRtpTransceiver = (PKvsRtpTransceiver) item;
        ATOMIC_STORE(&pKvsRtpTransceiver->atomicDirection, (SIZE_T) pKvsRtpTransceiver->transceiver.direction);
        pCurNode = pCurNode->pNext;
    }

    CHK_STATUS(populateSessionDescriptionMedia(pKvsPeerConnection, pRemoteSessionDescription, pLocalSessionDescription));
    MEMSET(bundleValue, 0, MAX_SDP_ATTRIBUTE_VALUE_LENGTH);
    MEMSET(wmsValue, 0, MAX_SDP_ATTRIBUTE_VALUE_LENGTH);
    MEMSET(remoteSdpAttributeValue, 0, MAX_SDP_ATTRIBUTE_VALUE_LENGTH);
    STRCPY(pLocalSessionDescription->sdpOrigin.userName, "-");
    pLocalSessionDescription->sdpOrigin.sessionId = RAND();
    pLocalSessionDescription->sdpOrigin.sessionVersion = 2;
    STRCPY(pLocalSessionDescription->sdpOrigin.sdpConnectionInformation.networkType, "IN");
    STRCPY(pLocalSessionDescription->sdpOrigin.sdpConnectionInformation.addressType, "IP4");
    STRCPY(pLocalSessionDescription->sdpOrigin.sdpConnectionInformation.connectionAddress, "127.0.0.1");

    STRCPY(pLocalSessionDescription->sessionName, "-");

    pLocalSessionDescription->timeDescriptionCount = 1;
    pLocalSessionDescription->sdpTimeDescription[0].startTime = 0;
    pLocalSessionDescription->sdpTimeDescription[0].stopTime = 0;

    STRCPY(pLocalSessionDescription->sdpAttributes[0].attributeName, "group");
    STRCPY(pLocalSessionDescription->sdpAttributes[0].attributeValue, BUNDLE_KEY);
    pLocalSessionDescription->sessionAttributesCount++;
    if (pKvsPeerConnection->canTrickleIce.value) {
        STRCPY(pLocalSessionDescription->sdpAttributes[pLocalSessionDescription->sessionAttributesCount].attributeName, "ice-options");
        STRCPY(pLocalSessionDescription->sdpAttributes[pLocalSessionDescription->sessionAttributesCount].attributeValue, "trickle");
        pLocalSessionDescription->sessionAttributesCount++;
    }

    // check all session attribute lines to see if a line with BUNDLE is present. If it is present, copy its content and break
    if (!pKvsPeerConnection->isOffer) {
        for (i = 0; i < pRemoteSessionDescription->sessionAttributesCount; i++) {
            if (STRSTR(pRemoteSessionDescription->sdpAttributes[i].attributeValue, BUNDLE_KEY) != NULL) {
                STRCPY(remoteSdpAttributeValue, pRemoteSessionDescription->sdpAttributes[i].attributeValue + ARRAY_SIZE(BUNDLE_KEY) - 1);
                break;
            }
        }
    }

    // check if we already have a value for the "group" session attribute from remote description. If we have it, we use it.
    // If we don't have it, we loop over, create and add them
    if (STRLEN(remoteSdpAttributeValue) > 0) {
        CHK_STATUS(
            appendAnswerBundleMids(pLocalSessionDescription, remoteSdpAttributeValue, pLocalSessionDescription->sdpAttributes[0].attributeValue));
    } else {
        for (curr = (pLocalSessionDescription->sdpAttributes[0].attributeValue + ARRAY_SIZE(BUNDLE_KEY) - 1), i = 0;
             i < pLocalSessionDescription->mediaCount; i++) {
            sizeRemaining = MAX_SDP_ATTRIBUTE_VALUE_LENGTH - (curr - pLocalSessionDescription->sdpAttributes[0].attributeValue);
            charsCopied = SNPRINTF(curr, sizeRemaining, " %" PRIu32, i);

            CHK(charsCopied > 0 && (UINT32) charsCopied < sizeRemaining, STATUS_BUFFER_TOO_SMALL);

            curr += charsCopied;
        }
    }

    for (i = 0; i < pLocalSessionDescription->mediaCount; i++) {
        STRCPY(pLocalSessionDescription->mediaDescriptions[i].sdpConnectionInformation.networkType, "IN");
        STRCPY(pLocalSessionDescription->mediaDescriptions[i].sdpConnectionInformation.addressType, "IP4");
        STRCPY(pLocalSessionDescription->mediaDescriptions[i].sdpConnectionInformation.connectionAddress, "127.0.0.1");
    }

    STRCPY(pLocalSessionDescription->sdpAttributes[pLocalSessionDescription->sessionAttributesCount].attributeName, "msid-semantic");
    STRCPY(pLocalSessionDescription->sdpAttributes[pLocalSessionDescription->sessionAttributesCount].attributeValue, " WMS myKvsVideoStream");
    pLocalSessionDescription->sessionAttributesCount++;

    setLocalCandidateMid(pKvsPeerConnection, pKvsPeerConnection->isOffer ? NULL : pLocalSessionDescription);

CleanUp:

    LEAVES();
    return retStatus;
}

// primarily meant to be used by findTransceiversByRemoteDescription. This function checks if a codec is present in the user-created transceivers
STATUS findCodecInTransceivers(PKvsPeerConnection pKvsPeerConnection, RTC_CODEC rtcCodec, PBOOL pDidFindCodec, PHashTable pSeenTransceivers)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    PKvsRtpTransceiver pKvsRtpTransceiver;
    UINT64 data;
    BOOL contains = FALSE;

    CHK_STATUS(doubleListGetHeadNode(pKvsPeerConnection->pTransceivers, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pKvsRtpTransceiver = (PKvsRtpTransceiver) data;
        // if we have already seen / added the transceiver to the answerTransceivers list, we do not want to add it again. This is to ensure that
        // we have one transceiver per m-line. In case of two video m-lines with the same codec, we need two different transceivers
        CHK_STATUS(hashTableContains(pSeenTransceivers, (UINT64) pKvsRtpTransceiver, &contains));
        if (pKvsRtpTransceiver != NULL && pKvsRtpTransceiver->sender.track.codec == rtcCodec && contains == FALSE) {
            CHK_STATUS(doubleListInsertItemTail(pKvsPeerConnection->pAnswerTransceivers, (UINT64) pKvsRtpTransceiver));
            CHK_STATUS(hashTablePut(pSeenTransceivers, (UINT64) pKvsRtpTransceiver, 0));
            *pDidFindCodec = TRUE;
            break;
        }
        pCurNode = pCurNode->pNext;
    }

CleanUp:

    return retStatus;
}

RTC_RTP_TRANSCEIVER_DIRECTION parseTransceiverDirection(PCHAR str, RTC_RTP_TRANSCEIVER_DIRECTION* pDirection)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(str != NULL && pDirection != NULL, STATUS_NULL_ARG);

    if (STRCMP(str, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV_STR) == 0) {
        *pDirection = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    } else if (STRCMP(str, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY_STR) == 0) {
        *pDirection = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;
    } else if (STRCMP(str, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY_STR) == 0) {
        *pDirection = RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY;
    } else if (STRCMP(str, RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE_STR) == 0) {
        *pDirection = RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE;
    } else {
        *pDirection = RTC_RTP_TRANSCEIVER_DIRECTION_UNINITIALIZED;
    }

CleanUp:
    if (STATUS_FAILED(retStatus) && pDirection != NULL) {
        *pDirection = RTC_RTP_TRANSCEIVER_DIRECTION_UNINITIALIZED;
    }

    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

// Compute the intersection of local and remote transceiver directions.
// This respects the user's configured direction while negotiating with the remote peer.
RTC_RTP_TRANSCEIVER_DIRECTION intersectTransceiverDirection(RTC_RTP_TRANSCEIVER_DIRECTION local, RTC_RTP_TRANSCEIVER_DIRECTION remote)
{
    if (local <= RTC_RTP_TRANSCEIVER_DIRECTION_UNINITIALIZED || local >= RTC_RTP_TRANSCEIVER_DIRECTION_MAX) {
        DLOGW("Unrecognized local direction: %u, default to sendrecv", (UINT32) local);
        local = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    }

    if (remote <= RTC_RTP_TRANSCEIVER_DIRECTION_UNINITIALIZED || remote >= RTC_RTP_TRANSCEIVER_DIRECTION_MAX) {
        DLOGW("Unrecognized remote direction: %u, default to sendrecv", (UINT32) remote);
        remote = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    }

    // If either side is inactive, result is inactive
    if (local == RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE || remote == RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE) {
        return RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE;
    }

    // Determine if local can send and remote can receive
    BOOL localCanSend = (local == RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV || local == RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY);
    BOOL remoteCanRecv = (remote == RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV || remote == RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY);
    BOOL canSend = localCanSend && remoteCanRecv;

    // Determine if local can receive and remote can send
    BOOL localCanRecv = (local == RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV || local == RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY);
    BOOL remoteCanSend = (remote == RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV || remote == RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY);
    BOOL canRecv = localCanRecv && remoteCanSend;

    // Compute result
    if (canSend && canRecv) {
        return RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    } else if (canSend) {
        return RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY;
    } else if (canRecv) {
        return RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;
    } else {
        return RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE;
    }
}

STATUS writeTransceiverDirection(PCHAR buf, UINT32 len, RTC_RTP_TRANSCEIVER_DIRECTION direction)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 amountWouldHaveWritten;

    CHK(buf != NULL, STATUS_NULL_ARG);
    CHK(len > 0, STATUS_INVALID_ARG_LEN);

    if (direction == RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV) {
        amountWouldHaveWritten = SNPRINTF(buf, len, "%s", RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV_STR);
    } else if (direction == RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY) {
        amountWouldHaveWritten = SNPRINTF(buf, len, "%s", RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY_STR);
    } else if (direction == RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY) {
        amountWouldHaveWritten = SNPRINTF(buf, len, "%s", RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY_STR);
    } else {
        amountWouldHaveWritten = SNPRINTF(buf, len, "%s", RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE_STR);
    }
    CHK(amountWouldHaveWritten < len, STATUS_BUFFER_TOO_SMALL);

CleanUp:
    if (STATUS_FAILED(retStatus) && buf != NULL && len > 0) {
        buf[0] = '\0';
    }

    CHK_LOG_ERR(retStatus);
    return retStatus;
}

// Returns TRUE if the direction is an active (non-INACTIVE, non-STOPPED) media direction.
static BOOL isActiveDirection(RTC_RTP_TRANSCEIVER_DIRECTION direction)
{
    return direction == RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV || direction == RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY ||
        direction == RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;
}

// Parse remote offer media direction and return our perspective (e.g. remote sendonly -> we recvonly).
// Used when applying remote offer to update transceiver directions for re-negotiation.
// Returns the remote m-line's declared direction (raw, from the remote's perspective);
// INACTIVE if the m-line has no direction attribute. No inversion here on purpose:
// intersectTransceiverDirection() does the send<->recv crossover between local and remote.
static RTC_RTP_TRANSCEIVER_DIRECTION parseRemoteDirectionFromMediaDescription(PSdpMediaDescription pMediaDescription)
{
    UINT32 i;
    RTC_RTP_TRANSCEIVER_DIRECTION remoteDirection;

    if (pMediaDescription == NULL) {
        return RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE;
    }
    for (i = 0; i < pMediaDescription->mediaAttributesCount; i++) {
        if (STATUS_SUCCEEDED(parseTransceiverDirection(pMediaDescription->sdpAttributes[i].attributeName, &remoteDirection)) &&
            remoteDirection != RTC_RTP_TRANSCEIVER_DIRECTION_UNINITIALIZED) {
            return remoteDirection;
        }
    }
    return RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE;
}

// primarily used for creating a list of transceivers corresponding to each media m-line to respond to an offer with an answer
// This function generates the pAnswerTransceivers list which contains transceivers corresponding to each m-line in correct order
// To generate this list, it traverses over each m-line, first checks if it has a user-created transceiver present using findCodecInTransceivers
// if found, it adds that transceiver to pAnswerTransceivers
// if not, it creates a fake transceiver and adds it to pAnswerTransceivers
// In case a fake transceiver is created, the codec corresponding to that is RTC_CODEC_UNKNOWN.
// This function also obtains the payload type and rtpmap value for each unknown codec and adds it
// to pUnknownCodecPayloadTypesTable and pUnknownCodecRtpmapTable respectively. The keys for both hashtables are integers;
// a key in both hashtables corresponds to the payloadtype and rtpmap value for the same unknown codec,
// meaning, the same key can be used to retrieve a value for an unknown codec from both hashtables
STATUS findTransceiversByRemoteDescription(PKvsPeerConnection pKvsPeerConnection, PSessionDescription pRemoteSessionDescription,
                                           PHashTable pUnknownCodecPayloadTypesTable, PHashTable pUnknownCodecRtpmapTable)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 currentMedia, currentAttribute, tokenLen = 0, codec = 0, count = 0, unknownCodecCounter = 0;
    PSdpMediaDescription pMediaDescription = NULL;
    PCHAR attributeValue, end, codecs = NULL;
    PCHAR rtpMapValue = NULL;
    CHAR firstCodec[MAX_PAYLOAD_TYPE_LENGTH];
    BOOL supportCodec, foundMediaSectionWithCodec;
    BOOL containsPayloadType = FALSE, containsRtpMap = FALSE, inSeenTransceivers = FALSE;
    PHashTable pSeenTransceivers = NULL;
    RTC_CODEC rtcCodec;
    MEDIA_STREAM_TRACK_KIND streamKind;
    PKvsRtpTransceiver pKvsRtpFakeTransceiver = NULL, pKvsRtpTransceiver = NULL;
    PRtcMediaStreamTrack pRtcMediaStreamTrack;
    RtcMediaStreamTrack track;
    PDoubleListNode pCurNode = NULL;
    UINT64 item = 0;
    UINT32 avMlineCount = 0, answerTransceiverCount = 0;

    // Clean up pFakeTransceivers and pAnswerTransceivers from any previous offer/answer exchange.
    // This is needed to support re-negotiation where findTransceiversByRemoteDescription is called
    // again on an already-connected PeerConnection. Without this, the lists would accumulate
    // duplicate entries from each successive offer.
    CHK_STATUS(doubleListGetHeadNode(pKvsPeerConnection->pFakeTransceivers, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &item));
        CHK_STATUS(freeKvsRtpTransceiver((PKvsRtpTransceiver*) &item));
        pCurNode = pCurNode->pNext;
    }
    CHK_STATUS(doubleListClear(pKvsPeerConnection->pFakeTransceivers, FALSE));
    CHK_STATUS(doubleListClear(pKvsPeerConnection->pAnswerTransceivers, FALSE));

    // pSeenTranceivers is populated only with codec types supported by the SDK. And if already populated, it is not added again.
    // Hence, it is sufficient if the hash table count is set to minimum or required transceivers
    UINT32 seenTranceiversHashBucketCnt = RTC_CODEC_MAX < MIN_HASH_BUCKET_COUNT ? MIN_HASH_BUCKET_COUNT : RTC_CODEC_MAX;
    CHK_STATUS(hashTableCreateWithParams(seenTranceiversHashBucketCnt, CODEC_RTPMAP_PAYLOAD_TYPES_HASH_TABLE_BUCKET_LENGTH, &pSeenTransceivers));

    // sample m-lines
    // m=audio 9 UDP/TLS/RTP/SAVPF 111 63 103 104 9 0 8 106 105 13 110 112 113 126
    // m=video 9 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 102 121 127 120 125 107 108 109 124 119 123 117 35 36 114 115 116 62 118
    // this loop iterates over all the m-lines

    for (currentMedia = 0; currentMedia < pRemoteSessionDescription->mediaCount; currentMedia++) {
        pMediaDescription = &(pRemoteSessionDescription->mediaDescriptions[currentMedia]);
        foundMediaSectionWithCodec = FALSE;
        count = 0;
        MEMSET(firstCodec, 0x00, MAX_PAYLOAD_TYPE_LENGTH);
        // Scan the media section name for any codecs we support
        // sample attributeValue=audio 9 UDP/TLS/RTP/SAVPF 111 63 103 104 9 0 8 106 105 13 110 112 113 126
        attributeValue = pMediaDescription->mediaName;

        if ((end = STRCHR(attributeValue, ' ')) != NULL) {
            tokenLen = (end - attributeValue);
        } else {
            tokenLen = STRLEN(attributeValue);
        }

        if (STRNCMP(MEDIA_SECTION_AUDIO_VALUE, attributeValue, tokenLen) == 0) {
            streamKind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        } else if (STRNCMP(MEDIA_SECTION_VIDEO_VALUE, attributeValue, tokenLen) == 0) {
            streamKind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        } else {
            continue; // ignore non-media m-lines
        }

        do {
            count++;
            if ((end = STRCHR(attributeValue, ' ')) != NULL) {
                tokenLen = (end - attributeValue);
            } else {
                tokenLen = STRLEN(attributeValue);
            }
            if (count == 4) {
                codecs = attributeValue; // codecs = 111 63 103 104 9 0 8 106 105 13 110 112 113 126
            }
            if (count > 3) { // look for codec values from payload types (111 63 103 104 9 0 8 106 105 13 110 112 113 126)
                if (STRNCMP(DEFAULT_PAYLOAD_MULAW_STR, attributeValue, tokenLen) == 0) {
                    supportCodec = TRUE;
                    rtcCodec = RTC_CODEC_MULAW;
                } else if (STRNCMP(DEFAULT_PAYLOAD_ALAW_STR, attributeValue, tokenLen) == 0) {
                    supportCodec = TRUE;
                    rtcCodec = RTC_CODEC_ALAW;
                } else {
                    supportCodec = FALSE;
                }

                // if a supported codec is found, check if a user has created a transceiver for that
                if (supportCodec) {
                    CHK_STATUS(findCodecInTransceivers(pKvsPeerConnection, rtcCodec, &foundMediaSectionWithCodec, pSeenTransceivers));
                }
            }
            if (end != NULL) {
                attributeValue = end + 1;
            }
        } while (end != NULL && !foundMediaSectionWithCodec);

        // If codecs is NULL, the m-line had no payload types (e.g., "m=audio 9 UDP/TLS/RTP/SAVPF" with nothing after the protocol).
        // There is no first payload type to extract for a fake transceiver, so skip this media section.
        if (codecs == NULL) {
            DLOGW("No payload types found in m-line, skipping media section %u", currentMedia);
            continue;
        }

        // get the first payload type from codecs in case we need to use it to generate a fake transceiver to respond to an m-line
        // if we don't have a user-created one corresponding to an m-line
        // we can respond to an m-line by including any one codec the offer had
        // e.g: codecs = 111 63 103 104 9 0 8 106 105 13 110 112 113 126
        //      firstCodec = 111
        if ((end = STRCHR(codecs, ' ')) != NULL) {
            tokenLen = (end - codecs);
        } else {
            tokenLen = STRLEN(codecs);
        }
        CHK_ERR(tokenLen < ARRAY_SIZE(firstCodec), STATUS_SESSION_DESCRIPTION_PAYLOAD_TYPE_TOO_LONG,
                "First payload type in m-line %u is %u characters long, the maximum is %u", currentMedia, tokenLen,
                (UINT32) ARRAY_SIZE(firstCodec) - 1);
        STRNCPY(firstCodec, codecs, tokenLen);
        firstCodec[tokenLen] = '\0';
        DLOGV("First payload type in m-line %u is %s", currentMedia, firstCodec);

        // in case a supported codec was not found from the payload types, check the rtpmaps in the a-lines for that particular m-line
        for (currentAttribute = 0; currentAttribute < pMediaDescription->mediaAttributesCount && !foundMediaSectionWithCodec; currentAttribute++) {
            attributeValue = pMediaDescription->sdpAttributes[currentAttribute].attributeValue;
            rtcCodec = RTC_CODEC_UNKNOWN;
            // check for supported codec in rtpmap values only if an a-line contains the keyword "rtpmap" to save string comparisons
            if (STRNCMP(RTPMAP_VALUE, pMediaDescription->sdpAttributes[currentAttribute].attributeName, 6) == 0) {
                if (STRSTR(attributeValue, H264_VALUE) != NULL) {
                    supportCodec = TRUE;
                    rtcCodec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
                } else if (STRCASESTR(attributeValue, OPUS_VALUE) != NULL) {
                    supportCodec = TRUE;
                    rtcCodec = RTC_CODEC_OPUS;
                } else if (STRSTR(attributeValue, MULAW_VALUE) != NULL) {
                    supportCodec = TRUE;
                    rtcCodec = RTC_CODEC_MULAW;
                } else if (STRSTR(attributeValue, ALAW_VALUE) != NULL) {
                    supportCodec = TRUE;
                    rtcCodec = RTC_CODEC_ALAW;
                } else if (STRSTR(attributeValue, VP8_VALUE) != NULL) {
                    supportCodec = TRUE;
                    rtcCodec = RTC_CODEC_VP8;
                } else if (STRSTR(attributeValue, H265_VALUE) != NULL) {
                    supportCodec = TRUE;
                    rtcCodec = RTC_CODEC_H265;
                } else {
                    supportCodec = FALSE;
                }

                // if a supported codec is found, check if a user has created a transceiver for that
                if (supportCodec) {
                    CHK_STATUS(findCodecInTransceivers(pKvsPeerConnection, rtcCodec, &foundMediaSectionWithCodec, pSeenTransceivers));
                }

                // if the m-line / codec is not supported or the user has not created a transceiver corresponding to it
                // find the rtpmap value for the firstcodec that we saved previously
                // e.g a-line: a=rtpmap:111 opus/48000/2
                //     attributeValue = 111 opus/48000/2
                //     firstCodec = 111
                //     rtpMapValue = opus/48000/2
                //     tokenLen = 3 (still contains length of the firstCodec)
                if (foundMediaSectionWithCodec == FALSE) {
                    if ((end = STRCHR(attributeValue, ' ')) != NULL)
                        if (STRNCMP(attributeValue, firstCodec, tokenLen) == 0) {
                            rtpMapValue = end + 1;
                        }
                }
            }
        }

        // if we have not found a transceiver for an m-line or if the codec is unsupported, got to this section to generate a fake transceiver
        if (!foundMediaSectionWithCodec && (streamKind == MEDIA_STREAM_TRACK_KIND_AUDIO || streamKind == MEDIA_STREAM_TRACK_KIND_VIDEO)) {
            DLOGW("No matching local transceiver for remote %s m-line %u, responding with inactive direction",
                  streamKind == MEDIA_STREAM_TRACK_KIND_AUDIO ? "audio" : "video", currentMedia);
            MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));
            track.kind = streamKind;
            track.codec = RTC_CODEC_UNKNOWN;
            SNPRINTF(track.streamId, SIZEOF(track.streamId), "fakeStream%" PRIu32, currentMedia);
            SNPRINTF(track.trackId, SIZEOF(track.trackId), "fakeTrack%" PRIu32, currentMedia);
            pRtcMediaStreamTrack = &track;
            CHK_STATUS(createKvsRtpTransceiver(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, pKvsPeerConnection, (UINT32) RAND(), (UINT32) RAND(),
                                               pRtcMediaStreamTrack, NULL, RTC_CODEC_UNKNOWN, &pKvsRtpFakeTransceiver));

            // add the new transceiver to a list of fake transceivers to keep a track of them
            // add the same to the pAnswerTransceivers since it will be needed later to serialize
            CHK_STATUS(doubleListInsertItemTail(pKvsPeerConnection->pFakeTransceivers, (UINT64) pKvsRtpFakeTransceiver));
            CHK_STATUS(doubleListInsertItemTail(pKvsPeerConnection->pAnswerTransceivers, (UINT64) pKvsRtpFakeTransceiver));

            CHK_STATUS(STRTOUI32(firstCodec, firstCodec + tokenLen, 10, &codec));
            // Insert (int)(firstCodec) and rtpMapValue into the hashtables with the same key so they can be retrieved later during serialization
            CHK_STATUS(hashTableContains(pUnknownCodecPayloadTypesTable, (UINT64) codec, &containsPayloadType));
            CHK_STATUS(hashTableContains(pUnknownCodecRtpmapTable, (UINT64) rtpMapValue, &containsRtpMap));
            if (containsPayloadType == FALSE && containsRtpMap == FALSE) {
                CHK_STATUS(hashTablePut(pUnknownCodecPayloadTypesTable, unknownCodecCounter, (UINT64) codec));
                CHK_STATUS(hashTablePut(pUnknownCodecRtpmapTable, unknownCodecCounter, (UINT64) rtpMapValue));
                unknownCodecCounter++;
                containsPayloadType = FALSE;
                containsRtpMap = FALSE;
            }
        }
    }

    // Validate that the number of audio/video m-lines matches the answer transceiver count.
    // By construction, findTransceiversByRemoteDescription creates one entry in pAnswerTransceivers
    // per audio/video m-line (either a real match or a fake). A mismatch indicates a bug.
    for (currentMedia = 0; currentMedia < pRemoteSessionDescription->mediaCount; currentMedia++) {
        attributeValue = pRemoteSessionDescription->mediaDescriptions[currentMedia].mediaName;
        if ((end = STRCHR(attributeValue, ' ')) != NULL) {
            tokenLen = (UINT32) (end - attributeValue);
        } else {
            tokenLen = (UINT32) STRLEN(attributeValue);
        }
        if (STRNCMP(MEDIA_SECTION_AUDIO_VALUE, attributeValue, tokenLen) == 0 || STRNCMP(MEDIA_SECTION_VIDEO_VALUE, attributeValue, tokenLen) == 0) {
            avMlineCount++;
        }
    }
    CHK_STATUS(doubleListGetNodeCount(pKvsPeerConnection->pAnswerTransceivers, &answerTransceiverCount));
    if (avMlineCount != answerTransceiverCount) {
        DLOGV("Audio/video m-line count (%u) does not match answer transceiver count (%u)", avMlineCount, answerTransceiverCount);
    }

    // Set each real transceiver's direction from the remote offer (re-negotiation: track re-added restores direction).
    // Walk pAnswerTransceivers in lockstep with remote audio/video m-lines.
    // Skip fake transceivers (not in pSeenTransceivers) — they must stay INACTIVE.
    CHK_STATUS(doubleListGetHeadNode(pKvsPeerConnection->pAnswerTransceivers, &pCurNode));
    for (currentMedia = 0; currentMedia < pRemoteSessionDescription->mediaCount && pCurNode != NULL; currentMedia++) {
        pMediaDescription = &(pRemoteSessionDescription->mediaDescriptions[currentMedia]);
        attributeValue = pMediaDescription->mediaName;
        if ((end = STRCHR(attributeValue, ' ')) != NULL) {
            tokenLen = (UINT32) (end - attributeValue);
        } else {
            tokenLen = (UINT32) STRLEN(attributeValue);
        }
        if (STRNCMP(MEDIA_SECTION_AUDIO_VALUE, attributeValue, tokenLen) != 0 && STRNCMP(MEDIA_SECTION_VIDEO_VALUE, attributeValue, tokenLen) != 0) {
            continue;
        }
        CHK_STATUS(doubleListGetNodeData(pCurNode, &item));
        pKvsRtpTransceiver = (PKvsRtpTransceiver) item;
        CHK_STATUS(hashTableContains(pSeenTransceivers, (UINT64) pKvsRtpTransceiver, &inSeenTransceivers));
        if (inSeenTransceivers) {
            // Intersect: keep the app's explicit local intent (e.g. SENDONLY) when the
            // remote offer is more permissive (e.g. SENDRECV). Without this, a recvonly
            // local transceiver paired with a sendrecv offer would advertise sendrecv
            // back, dropping the app's `a=recvonly`.
            pKvsRtpTransceiver->transceiver.direction =
                intersectTransceiverDirection(pKvsRtpTransceiver->configuredDirection, parseRemoteDirectionFromMediaDescription(pMediaDescription));
            ATOMIC_STORE(&pKvsRtpTransceiver->atomicDirection, (SIZE_T) pKvsRtpTransceiver->transceiver.direction);
        }
        pCurNode = pCurNode->pNext;
    }

    // Mark transceivers that have no matching remote m-line as INACTIVE (track removed in offer).
    // Applies to send-capable (SENDRECV, SENDONLY) and recv-only (RECVONLY) so both sides reflect removal.
    CHK_STATUS(doubleListGetHeadNode(pKvsPeerConnection->pTransceivers, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &item));
        pKvsRtpTransceiver = (PKvsRtpTransceiver) item;
        CHK_STATUS(hashTableContains(pSeenTransceivers, (UINT64) pKvsRtpTransceiver, &inSeenTransceivers));
        if (!inSeenTransceivers && isActiveDirection(pKvsRtpTransceiver->transceiver.direction)) {
            pKvsRtpTransceiver->transceiver.direction = RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE;
            ATOMIC_STORE(&pKvsRtpTransceiver->atomicDirection, (SIZE_T) RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE);
        }
        pCurNode = pCurNode->pNext;
    }

CleanUp:
    CHK_STATUS(hashTableFree(pSeenTransceivers));
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS deserializeRtcIceCandidateInit(PCHAR pJson, UINT32 jsonLen, PRtcIceCandidateInit pRtcIceCandidateInit)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    jsmntok_t tokens[MAX_JSON_TOKEN_COUNT];
    jsmn_parser parser;
    INT32 i, tokenCount;

    CHK(pRtcIceCandidateInit != NULL && pJson != NULL, STATUS_NULL_ARG);
    MEMSET(pRtcIceCandidateInit->candidate, 0x00, MAX_ICE_CANDIDATE_INIT_CANDIDATE_LEN + 1);

    jsmn_init(&parser);

    tokenCount = jsmn_parse(&parser, pJson, jsonLen, tokens, ARRAY_SIZE(tokens));
    CHK(tokenCount > 1, STATUS_INVALID_API_CALL_RETURN_JSON);
    CHK(tokens[0].type == JSMN_OBJECT, STATUS_ICE_CANDIDATE_INIT_MALFORMED);

    for (i = 1; i < (tokenCount - 1); i += 2) {
        if (STRNCMP(CANDIDATE_KEY, pJson + tokens[i].start, ARRAY_SIZE(CANDIDATE_KEY) - 1) == 0) {
            CHK((tokens[i + 1].end - tokens[i + 1].start) <= MAX_ICE_CANDIDATE_INIT_CANDIDATE_LEN, STATUS_ICE_CANDIDATE_INIT_MALFORMED);
            STRNCPY(pRtcIceCandidateInit->candidate, pJson + tokens[i + 1].start, (tokens[i + 1].end - tokens[i + 1].start));
        }
    }

    CHK(pRtcIceCandidateInit->candidate[0] != '\0', STATUS_ICE_CANDIDATE_MISSING_CANDIDATE);

CleanUp:

    LEAVES();
    return retStatus;
}

// Whether the m-line lists "a=rtcp-fb:<payloadType> <feedback>" or "a=rtcp-fb:* <feedback>" (RFC 4585 section 4.2)
static BOOL mediaHasRtcpFeedback(PSdpMediaDescription pMediaDescription, UINT64 payloadType, PCHAR feedback)
{
    UINT32 i, rtcpFbPayloadType;
    PCHAR value, end;

    for (i = 0; i < pMediaDescription->mediaAttributesCount; i++) {
        if (STRCMP(pMediaDescription->sdpAttributes[i].attributeName, "rtcp-fb") != 0) {
            continue;
        }
        value = pMediaDescription->sdpAttributes[i].attributeValue;
        if ((end = STRCHR(value, ' ')) == NULL || STRCMP(end + 1, feedback) != 0) {
            continue;
        }
        if ((end - value == 1 && value[0] == '*') ||
            (STATUS_SUCCEEDED(STRTOUI32(value, end, 10, &rtcpFbPayloadType)) && rtcpFbPayloadType == payloadType)) {
            return TRUE;
        }
    }

    return FALSE;
}

STATUS setReceiversSsrc(PSessionDescription pRemoteSessionDescription, PDoubleList pTransceivers, PHashTable codecTable)
{
    STATUS retStatus = STATUS_SUCCESS;
    PSdpMediaDescription pMediaDescription = NULL;
    BOOL foundSsrc, isVideoMediaSection, isAudioMediaSection, isAudioCodec, isVideoCodec;
    UINT32 currentAttribute, currentMedia, ssrc;
    UINT64 data, payloadType;
    PDoubleListNode pCurNode = NULL;
    PKvsRtpTransceiver pKvsRtpTransceiver;
    RTC_CODEC codec;
    PCHAR end = NULL;

    // pTransceivers has one entry per remote audio/video m-line, in m-line order: the transceiver bound to that m-line.
    CHK_STATUS(doubleListGetHeadNode(pTransceivers, &pCurNode));
    for (currentMedia = 0; currentMedia < pRemoteSessionDescription->mediaCount && pCurNode != NULL; currentMedia++) {
        pMediaDescription = &(pRemoteSessionDescription->mediaDescriptions[currentMedia]);
        isVideoMediaSection = (STRNCMP(pMediaDescription->mediaName, MEDIA_SECTION_VIDEO_VALUE, ARRAY_SIZE(MEDIA_SECTION_VIDEO_VALUE) - 1) == 0);
        isAudioMediaSection = (STRNCMP(pMediaDescription->mediaName, MEDIA_SECTION_AUDIO_VALUE, ARRAY_SIZE(MEDIA_SECTION_AUDIO_VALUE) - 1) == 0);
        foundSsrc = FALSE;
        ssrc = 0;

        if (isVideoMediaSection || isAudioMediaSection) {
            CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
            pCurNode = pCurNode->pNext;
            pKvsRtpTransceiver = (PKvsRtpTransceiver) data;

            for (currentAttribute = 0; currentAttribute < pMediaDescription->mediaAttributesCount && !foundSsrc; currentAttribute++) {
                if (STRNCMP(pMediaDescription->sdpAttributes[currentAttribute].attributeName, SSRC_KEY,
                            STRLEN(pMediaDescription->sdpAttributes[currentAttribute].attributeName)) == 0) {
                    if ((end = STRCHR(pMediaDescription->sdpAttributes[currentAttribute].attributeValue, ' ')) != NULL) {
                        CHK_STATUS(STRTOUI32(pMediaDescription->sdpAttributes[currentAttribute].attributeValue, end, 10, &ssrc));
                        foundSsrc = TRUE;
                    }
                }
            }

            codec = pKvsRtpTransceiver->sender.track.codec;
            isVideoCodec = (codec == RTC_CODEC_VP8 || codec == RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE ||
                            codec == RTC_CODEC_H265);
            isAudioCodec = (codec == RTC_CODEC_MULAW || codec == RTC_CODEC_ALAW || codec == RTC_CODEC_OPUS);

            if (foundSsrc && pKvsRtpTransceiver->jitterBufferSsrc == 0 &&
                ((isVideoCodec && isVideoMediaSection) || (isAudioCodec && isAudioMediaSection))) {
                pKvsRtpTransceiver->jitterBufferSsrc = ssrc;
                pKvsRtpTransceiver->inboundStats.received.rtpStream.ssrc = ssrc;
                STRNCPY(pKvsRtpTransceiver->inboundStats.received.rtpStream.kind,
                        pKvsRtpTransceiver->transceiver.receiver.track.kind == MEDIA_STREAM_TRACK_KIND_VIDEO ? "video" : "audio",
                        ARRAY_SIZE(pKvsRtpTransceiver->inboundStats.received.rtpStream.kind));
                // Look up the payload type by codec, because sender.payloadType stays unset on a recvonly transceiver
                pKvsRtpTransceiver->pliEnabled = STATUS_SUCCEEDED(hashTableGet(codecTable, codec, &payloadType)) &&
                    mediaHasRtcpFeedback(pMediaDescription, payloadType, "nack pli");
            }
        }
    }

CleanUp:

    return retStatus;
}
