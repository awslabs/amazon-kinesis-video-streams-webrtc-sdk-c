#include "WebRTCClientTestFixture.h"

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

//
// Global memory allocation counter
//
UINT64 gTotalWebRtcClientMemoryUsage = 0;

//
// Global memory counter lock
//
MUTEX gTotalWebRtcClientMemoryMutex;

STATUS createRtpPacketWithSeqNum(UINT16 seqNum, PRtpPacket* ppRtpPacket)
{
    STATUS retStatus = STATUS_SUCCESS;
    BYTE payload[10];
    PRtpPacket pRtpPacket = NULL;

    CHK_STATUS(createRtpPacket(2, FALSE, FALSE, 0, FALSE, 96, seqNum, 100, 0x1234ABCD, NULL, 0, 0, NULL, payload, 10, &pRtpPacket));
    *ppRtpPacket = pRtpPacket;

    CHK_STATUS(createBytesFromRtpPacket(pRtpPacket, NULL, &pRtpPacket->rawPacketLength));
    CHK(NULL != (pRtpPacket->pRawPacket = (PBYTE) MEMALLOC(pRtpPacket->rawPacketLength)), STATUS_NOT_ENOUGH_MEMORY);
    CHK_STATUS(createBytesFromRtpPacket(pRtpPacket, pRtpPacket->pRawPacket, &pRtpPacket->rawPacketLength));

CleanUp:
    return retStatus;
}

static UINT32 readU16(const std::vector<BYTE>& buf, SIZE_T at)
{
    return (UINT32) ((buf[at] << 8) | buf[at + 1]);
}

static UINT32 readU24(const std::vector<BYTE>& buf, SIZE_T at)
{
    return (UINT32) ((buf[at] << 16) | (buf[at + 1] << 8) | buf[at + 2]);
}

std::vector<BYTE> dtlsHandshakeMessage(const std::vector<std::vector<BYTE>>& datagrams, BYTE type)
{
    std::vector<BYTE> body;
    SIZE_T pos, recordEnd, fragment, received = 0;
    UINT32 length, messageSeq = 0, offset, fragmentLength;
    BOOL found = FALSE;

    // Records: type, version, epoch, sequence number and length (13 bytes); only epoch 0 is unencrypted. Handshake
    // fragments: type, length, message_seq, fragment_offset and fragment_length (12 bytes).
    for (const std::vector<BYTE>& datagram : datagrams) {
        for (pos = 0; pos + 13 <= datagram.size(); pos = recordEnd) {
            recordEnd = MIN(datagram.size(), pos + 13 + readU16(datagram, pos + 11));
            if (datagram[pos] != 22 || readU16(datagram, pos + 3) != 0) {
                continue;
            }
            for (fragment = pos + 13; fragment + 12 <= recordEnd; fragment += 12 + fragmentLength) {
                length = readU24(datagram, fragment + 1);
                offset = readU24(datagram, fragment + 6);
                fragmentLength = readU24(datagram, fragment + 9);
                if (datagram[fragment] != type || fragment + 12 + fragmentLength > recordEnd || offset + fragmentLength > length ||
                    (found && (readU16(datagram, fragment + 4) != messageSeq || length != body.size()))) {
                    continue;
                }
                if (!found) {
                    found = TRUE;
                    messageSeq = readU16(datagram, fragment + 4);
                    body.resize(length);
                }
                MEMCPY(body.data() + offset, &datagram[fragment + 12], fragmentLength);
                received += fragmentLength;
            }
        }
    }

    // Retransmitted or overlapping fragments make received larger, never smaller
    if (received < body.size()) {
        body.clear();
    }

    return body;
}

std::vector<UINT16> dtlsClientHelloGroups(const std::vector<std::vector<BYTE>>& datagrams)
{
    std::vector<UINT16> groups;
    std::vector<BYTE> body = dtlsHandshakeMessage(datagrams, 1);
    SIZE_T pos, end = body.size(), extensionsEnd, extensionEnd, listEnd;

    // client_version and random, then session_id, cookie, cipher_suites and compression_methods
    pos = 2 + 32;
    if (pos + 1 > end) {
        return groups;
    }
    pos += 1 + body[pos];
    if (pos + 1 > end) {
        return groups;
    }
    pos += 1 + body[pos];
    if (pos + 2 > end) {
        return groups;
    }
    pos += 2 + readU16(body, pos);
    if (pos + 1 > end) {
        return groups;
    }
    pos += 1 + body[pos];
    if (pos + 2 > end) {
        return groups;
    }
    extensionsEnd = MIN(end, pos + 2 + readU16(body, pos));
    for (pos += 2; pos + 4 <= extensionsEnd; pos = extensionEnd) {
        extensionEnd = MIN(extensionsEnd, pos + 4 + readU16(body, pos + 2));
        if (readU16(body, pos) == 0x000a && pos + 6 <= extensionEnd) {
            listEnd = MIN(extensionEnd, pos + 6 + readU16(body, pos + 4));
            for (SIZE_T i = pos + 6; i + 2 <= listEnd; i += 2) {
                groups.push_back((UINT16) readU16(body, i));
            }
        }
    }

    return groups;
}

UINT16 dtlsServerKeyExchangeGroup(const std::vector<std::vector<BYTE>>& datagrams)
{
    std::vector<BYTE> body = dtlsHandshakeMessage(datagrams, 12);

    // ECParameters: curve_type named_curve (3), then the named group
    return body.size() >= 3 && body[0] == 3 ? (UINT16) readU16(body, 1) : 0;
}

WebRtcClientTestBase::WebRtcClientTestBase()
    : mSignalingClientHandle(INVALID_SIGNALING_CLIENT_HANDLE_VALUE), mAccessKey(NULL), mSecretKey(NULL), mSessionToken(NULL), mRegion(NULL),
      mCaCertPath(NULL), mAccessKeyIdSet(FALSE)
{
    // Initialize the endianness of the library
    initializeEndianness();

    SRAND(12345);

    mStreamingRotationPeriod = TEST_STREAMING_TOKEN_DURATION;
}

void WebRtcClientTestBase::SetUp()
{
    DLOGI("\nSetting up test: %s\n", GetTestName());
    mReadyFrameIndex = 0;
    mDroppedFrameIndex = 0;
    mExpectedFrameCount = 0;
    mExpectedDroppedFrameCount = 0;
    noNewThreads = FALSE;

    SET_INSTRUMENTED_ALLOCATORS();

    mLogLevel = LOG_LEVEL_DEBUG;

    PCHAR logLevelStr = GETENV(DEBUG_LOG_LEVEL_ENV_VAR);
    if (logLevelStr != NULL) {
        ASSERT_EQ(STATUS_SUCCESS, STRTOUI32(logLevelStr, NULL, 10, &mLogLevel));
    }

    SET_LOGGER_LOG_LEVEL(mLogLevel);

    if (STATUS_SUCCESS != initKvsWebRtc()) {
        DLOGE("Test initKvsWebRtc FAILED!!!!");
    }

    if (NULL != (mAccessKey = getenv(ACCESS_KEY_ENV_VAR))) {
        mAccessKeyIdSet = TRUE;
    }

    mSecretKey = getenv(SECRET_KEY_ENV_VAR);
    mSessionToken = getenv(SESSION_TOKEN_ENV_VAR);

    if (NULL == (mRegion = getenv(DEFAULT_REGION_ENV_VAR))) {
        mRegion = TEST_DEFAULT_REGION;
    }

    if (NULL == (mCaCertPath = getenv(CACERT_PATH_ENV_VAR))) {
        mCaCertPath = (PCHAR) DEFAULT_KVS_CACERT_PATH;
    }

    if (mAccessKey) {
        ASSERT_EQ(STATUS_SUCCESS,
                  createStaticCredentialProvider(mAccessKey, 0, mSecretKey, 0, mSessionToken, 0, MAX_UINT64, &mTestCredentialProvider));
    } else {
        mTestCredentialProvider = nullptr;
    }

    // Prepare the test channel name by prefixing with test channel name
    // and generating random chars replacing a potentially bad characters with '.'
    STRCPY(mChannelName, TEST_SIGNALING_CHANNEL_NAME);
    UINT32 testNameLen = STRLEN(TEST_SIGNALING_CHANNEL_NAME);
    const UINT32 randSize = 16;

    PCHAR pCur = &mChannelName[testNameLen];

    for (UINT32 i = 0; i < randSize; i++) {
        *pCur++ = SIGNALING_VALID_NAME_CHARS[RAND() % (ARRAY_SIZE(SIGNALING_VALID_NAME_CHARS) - 1)];
    }

    *pCur = '\0';
}

void WebRtcClientTestBase::TearDown()
{
    DLOGI("\nTearing down test: %s\n", GetTestName());

    deinitKvsWebRtc();
    // Need this sleep for threads in threadpool to close
    THREAD_SLEEP(400 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);

    freeStaticCredentialProvider(&mTestCredentialProvider);

    EXPECT_EQ(STATUS_SUCCESS, RESET_INSTRUMENTED_ALLOCATORS());
}

VOID WebRtcClientTestBase::initializeJitterBuffer(UINT32 expectedFrameCount, UINT32 expectedDroppedFrameCount, UINT32 rtpPacketCount)
{
    UINT32 i, timestamp;
    EXPECT_EQ(STATUS_SUCCESS,
              createJitterBuffer(testFrameReadyFunc, testFrameDroppedFunc, testDepayRtpFunc, DEFAULT_JITTER_BUFFER_MAX_LATENCY,
                                 TEST_JITTER_BUFFER_CLOCK_RATE, (UINT64) this, &mJitterBuffer));
    mExpectedFrameCount = expectedFrameCount;
    mFrame = NULL;
    if (expectedFrameCount > 0) {
        mPExpectedFrameArr = (PBYTE*) MEMALLOC(SIZEOF(PBYTE) * expectedFrameCount);
        mExpectedFrameSizeArr = (PUINT32) MEMALLOC(SIZEOF(UINT32) * expectedFrameCount);
    }
    mExpectedDroppedFrameCount = expectedDroppedFrameCount;
    if (expectedDroppedFrameCount > 0) {
        mExpectedDroppedFrameTimestampArr = (PUINT32) MEMALLOC(SIZEOF(UINT32) * expectedDroppedFrameCount);
    }

    mPRtpPackets = (PRtpPacket*) MEMALLOC(SIZEOF(PRtpPacket) * rtpPacketCount);
    mRtpPacketCount = rtpPacketCount;

    // Assume timestamp is on time unit ms for test
    for (i = 0, timestamp = 0; i < rtpPacketCount; i++, timestamp += 200) {
        EXPECT_EQ(STATUS_SUCCESS,
                  createRtpPacket(2, FALSE, FALSE, 0, FALSE, 96, i, timestamp, 0x1234ABCD, NULL, 0, 0, NULL, NULL, 0, mPRtpPackets + i));
    }
}

VOID WebRtcClientTestBase::setPayloadToFree()
{
    UINT32 i;
    for (i = 0; i < mRtpPacketCount; i++) {
        mPRtpPackets[i]->pRawPacket = mPRtpPackets[i]->payload;
    }
}

VOID WebRtcClientTestBase::clearJitterBufferForTest()
{
    UINT32 i;
    EXPECT_EQ(STATUS_SUCCESS, freeJitterBuffer(&mJitterBuffer));
    if (mExpectedFrameCount > 0) {
        for (i = 0; i < mExpectedFrameCount; i++) {
            MEMFREE(mPExpectedFrameArr[i]);
        }
        MEMFREE(mPExpectedFrameArr);
        MEMFREE(mExpectedFrameSizeArr);
    }
    if (mExpectedDroppedFrameCount > 0) {
        MEMFREE(mExpectedDroppedFrameTimestampArr);
    }
    MEMFREE(mPRtpPackets);
    EXPECT_EQ(mExpectedFrameCount, mReadyFrameIndex);
    EXPECT_EQ(mExpectedDroppedFrameCount, mDroppedFrameIndex);
    if (mFrame != NULL) {
        MEMFREE(mFrame);
    }
}

BOOL WebRtcClientTestBase::sentConnectivityCheck(PRtcPeerConnection pc)
{
    PIceAgent pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pPair;
    BOOL sent = FALSE;

    MUTEX_LOCK(pIceAgent->lock);
    doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode);
    for (; pCurNode != NULL && !sent; pCurNode = pCurNode->pNext) {
        pPair = (PIceCandidatePair) pCurNode->data;
        sent = pPair->state == ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS || pPair->state == ICE_CANDIDATE_PAIR_STATE_SUCCEEDED ||
            pPair->state == ICE_CANDIDATE_PAIR_STATE_FAILED;
    }
    MUTEX_UNLOCK(pIceAgent->lock);
    return sent;
}

std::vector<RTC_PEER_CONNECTION_STATE> WebRtcClientTestBase::waitForState(PeerConnectionStateRecorder& recorder, RTC_PEER_CONNECTION_STATE state,
                                                                          UINT64 timeout)
{
    std::vector<RTC_PEER_CONNECTION_STATE> states;
    UINT64 endTime = GETTIME() + timeout;

    do {
        {
            std::lock_guard<std::mutex> guard(recorder.lock);
            states = recorder.states;
        }
        for (auto it = states.begin(); it != states.end(); it++) {
            if (*it == state) {
                states.erase(it + 1, states.end());
                return states;
            }
        }
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    } while (GETTIME() < endTime);

    return states;
}

// Connect two RtcPeerConnections, and wait for them to be connected
// in the given amount of time. Return false if they don't go to connected in
// the expected amounted of time
bool WebRtcClientTestBase::connectTwoPeers(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc, PCHAR pOfferCertFingerprint,
                                           PCHAR pAnswerCertFingerprint)
{
    RtcSessionDescriptionInit sdp;
    PeerContainer offer;
    PeerContainer answer;
    this->noNewThreads = FALSE;

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        PPeerContainer container = (PPeerContainer)customData;
        if (candidateStr != NULL) {
            container->client->lock.lock();
            if(!container->client->noNewThreads) {
                container->client->threads.push_back(std::thread(
                    [container](std::string candidate) {
                        RtcIceCandidateInit iceCandidate;
                        EXPECT_EQ(STATUS_SUCCESS, deserializeRtcIceCandidateInit((PCHAR) candidate.c_str(), STRLEN(candidate.c_str()), &iceCandidate));
                        EXPECT_EQ(STATUS_SUCCESS, addIceCandidate((PRtcPeerConnection) container->pc, iceCandidate.candidate));
                    },
                    std::string(candidateStr)));
            }
            container->client->lock.unlock();
        }

    };

    auto onICECandidateHdlrDone = [](UINT64 customData, PCHAR candidateStr) -> void {
        UNUSED_PARAM(customData);
        UNUSED_PARAM(candidateStr);
    };

    offer.pc = offerPc;
    offer.client = this;
    answer.pc = answerPc;
    answer.client = this;

    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(offerPc, (UINT64) &answer, onICECandidateHdlr));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(answerPc, (UINT64) &offer, onICECandidateHdlr));

    auto onICEConnectionStateChangeHdlr = [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) -> void {
        PeerConnectionStateRecorder* pRecorder = (PeerConnectionStateRecorder*) customData;
        ATOMIC_INCREMENT(pRecorder->pStateChangeCount + newState);
        std::lock_guard<std::mutex> guard(pRecorder->lock);
        pRecorder->states.push_back(newState);
    };

    mOfferStates.pStateChangeCount = this->stateChangeCount;
    mAnswerStates.pStateChangeCount = this->stateChangeCount;
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(offerPc, (UINT64) &mOfferStates, onICEConnectionStateChangeHdlr));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(answerPc, (UINT64) &mAnswerStates, onICEConnectionStateChangeHdlr));

    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    if (!this->offerIceUfragOverride.empty()) {
        std::string offerSdp(sdp.sdp), attribute("a=ice-ufrag:");
        for (size_t pos = offerSdp.find(attribute); pos != std::string::npos; pos = offerSdp.find(attribute, pos)) {
            pos += attribute.size();
            offerSdp.replace(pos, offerSdp.find_first_of("\r\n", pos) - pos, this->offerIceUfragOverride);
        }
        STRNCPY(sdp.sdp, offerSdp.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    }
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    // Validate the cert fingerprint if we are asked to do so
    if (pOfferCertFingerprint != NULL) {
        EXPECT_NE((PCHAR) NULL, STRSTR(sdp.sdp, pOfferCertFingerprint));
    }

    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));
    // On Linux CI, sendto() can fail with EPERM when both peers send their first check at the same moment. The SDK then
    // fails that pair for good, so the answerer sends first.
    if (this->answererChecksFirst) {
        UINT64 waitStart = GETTIME();
        while (!sentConnectivityCheck(answerPc) && GETTIME() - waitStart < TEST_ANSWERER_FIRST_CHECK_TIMEOUT) {
            THREAD_SLEEP(TEST_ANSWERER_FIRST_CHECK_POLL_INTERVAL);
        }
        DLOGD("Waited %" PRIu64 " ms for the answerer's first connectivity check", (GETTIME() - waitStart) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

    if (pAnswerCertFingerprint != NULL) {
        EXPECT_NE((PCHAR) NULL, STRSTR(sdp.sdp, pAnswerCertFingerprint));
    }

    for (UINT32 i = 0; i <= this->connectTimeoutSeconds && ATOMIC_LOAD(&this->stateChangeCount[RTC_PEER_CONNECTION_STATE_CONNECTED]) != 2; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    this->lock.lock();
    //join all threads before leaving
    for (auto& th : this->threads) th.join();

    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(offerPc, (UINT64) 0, onICECandidateHdlrDone));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(answerPc, (UINT64) 0, onICECandidateHdlrDone));


    return ATOMIC_LOAD(&this->stateChangeCount[RTC_PEER_CONNECTION_STATE_CONNECTED]) == 2;
}

// Create track and transceiver and adds to PeerConnection
void WebRtcClientTestBase::addTrackToPeerConnection(PRtcPeerConnection pRtcPeerConnection, PRtcMediaStreamTrack track,
                                                    PRtcRtpTransceiver* transceiver, RTC_CODEC codec, MEDIA_STREAM_TRACK_KIND kind)
{
    MEMSET(track, 0x00, SIZEOF(RtcMediaStreamTrack));

    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, codec));

    track->kind = kind;
    track->codec = codec;
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(track->streamId, MAX_MEDIA_STREAM_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(track->trackId, MAX_MEDIA_STREAM_ID_LEN));

    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, track, NULL, transceiver));
}

void WebRtcClientTestBase::getIceServers(PRtcConfiguration pRtcConfiguration)
{
    UINT32 i, j, iceConfigCount = 0, uriCount;
    PIceConfigInfo pIceConfigInfo = NULL;

    // Assume signaling client is already created.
    // ASSERT (not EXPECT): on failure the out-params are never written, and
    // continuing would iterate a garbage count / dereference a garbage pointer
    // and crash the whole test binary instead of failing the test.
    ASSERT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfoCount(mSignalingClientHandle, &iceConfigCount));

    // Set the  STUN server
    SNPRINTF(pRtcConfiguration->iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    for (uriCount = 0, i = 0; i < iceConfigCount; i++) {
        ASSERT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfo(mSignalingClientHandle, i, &pIceConfigInfo));
        ASSERT_NE(nullptr, pIceConfigInfo);
        for (j = 0; j < pIceConfigInfo->uriCount; j++) {
            STRNCPY(pRtcConfiguration->iceServers[uriCount + 1].urls, pIceConfigInfo->uris[j], MAX_ICE_CONFIG_URI_LEN);
            STRNCPY(pRtcConfiguration->iceServers[uriCount + 1].credential, pIceConfigInfo->password, MAX_ICE_CONFIG_CREDENTIAL_LEN);
            STRNCPY(pRtcConfiguration->iceServers[uriCount + 1].username, pIceConfigInfo->userName, MAX_ICE_CONFIG_USER_NAME_LEN);

            uriCount++;
        }
    }
}

PCHAR WebRtcClientTestBase::GetTestName()
{
    return (PCHAR)::testing::UnitTest::GetInstance()->current_test_info()->test_case_name();
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
