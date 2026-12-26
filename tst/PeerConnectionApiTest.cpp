#include "WebRTCClientTestFixture.h"
#include <functional>
#include <utility>

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class PeerConnectionApiTest : public WebRtcClientTestBase {};

TEST_F(PeerConnectionApiTest, deserializeRtcIceCandidateInit)
{
    RtcIceCandidateInit rtcIceCandidateInit;

    MEMSET(&rtcIceCandidateInit, 0x00, SIZEOF(rtcIceCandidateInit));

    auto notAnObject = "helloWorld";
    EXPECT_EQ(deserializeRtcIceCandidateInit((PCHAR) notAnObject, STRLEN(notAnObject), &rtcIceCandidateInit), STATUS_INVALID_API_CALL_RETURN_JSON);

    auto emptyObject = "{}";
    EXPECT_EQ(deserializeRtcIceCandidateInit((PCHAR) emptyObject, STRLEN(emptyObject), &rtcIceCandidateInit), STATUS_INVALID_API_CALL_RETURN_JSON);

    auto noCandidate = "{randomKey: \"randomValue\"}";
    EXPECT_EQ(deserializeRtcIceCandidateInit((PCHAR) noCandidate, STRLEN(noCandidate), &rtcIceCandidateInit), STATUS_ICE_CANDIDATE_MISSING_CANDIDATE);

    auto keyNoValue = "{1,2,3,4,5}candidate";
    EXPECT_EQ(deserializeRtcIceCandidateInit((PCHAR) keyNoValue, STRLEN(keyNoValue), &rtcIceCandidateInit), STATUS_ICE_CANDIDATE_MISSING_CANDIDATE);

    auto validCandidate = "{candidate: \"foobar\"}";
    EXPECT_EQ(deserializeRtcIceCandidateInit((PCHAR) validCandidate, STRLEN(validCandidate), &rtcIceCandidateInit), STATUS_SUCCESS);
    EXPECT_STREQ(rtcIceCandidateInit.candidate, "foobar");

    auto validCandidate2 = "{candidate: \"candidate: 1 2 3\", \"sdpMid\": 0}";
    EXPECT_EQ(deserializeRtcIceCandidateInit((PCHAR) validCandidate2, STRLEN(validCandidate2), &rtcIceCandidateInit), STATUS_SUCCESS);
    EXPECT_STREQ(rtcIceCandidateInit.candidate, "candidate: 1 2 3");

    std::string oversizedCandidate = "{candidate: \"";
    oversizedCandidate += std::string(MAX_ICE_CANDIDATE_INIT_CANDIDATE_LEN + 10, 'A');
    oversizedCandidate += "\"}";
    EXPECT_EQ(deserializeRtcIceCandidateInit((PCHAR) oversizedCandidate.c_str(), STRLEN(oversizedCandidate.c_str()), &rtcIceCandidateInit),
              STATUS_ICE_CANDIDATE_INIT_MALFORMED);

    std::string maxLengthCandidate = "{candidate: \"";
    maxLengthCandidate += std::string(MAX_ICE_CANDIDATE_INIT_CANDIDATE_LEN, 'B');
    maxLengthCandidate += "\"}";
    EXPECT_EQ(deserializeRtcIceCandidateInit((PCHAR) maxLengthCandidate.c_str(), STRLEN(maxLengthCandidate.c_str()), &rtcIceCandidateInit), STATUS_SUCCESS);
}

TEST_F(PeerConnectionApiTest, serializeSessionDescriptionInit)
{
    RtcSessionDescriptionInit rtcSessionDescriptionInit;
    UINT32 sessionDescriptionJSONLen = 0;
    CHAR sessionDescriptionJSON[500] = {0};

    MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));

    EXPECT_EQ(serializeSessionDescriptionInit(NULL, sessionDescriptionJSON, &sessionDescriptionJSONLen), STATUS_NULL_ARG);
    EXPECT_EQ(serializeSessionDescriptionInit(&rtcSessionDescriptionInit, sessionDescriptionJSON, NULL), STATUS_NULL_ARG);

    STRCPY(rtcSessionDescriptionInit.sdp, "KVS\nWebRTC\nSDP\nValue\n");
    rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
    sessionDescriptionJSONLen = 500;

    EXPECT_EQ(serializeSessionDescriptionInit(&rtcSessionDescriptionInit, sessionDescriptionJSON, &sessionDescriptionJSONLen), STATUS_SUCCESS);
    EXPECT_STREQ(sessionDescriptionJSON, "{\"type\": \"offer\", \"sdp\": \"KVS\\r\\nWebRTC\\r\\nSDP\\r\\nValue\\r\\n\"}");
}

TEST_F(PeerConnectionApiTest, suppliedCertificatesVariation)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pRtcPeerConnection;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;

    // Private key is null but the size is not zero
    configuration.certificates[0].pCertificate = (PBYTE) 1;
    configuration.certificates[0].certificateSize = 0;
    configuration.certificates[0].pPrivateKey = NULL;
    configuration.certificates[0].privateKeySize = 1;
    EXPECT_EQ(STATUS_SSL_INVALID_CERTIFICATE_BITS, createPeerConnection(&configuration, &pRtcPeerConnection));

    // Private key is null but the size is not zero with specified size for the cert
    configuration.certificates[0].pCertificate = (PBYTE) 1;
    configuration.certificates[0].certificateSize = 100;
    configuration.certificates[0].pPrivateKey = NULL;
    configuration.certificates[0].privateKeySize = 1;
    EXPECT_EQ(STATUS_SSL_INVALID_CERTIFICATE_BITS, createPeerConnection(&configuration, &pRtcPeerConnection));

    // Bad private key size later in the chain that should be ignored
    configuration.certificates[0].pCertificate = NULL;
    configuration.certificates[0].certificateSize = 0;
    configuration.certificates[0].pPrivateKey = NULL;
    configuration.certificates[0].privateKeySize = 1;
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));

    // Bad private key size later in the chain with cert size not zero that should be ignored
    configuration.certificates[0].pCertificate = NULL;
    configuration.certificates[0].certificateSize = 100;
    configuration.certificates[0].pPrivateKey = NULL;
    configuration.certificates[0].privateKeySize = 1;
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(PeerConnectionApiTest, deserializeSessionDescriptionInit)
{
    RtcSessionDescriptionInit rtcSessionDescriptionInit;
    MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));

    auto notAnObject = "helloWorld";
    EXPECT_EQ(deserializeSessionDescriptionInit((PCHAR) notAnObject, STRLEN(notAnObject), &rtcSessionDescriptionInit),
              STATUS_INVALID_API_CALL_RETURN_JSON);

    auto emptyObject = "{}";
    EXPECT_EQ(deserializeSessionDescriptionInit((PCHAR) emptyObject, STRLEN(emptyObject), &rtcSessionDescriptionInit),
              STATUS_INVALID_API_CALL_RETURN_JSON);

    auto noSDPKey = "{type: \"offer\"}";
    EXPECT_EQ(deserializeSessionDescriptionInit((PCHAR) noSDPKey, STRLEN(noSDPKey), &rtcSessionDescriptionInit),
              STATUS_SESSION_DESCRIPTION_INIT_MISSING_SDP);

    auto noTypeKey = "{\"sdp\": \"KVS\\r\\nWebRTC\\r\\nSDP\\r\\nValue\\r\\n\"}";
    EXPECT_EQ(deserializeSessionDescriptionInit((PCHAR) noTypeKey, STRLEN(noTypeKey), &rtcSessionDescriptionInit),
              STATUS_SESSION_DESCRIPTION_INIT_MISSING_TYPE);

    auto invalidTypeKey = "{sdp: \"kvsSdp\", type: \"foobar\"}";
    EXPECT_EQ(deserializeSessionDescriptionInit((PCHAR) invalidTypeKey, STRLEN(invalidTypeKey), &rtcSessionDescriptionInit),
              STATUS_SESSION_DESCRIPTION_INIT_INVALID_TYPE);

    auto keyNoValue = "{1,2,3,4,5}sdp";
    EXPECT_EQ(deserializeSessionDescriptionInit((PCHAR) keyNoValue, STRLEN(keyNoValue), &rtcSessionDescriptionInit),
              STATUS_SESSION_DESCRIPTION_INIT_MISSING_SDP);

    auto validSessionDescriptionInit = "{sdp: \"KVS\\r\\nWebRTC\\r\\nSDP\\r\\nValue\\r\\n\", type: \"offer\"}";
    EXPECT_EQ(deserializeSessionDescriptionInit((PCHAR) validSessionDescriptionInit, STRLEN(validSessionDescriptionInit), &rtcSessionDescriptionInit),
              STATUS_SUCCESS);
    EXPECT_STREQ(rtcSessionDescriptionInit.sdp, "KVS\r\nWebRTC\r\nSDP\r\nValue\r\n");
    EXPECT_EQ(rtcSessionDescriptionInit.type, SDP_TYPE_OFFER);
}

TEST_F(PeerConnectionApiTest, fmtpForPayloadType)
{
    auto rawSessionDescription = R"(v=0
o=- 686950092 1576880200 IN IP4 0.0.0.0
s=-
t=0 0
m=audio 9 UDP/TLS/RTP/SAVPF 109
a=rtpmap:109 opus/48000/2
a=fmtp:109 minptime=10;useinbandfec=1
m=video 9 UDP/TLS/RTP/SAVPF 97
a=rtpmap:97 H264/90000
a=fmtp:97 profile-level-id=42e01f;level-asymmetry-allowed=1
)";

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(deserializeSessionDescription(&sessionDescription, (PCHAR) rawSessionDescription), STATUS_SUCCESS);

    EXPECT_STREQ(fmtpForPayloadType(97, &sessionDescription), "profile-level-id=42e01f;level-asymmetry-allowed=1");
    EXPECT_STREQ(fmtpForPayloadType(109, &sessionDescription), "minptime=10;useinbandfec=1");
    EXPECT_STREQ(fmtpForPayloadType(25, &sessionDescription), NULL);
}

TEST_F(PeerConnectionApiTest, CONVERT_TIMESTAMP_TO_RTP_BigTimestamp)
{
    UINT64 timestamp = 16034753564030000;
    UINT64 rtpTimestamp = CONVERT_TIMESTAMP_TO_RTP(VIDEO_CLOCKRATE, timestamp);
    EXPECT_EQ(144312782076270, rtpTimestamp);
}

TEST_F(PeerConnectionApiTest, CONVERT_TIMESTAMP_TO_RTP_MacroWithMathOperations)
{
    UINT64 rtpTimestamp = CONVERT_TIMESTAMP_TO_RTP(40000 + 50000, HUNDREDS_OF_NANOS_IN_A_SECOND);
    EXPECT_EQ(90000, rtpTimestamp);

    rtpTimestamp = CONVERT_TIMESTAMP_TO_RTP(90000, HUNDREDS_OF_NANOS_IN_A_SECOND + HUNDREDS_OF_NANOS_IN_A_SECOND);
    EXPECT_EQ(180000, rtpTimestamp);
}

RTC_PEER_CONNECTION_STATE fromIceAgentState(PRtcPeerConnection pRtcPeerConnection, UINT64 iceConnectionState)
{
    ((PKvsPeerConnection) pRtcPeerConnection)->connectionState = RTC_PEER_CONNECTION_STATE_NONE;
    RTC_PEER_CONNECTION_STATE state = RTC_PEER_CONNECTION_STATE_NONE;
    peerConnectionOnConnectionStateChange(pRtcPeerConnection, (UINT64) &state, [](UINT64 state64, RTC_PEER_CONNECTION_STATE newState) {
        *(RTC_PEER_CONNECTION_STATE*) state64 = newState;
    });
    onIceConnectionStateChange((UINT64) pRtcPeerConnection, iceConnectionState);
    return state;
}

TEST_F(PeerConnectionApiTest, connectionState)
{
    PRtcPeerConnection pc = nullptr;
    RtcConfiguration config{};
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pc));
    EXPECT_EQ(RTC_PEER_CONNECTION_STATE_NEW, fromIceAgentState(pc, ICE_AGENT_STATE_NEW));
    EXPECT_EQ(RTC_PEER_CONNECTION_STATE_CONNECTING, fromIceAgentState(pc, ICE_AGENT_STATE_CHECK_CONNECTION));
    // RTC_PEER_CONNECTION_STATE is set to CONNECTED only when dtls is connected therefore ICE_AGENT_STATE_CONNECTED is still considered CONNECTING
    EXPECT_EQ(RTC_PEER_CONNECTION_STATE_CONNECTING, fromIceAgentState(pc, ICE_AGENT_STATE_CONNECTED));
    EXPECT_EQ(RTC_PEER_CONNECTION_STATE_CONNECTING, fromIceAgentState(pc, ICE_AGENT_STATE_NOMINATING));
    EXPECT_EQ(RTC_PEER_CONNECTION_STATE_CONNECTING, fromIceAgentState(pc, ICE_AGENT_STATE_READY));
    EXPECT_EQ(RTC_PEER_CONNECTION_STATE_DISCONNECTED, fromIceAgentState(pc, ICE_AGENT_STATE_DISCONNECTED));
    EXPECT_EQ(RTC_PEER_CONNECTION_STATE_FAILED, fromIceAgentState(pc, ICE_AGENT_STATE_FAILED));

    closePeerConnection(pc);
    freePeerConnection(&pc);
}

// Records every state the peer connection reports, in order
std::vector<RTC_PEER_CONNECTION_STATE> recordStateChanges(PRtcPeerConnection pRtcPeerConnection, RTC_PEER_CONNECTION_STATE startState,
                                                          std::function<VOID()> change)
{
    std::vector<RTC_PEER_CONNECTION_STATE> states;
    ((PKvsPeerConnection) pRtcPeerConnection)->connectionState = startState;
    peerConnectionOnConnectionStateChange(pRtcPeerConnection, (UINT64) &states, [](UINT64 states64, RTC_PEER_CONNECTION_STATE newState) {
        ((std::vector<RTC_PEER_CONNECTION_STATE>*) states64)->push_back(newState);
    });
    change();
    // states goes out of scope on return. With mbedTLS, closePeerConnection() reports CLOSED even before DTLS starts
    peerConnectionOnConnectionStateChange(pRtcPeerConnection, 0, [](UINT64, RTC_PEER_CONNECTION_STATE) {});
    return states;
}

// Lost consent from each state: a CONNECTED peer connection reports DISCONNECTED, then FAILED. Any other state goes to
// FAILED directly, and FAILED and CLOSED do not change
TEST_F(PeerConnectionApiTest, failPeerConnectionOnConsentExpiryFromEveryState)
{
    PRtcPeerConnection pc = nullptr;
    RtcConfiguration config{};
    std::vector<RTC_PEER_CONNECTION_STATE> expectedSequence;
    RTC_PEER_CONNECTION_STATE expectedFinalState;
    UINT32 startState;

    EXPECT_EQ(STATUS_NULL_ARG, failPeerConnectionOnConsentExpiry(NULL));
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pc));

    for (startState = RTC_PEER_CONNECTION_STATE_NONE; startState < RTC_PEER_CONNECTION_TOTAL_STATE_COUNT; startState++) {
        switch (startState) {
            case RTC_PEER_CONNECTION_STATE_CONNECTED:
                expectedSequence = {RTC_PEER_CONNECTION_STATE_DISCONNECTED, RTC_PEER_CONNECTION_STATE_FAILED};
                expectedFinalState = RTC_PEER_CONNECTION_STATE_FAILED;
                break;
            case RTC_PEER_CONNECTION_STATE_FAILED:
            case RTC_PEER_CONNECTION_STATE_CLOSED:
                expectedSequence = {};
                expectedFinalState = (RTC_PEER_CONNECTION_STATE) startState;
                break;
            default:
                expectedSequence = {RTC_PEER_CONNECTION_STATE_FAILED};
                expectedFinalState = RTC_PEER_CONNECTION_STATE_FAILED;
                break;
        }

        EXPECT_EQ(expectedSequence,
                  recordStateChanges(pc, (RTC_PEER_CONNECTION_STATE) startState,
                                     [&]() { EXPECT_EQ(STATUS_SUCCESS, failPeerConnectionOnConsentExpiry((PKvsPeerConnection) pc)); }))
            << "start state " << startState;
        EXPECT_EQ(expectedFinalState, ((PKvsPeerConnection) pc)->connectionState) << "start state " << startState;
    }

    ((PKvsPeerConnection) pc)->connectionState = RTC_PEER_CONNECTION_STATE_NONE;
    closePeerConnection(pc);
    freePeerConnection(&pc);
}

// An inbound DTLS record reports CONNECTED (onInboundPacket). One that arrives while the DISCONNECTED callback runs does
// not bring the peer connection back to CONNECTED
TEST_F(PeerConnectionApiTest, failPeerConnectionOnConsentExpiryWithInboundDtlsRecord)
{
    PRtcPeerConnection pc = nullptr;
    RtcConfiguration config{};
    std::vector<RTC_PEER_CONNECTION_STATE> expectedSequence = {RTC_PEER_CONNECTION_STATE_DISCONNECTED, RTC_PEER_CONNECTION_STATE_FAILED};
    std::pair<PKvsPeerConnection, std::vector<RTC_PEER_CONNECTION_STATE>> context;
    auto onStateChange = [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) {
        auto pContext = (std::pair<PKvsPeerConnection, std::vector<RTC_PEER_CONNECTION_STATE>>*) customData;
        pContext->second.push_back(newState);
        changePeerConnectionState(pContext->first, RTC_PEER_CONNECTION_STATE_CONNECTED);
    };

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pc));
    context.first = (PKvsPeerConnection) pc;
    context.first->connectionState = RTC_PEER_CONNECTION_STATE_CONNECTED;
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(pc, (UINT64) &context, onStateChange));

    EXPECT_EQ(STATUS_SUCCESS, failPeerConnectionOnConsentExpiry(context.first));
    EXPECT_EQ(expectedSequence, context.second);
    EXPECT_EQ(RTC_PEER_CONNECTION_STATE_FAILED, context.first->connectionState);

    closePeerConnection(pc);
    freePeerConnection(&pc);
}

// ICE failing from CONNECTED: lost consent reports DISCONNECTED, then FAILED. Any other reason reports FAILED only
TEST_F(PeerConnectionApiTest, connectionStateIceFailedReason)
{
    PRtcPeerConnection pc = nullptr;
    RtcConfiguration config{};
    std::vector<std::pair<STATUS, std::vector<RTC_PEER_CONNECTION_STATE>>> cases = {
        {STATUS_ICE_CONSENT_EXPIRED, {RTC_PEER_CONNECTION_STATE_DISCONNECTED, RTC_PEER_CONNECTION_STATE_FAILED}},
        {STATUS_SUCCESS, {RTC_PEER_CONNECTION_STATE_FAILED}},
        {STATUS_ICE_FAILED_TO_RECOVER_FROM_DISCONNECTION, {RTC_PEER_CONNECTION_STATE_FAILED}},
        {STATUS_ICE_NO_AVAILABLE_ICE_CANDIDATE_PAIR, {RTC_PEER_CONNECTION_STATE_FAILED}},
        {STATUS_SOCKET_CONNECTION_CLOSED_ALREADY, {RTC_PEER_CONNECTION_STATE_FAILED}},
    };
    PIceAgent pIceAgent;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pc));
    pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;

    for (auto& testCase : cases) {
        auto& expectedSequence = testCase.second;
        EXPECT_EQ(STATUS_SUCCESS, iceAgentFatalError(pIceAgent, testCase.first));
        EXPECT_EQ(
            expectedSequence,
            recordStateChanges(pc, RTC_PEER_CONNECTION_STATE_CONNECTED, [&]() { onIceConnectionStateChange((UINT64) pc, ICE_AGENT_STATE_FAILED); }))
            << "ICE status 0x" << std::hex << testCase.first;
    }

    EXPECT_EQ(STATUS_SUCCESS, iceAgentFatalError(pIceAgent, STATUS_SUCCESS));
    ((PKvsPeerConnection) pc)->connectionState = RTC_PEER_CONNECTION_STATE_NONE;
    closePeerConnection(pc);
    freePeerConnection(&pc);
}

TEST_F(PeerConnectionApiTest, peerConnectionUpdateIceServersNullArgs)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    RtcConfiguration configuration;
    RtcIceServer iceServers[1];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(iceServers, 0x00, SIZEOF(iceServers));
    SNPRINTF(iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, "stun:stun.kinesisvideo.us-west-2.amazonaws.com:443");

    // NULL peer connection
    EXPECT_EQ(STATUS_NULL_ARG, peerConnectionUpdateIceServers(NULL, iceServers, 1));

    // NULL ice servers array
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_NULL_ARG, peerConnectionUpdateIceServers(pRtcPeerConnection, NULL, 1));

    // Zero count
    EXPECT_EQ(STATUS_INVALID_ARG, peerConnectionUpdateIceServers(pRtcPeerConnection, iceServers, 0));

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(PeerConnectionApiTest, peerConnectionUpdateIceServersSuccess)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    RtcConfiguration configuration;
    RtcIceServer iceServers[1];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(iceServers, 0x00, SIZEOF(iceServers));
    SNPRINTF(iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, "stun:stun.kinesisvideo.us-west-2.amazonaws.com:443");

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionUpdateIceServers(pRtcPeerConnection, iceServers, 1));

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(PeerConnectionApiTest, writeFrameRejectsFramesLargerThanMaximumOutboundFrameSize)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PRtcRtpTransceiver pTransceiver = NULL;
    RtcConfiguration configuration;
    RtcMediaStreamTrack track;
    Frame frame;
    UINT64 encodedBytesTarget;
    PBYTE pData = (PBYTE) MEMCALLOC(1, MAX_OUTBOUND_FRAME_SIZE_BYTES + 1);
    ASSERT_NE(nullptr, pData);

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));
    MEMSET(&frame, 0x00, SIZEOF(Frame));
    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");
    frame.frameData = pData;

    // MAX_OUTBOUND_FRAME_SIZE_BYTES is accepted by the size check (not connected, so SRTP is not ready), one byte more is rejected.
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, track.codec));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, NULL, &pTransceiver));
    frame.size = MAX_OUTBOUND_FRAME_SIZE_BYTES;
    EXPECT_EQ(STATUS_SRTP_NOT_READY_YET, writeFrame(pTransceiver, &frame));
    frame.size = MAX_OUTBOUND_FRAME_SIZE_BYTES + 1;
    encodedBytesTarget = ((PKvsRtpTransceiver) pTransceiver)->outboundStats.totalEncodedBytesTarget;
    EXPECT_EQ(STATUS_RTP_OUTBOUND_FRAME_TOO_LARGE, writeFrame(pTransceiver, &frame));
    // A rejected frame is not counted in the outbound stats
    EXPECT_EQ(encodedBytesTarget, ((PKvsRtpTransceiver) pTransceiver)->outboundStats.totalEncodedBytesTarget);
    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);

    MEMFREE(pData);
}

struct FrameDroppedRecord {
    UINT32 count;
    UINT32 timestamp;
};

// A received frame over the jitter buffer's maximum frame size is dropped, counted in the inbound stats, and reported through the callback
TEST_F(PeerConnectionApiTest, receivedFrameLargerThanMaximumInboundFrameSizeIsCountedAsDropped)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PRtcRtpTransceiver pTransceiver = NULL;
    PKvsRtpTransceiver pKvsRtpTransceiver;
    RtcConfiguration configuration;
    RtcMediaStreamTrack track;
    PRtpPacket pRtpPacket;
    PBYTE payload;
    // Two single NAL unit packets at timestamp 1000, over MAX_INBOUND_FRAME_SIZE_BYTES together once depayloaded with their start codes,
    // then one at timestamp 4000
    UINT16 sequenceNumbers[] = {0, 1, 2};
    UINT32 timestamps[] = {1000, 1000, 4000};
    BYTE naluHeaders[] = {0x65, 0x65, 0x41};
    UINT32 payloadLengths[] = {MAX_INBOUND_FRAME_SIZE_BYTES / 2, MAX_INBOUND_FRAME_SIZE_BYTES / 2, 5};
    UINT32 i;
    FrameDroppedRecord record = {0, 0};
    auto onFrameDropped = [](UINT64 customData, UINT32 timestamp) -> void {
        FrameDroppedRecord* pRecord = (FrameDroppedRecord*) customData;
        pRecord->count++;
        pRecord->timestamp = timestamp;
    };

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));
    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, track.codec));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, NULL, &pTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, transceiverOnFrameDropped(pTransceiver, (UINT64) &record, onFrameDropped));
    pKvsRtpTransceiver = (PKvsRtpTransceiver) pTransceiver;

    for (i = 0; i < ARRAY_SIZE(sequenceNumbers); i++) {
        pRtpPacket = NULL;
        payload = (PBYTE) MEMCALLOC(1, payloadLengths[i]);
        payload[0] = naluHeaders[i];
        EXPECT_EQ(STATUS_SUCCESS,
                  createRtpPacket(2, FALSE, FALSE, 0, FALSE, 96, sequenceNumbers[i], timestamps[i], 0x1234ABCD, NULL, 0, 0, NULL, payload,
                                  payloadLengths[i], &pRtpPacket));
        pRtpPacket->pRawPacket = payload;
        pRtpPacket->receivedTime = GETTIME();
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(pKvsRtpTransceiver->pJitterBuffer, pRtpPacket, NULL));
    }
    EXPECT_EQ(1, pKvsRtpTransceiver->inboundStats.received.framesDropped);
    EXPECT_EQ(0, pKvsRtpTransceiver->inboundStats.framesReceived);
    EXPECT_EQ(1, record.count);
    EXPECT_EQ(1000, record.timestamp);

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(PeerConnectionApiTest, transceiverOnFrameDroppedNullArgs)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PRtcRtpTransceiver pTransceiver = NULL;
    RtcConfiguration configuration;
    RtcMediaStreamTrack track;
    auto onFrameDropped = [](UINT64 customData, UINT32 timestamp) -> void {
        UNUSED_PARAM(customData);
        UNUSED_PARAM(timestamp);
    };

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));
    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, track.codec));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, NULL, &pTransceiver));

    EXPECT_EQ(STATUS_NULL_ARG, transceiverOnFrameDropped(NULL, 0, onFrameDropped));
    EXPECT_EQ(STATUS_NULL_ARG, transceiverOnFrameDropped(pTransceiver, 0, NULL));
    EXPECT_EQ(STATUS_SUCCESS, transceiverOnFrameDropped(pTransceiver, 0, onFrameDropped));

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

// A frame lost on the network makes the jitter buffer drop a frame once its latency runs out. The app hears about it through the callback.
// The frames the jitter buffer still holds when the transceiver is freed do not fire the callback.
TEST_F(PeerConnectionApiTest, frameDroppedCallbackFiresWhenAFrameIsLost)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PRtcRtpTransceiver pTransceiver = NULL;
    PKvsRtpTransceiver pKvsRtpTransceiver;
    RtcConfiguration configuration;
    RtcMediaStreamTrack track;
    PRtpPacket pRtpPacket;
    PBYTE payload;
    FrameDroppedRecord record = {0, 0};
    auto onFrameDropped = [](UINT64 customData, UINT32 timestamp) -> void {
        FrameDroppedRecord* pRecord = (FrameDroppedRecord*) customData;
        pRecord->count++;
        pRecord->timestamp = timestamp;
    };
    // Single NAL unit packets, one per frame. The frames at sequence numbers 1 and 3 are lost.
    // Timestamp 204000 is past the 2 second (180000 at 90 kHz) jitter buffer latency of timestamp 1000, so the frame at 1000 is dropped.
    // The frame at 204000 is still waiting for sequence number 3 when the transceiver is freed.
    UINT16 sequenceNumbers[] = {0, 2, 4};
    UINT32 timestamps[] = {1000, 204000, 207000};
    BYTE naluHeaders[] = {0x65, 0x41, 0x41};
    UINT32 payloadLength = 5;
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));
    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, track.codec));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, NULL, &pTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, transceiverOnFrameDropped(pTransceiver, (UINT64) &record, onFrameDropped));
    pKvsRtpTransceiver = (PKvsRtpTransceiver) pTransceiver;

    for (i = 0; i < ARRAY_SIZE(sequenceNumbers); i++) {
        pRtpPacket = NULL;
        payload = (PBYTE) MEMCALLOC(1, payloadLength);
        payload[0] = naluHeaders[i];
        EXPECT_EQ(STATUS_SUCCESS,
                  createRtpPacket(2, FALSE, FALSE, 0, FALSE, 96, sequenceNumbers[i], timestamps[i], 0x1234ABCD, NULL, 0, 0, NULL, payload,
                                  payloadLength, &pRtpPacket));
        pRtpPacket->pRawPacket = payload;
        pRtpPacket->receivedTime = GETTIME();
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(pKvsRtpTransceiver->pJitterBuffer, pRtpPacket, NULL));
    }
    EXPECT_EQ(1, record.count);
    EXPECT_EQ(1000, record.timestamp);
    EXPECT_EQ(1, pKvsRtpTransceiver->inboundStats.received.framesDropped);

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
    EXPECT_EQ(1, record.count);
}

TEST_F(PeerConnectionApiTest, peerConnectionUpdateIceServersDuplicate)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    RtcConfiguration configuration;
    RtcIceServer iceServers[1];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection without any ICE servers
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));

    // Add a STUN server via the update API
    MEMSET(iceServers, 0x00, SIZEOF(iceServers));
    SNPRINTF(iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, "stun:stun.kinesisvideo.us-west-2.amazonaws.com:443");
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionUpdateIceServers(pRtcPeerConnection, iceServers, 1));

    // Try to add the same server again -- should succeed with duplicate silently skipped
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionUpdateIceServers(pRtcPeerConnection, iceServers, 1));

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

// With iceServersFinal set, no ICE servers may be added later: the call is rejected before anything changes.
TEST_F(PeerConnectionApiTest, peerConnectionUpdateIceServersRejectedWhenIceServersFinal)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    RtcConfiguration configuration;
    RtcIceServer iceServers[1];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(iceServers, 0x00, SIZEOF(iceServers));
    configuration.kvsRtcConfiguration.iceServersFinal = TRUE;
    SNPRINTF(iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, "turn:127.0.0.1:3478?transport=udp");
    STRCPY(iceServers[0].username, "user");
    STRCPY(iceServers[0].credential, "pass");

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_ICE_SERVERS_FINAL, peerConnectionUpdateIceServers(pRtcPeerConnection, iceServers, 1));
    EXPECT_EQ(0, ((PKvsPeerConnection) pRtcPeerConnection)->pIceAgent->iceServersCount);

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

// Host candidates only, with the gathering timeout far away: with iceServersFinal set, gathering must end long before it.
TEST_F(PeerConnectionApiTest, iceServersFinalCompletesGatheringBeforeTimeout)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit offer;
    std::atomic<bool> gatheringDone(false);
    UINT64 deadline;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&offer, 0x00, SIZEOF(offer));
    configuration.kvsRtcConfiguration.iceLocalCandidateGatheringTimeout = 60 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    configuration.kvsRtcConfiguration.iceServersFinal = TRUE;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(pRtcPeerConnection, (UINT64) &gatheringDone, [](UINT64 customData, PCHAR candidate) {
                  if (candidate == NULL) {
                      ((std::atomic<bool>*) customData)->store(true);
                  }
              }));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(pRtcPeerConnection, &offer));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(pRtcPeerConnection, &offer));

    deadline = GETTIME() + 5 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!gatheringDone && GETTIME() < deadline) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_TRUE(gatheringDone);

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(PeerConnectionApiTest, onSetStunServerIpCopiesCompleteAddress)
{
    PWebRtcClientContext pWebRtcClientContext;
    PStunIpAddrContext pStunIpAddrCtx;
    StunIpAddrContext savedCtx;
    DualKvsIpAddresses ipAddresses;
    const BYTE ipv4[IPV4_ADDRESS_LENGTH] = {203, 0, 113, 7};
    const BYTE otherIpv4[IPV4_ADDRESS_LENGTH] = {192, 0, 2, 10};
    const BYTE ipv6[IPV6_ADDRESS_LENGTH] = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x42};
    BOOL resolverDone = FALSE;
    UINT32 i;

    // Releases the hold taken by getWebRtcClientInstance(), and frees the instance if this test created it, on every
    // exit path. Without it a failed ASSERT below would leak the reference and TearDown's cleanupWebRtcClientInstance()
    // would spin forever waiting for the refcount.
    struct ClientInstanceHold {
        PWebRtcClientContext ctx;
        BOOL createdHere;
        ~ClientInstanceHold()
        {
            if (ctx != NULL) {
                releaseHoldOnInstance(ctx);
            }
            if (createdHere) {
                EXPECT_EQ(STATUS_SUCCESS, cleanupWebRtcClientInstance());
            }
        }
    };

    // The client instance is only created by initKvsWebRtc() when ENABLE_KVS_THREADPOOL is on
    ClientInstanceHold hold{getWebRtcClientInstance(), FALSE};
    pWebRtcClientContext = hold.ctx;
    if (!ATOMIC_LOAD_BOOL(&pWebRtcClientContext->isContextInitialized)) {
        ASSERT_EQ(STATUS_SUCCESS, createWebRtcClientInstance());
        hold.createdHere = TRUE;
    }
    ASSERT_TRUE(ATOMIC_LOAD_BOOL(&pWebRtcClientContext->isContextInitialized));
    pStunIpAddrCtx = pWebRtcClientContext->pStunIpAddrCtx;
    ASSERT_TRUE(pStunIpAddrCtx != NULL);

    // Wait for the startup STUN resolution thread; it sets startTime when done
    for (i = 0; i < 1000 && !hold.createdHere && !resolverDone; i++) {
        MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
        resolverDone = (pStunIpAddrCtx->startTime != 0);
        MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
        if (!resolverDone) {
            THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        }
    }

    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    savedCtx = *pStunIpAddrCtx;
    STRCPY(pStunIpAddrCtx->hostname, "stun.test.invalid");
    MEMSET(&pStunIpAddrCtx->kvsIpAddresses, 0x00, SIZEOF(DualKvsIpAddresses));
    pStunIpAddrCtx->kvsIpAddresses.ipv4Address.family = KVS_IP_FAMILY_TYPE_IPV4;
    pStunIpAddrCtx->kvsIpAddresses.ipv4Address.port = 3478;
    MEMCPY(pStunIpAddrCtx->kvsIpAddresses.ipv4Address.address, ipv4, IPV4_ADDRESS_LENGTH);
    pStunIpAddrCtx->kvsIpAddresses.ipv6Address.family = KVS_IP_FAMILY_TYPE_IPV6;
    pStunIpAddrCtx->kvsIpAddresses.ipv6Address.port = 3479;
    MEMCPY(pStunIpAddrCtx->kvsIpAddresses.ipv6Address.address, ipv6, IPV6_ADDRESS_LENGTH);
    pStunIpAddrCtx->isIpInitialized = TRUE;
    pStunIpAddrCtx->startTime = GETTIME();
    pStunIpAddrCtx->expirationDuration = 2 * HUNDREDS_OF_NANOS_IN_AN_HOUR;
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);

    MEMSET(&ipAddresses, 0x00, SIZEOF(ipAddresses));
    EXPECT_EQ(STATUS_SUCCESS, onSetStunServerIp(0, (PCHAR) "stun.test.invalid", &ipAddresses));

    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV4, ipAddresses.ipv4Address.family);
    EXPECT_EQ(3478, ipAddresses.ipv4Address.port);
    EXPECT_EQ(0, MEMCMP(ipAddresses.ipv4Address.address, ipv4, IPV4_ADDRESS_LENGTH));
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV6, ipAddresses.ipv6Address.family);
    EXPECT_EQ(3479, ipAddresses.ipv6Address.port);
    EXPECT_EQ(0, MEMCMP(ipAddresses.ipv6Address.address, ipv6, IPV6_ADDRESS_LENGTH));

    // Different URL than the cached hostname
    MEMSET(&ipAddresses, 0x00, SIZEOF(ipAddresses));
    EXPECT_EQ(STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED, onSetStunServerIp(0, (PCHAR) "stun.other.invalid", &ipAddresses));
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_NOT_SET, ipAddresses.ipv4Address.family);

    // A cached hostname that no peer connection has asked for is replaced. An IP literal needs no DNS.
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    pStunIpAddrCtx->hostnameInUse = FALSE;
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
    MEMSET(&ipAddresses, 0x00, SIZEOF(ipAddresses));
    EXPECT_EQ(STATUS_SUCCESS, onSetStunServerIp(0, (PCHAR) "192.0.2.10", &ipAddresses));
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV4, ipAddresses.ipv4Address.family);
    EXPECT_EQ(0, MEMCMP(ipAddresses.ipv4Address.address, otherIpv4, IPV4_ADDRESS_LENGTH));

    // The next call with the same URL uses the cache. A new lookup would overwrite the marker address.
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    EXPECT_STREQ("192.0.2.10", pStunIpAddrCtx->hostname);
    MEMCPY(pStunIpAddrCtx->kvsIpAddresses.ipv4Address.address, ipv4, IPV4_ADDRESS_LENGTH);
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
    MEMSET(&ipAddresses, 0x00, SIZEOF(ipAddresses));
    EXPECT_EQ(STATUS_SUCCESS, onSetStunServerIp(0, (PCHAR) "192.0.2.10", &ipAddresses));
    EXPECT_EQ(0, MEMCMP(ipAddresses.ipv4Address.address, ipv4, IPV4_ADDRESS_LENGTH));

    // A hostname in use is not replaced, even by one that resolves
    MEMSET(&ipAddresses, 0x00, SIZEOF(ipAddresses));
    EXPECT_EQ(STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED, onSetStunServerIp(0, (PCHAR) "192.0.2.20", &ipAddresses));
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    EXPECT_STREQ("192.0.2.10", pStunIpAddrCtx->hostname);
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);

    // A failed lookup keeps the cache. The .invalid domain never resolves.
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    pStunIpAddrCtx->hostnameInUse = FALSE;
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
    MEMSET(&ipAddresses, 0x00, SIZEOF(ipAddresses));
    EXPECT_EQ(STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED, onSetStunServerIp(0, (PCHAR) "stun.other.invalid", &ipAddresses));
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    EXPECT_STREQ("192.0.2.10", pStunIpAddrCtx->hostname);
    EXPECT_TRUE(pStunIpAddrCtx->isIpInitialized);
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV4, pStunIpAddrCtx->kvsIpAddresses.ipv4Address.family);
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);

    // A replacement before the pre-resolution task runs: the task keeps the hostname and records no resolution time
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    MEMSET(pStunIpAddrCtx, 0x00, SIZEOF(StunIpAddrContext));
    pStunIpAddrCtx->expirationDuration = 2 * HUNDREDS_OF_NANOS_IN_AN_HOUR;
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
    MEMSET(&ipAddresses, 0x00, SIZEOF(ipAddresses));
    EXPECT_EQ(STATUS_SUCCESS, onSetStunServerIp(0, (PCHAR) "192.0.2.10", &ipAddresses));
    resolveStunIceServerIp(NULL);
    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    EXPECT_STREQ("192.0.2.10", pStunIpAddrCtx->hostname);
    EXPECT_EQ(0, pStunIpAddrCtx->stunDnsResolutionTime);
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);

    MUTEX_LOCK(pWebRtcClientContext->stunCtxlock);
    *pStunIpAddrCtx = savedCtx;
    MUTEX_UNLOCK(pWebRtcClientContext->stunCtxlock);
}

TEST_F(PeerConnectionApiTest, setIceServersArguments)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    RtcIceServer iceServers[MAX_ICE_SERVERS_COUNT + 1];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(iceServers, 0x00, SIZEOF(iceServers));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pc));

    EXPECT_EQ(STATUS_NULL_ARG, peerConnectionSetIceServers(NULL, iceServers, 1));
    EXPECT_EQ(STATUS_NULL_ARG, peerConnectionSetIceServers(pc, NULL, 1));
    EXPECT_EQ(STATUS_INVALID_ARG, peerConnectionSetIceServers(pc, iceServers, MAX_ICE_SERVERS_COUNT + 1));
    // No ICE servers at all is a valid list
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionSetIceServers(pc, NULL, 0));

    freePeerConnection(&pc);
}

// The servers set replace the current ones only when candidate gathering starts. Until then, the current ones stay.
// A later call replaces an earlier one that hasn't taken effect, and servers that fail to parse are skipped.
TEST_F(PeerConnectionApiTest, setIceServersTakeEffectWhenGatheringStarts)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    PIceAgent pIceAgent;
    RtcIceServer iceServers[5];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    STRCPY(configuration.iceServers[0].urls, "stun:192.0.2.1:3478");
    STRCPY(configuration.iceServers[1].urls, "turn:192.0.2.2:3478?transport=udp");
    STRCPY(configuration.iceServers[1].username, "user");
    STRCPY(configuration.iceServers[1].credential, "password");
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pc));
    pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    ASSERT_EQ(2u, pIceAgent->iceServersCount);

    // Replaced by the next call before it takes effect
    MEMSET(iceServers, 0x00, SIZEOF(iceServers));
    STRCPY(iceServers[0].urls, "stun:192.0.2.9:3478");
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionSetIceServers(pc, iceServers, 1));

    // A STUN server, two TURN servers, and two servers that fail to parse: an IP literal for stuns:, and an unknown scheme
    MEMSET(iceServers, 0x00, SIZEOF(iceServers));
    STRCPY(iceServers[0].urls, "stun:192.0.2.3:3478");
    STRCPY(iceServers[1].urls, "turn:192.0.2.4:3478?transport=udp");
    STRCPY(iceServers[1].username, "new-user");
    STRCPY(iceServers[1].credential, "new-password");
    STRCPY(iceServers[2].urls, "stuns:192.0.2.5:443");
    STRCPY(iceServers[3].urls, "turns:192.0.2.6:443?transport=tcp");
    STRCPY(iceServers[3].username, "new-user");
    STRCPY(iceServers[3].credential, "new-password");
    STRCPY(iceServers[4].urls, "unknown:192.0.2.7:3478");
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionSetIceServers(pc, iceServers, ARRAY_SIZE(iceServers)));

    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_EQ(2u, pIceAgent->iceServersCount);
    EXPECT_STREQ("192.0.2.2", pIceAgent->iceServers[1].url);
    EXPECT_STREQ("user", pIceAgent->iceServers[1].username);
    EXPECT_EQ(3u, pIceAgent->pendingIceServersCount);
    MUTEX_UNLOCK(pIceAgent->lock);

    EXPECT_EQ(STATUS_SUCCESS, iceAgentStartGathering(pIceAgent));

    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_TRUE(pIceAgent->pPendingIceServers == NULL);
    ASSERT_EQ(3u, pIceAgent->iceServersCount);
    EXPECT_STREQ("192.0.2.3", pIceAgent->iceServers[0].url);
    EXPECT_FALSE(pIceAgent->iceServers[0].isTurn);
    EXPECT_STREQ("192.0.2.4", pIceAgent->iceServers[1].url);
    EXPECT_TRUE(pIceAgent->iceServers[1].isTurn);
    EXPECT_EQ(KVS_SOCKET_PROTOCOL_UDP, pIceAgent->iceServers[1].transport);
    EXPECT_STREQ("new-user", pIceAgent->iceServers[1].username);
    EXPECT_STREQ("192.0.2.6", pIceAgent->iceServers[2].url);
    EXPECT_TRUE(pIceAgent->iceServers[2].isTurn && pIceAgent->iceServers[2].isSecure);
    EXPECT_EQ(KVS_SOCKET_PROTOCOL_TCP, pIceAgent->iceServers[2].transport);
    // The server stats follow the new servers
    if (pIceAgent->pRtcIceServerDiagnostics[1] != NULL) {
        EXPECT_STREQ("192.0.2.4", pIceAgent->pRtcIceServerDiagnostics[1]->url);
        EXPECT_EQ(3478, pIceAgent->pRtcIceServerDiagnostics[1]->port);
    }
    EXPECT_TRUE(pIceAgent->pRtcIceServerDiagnostics[3] == NULL);
    MUTEX_UNLOCK(pIceAgent->lock);

    freePeerConnection(&pc);
}

// peerConnectionUpdateIceServers() is not allowed once the servers are final, but the servers of the next gathering can
// still be set
TEST_F(PeerConnectionApiTest, setIceServersAllowedWithIceServersFinal)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    RtcIceServer iceServer;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.kvsRtcConfiguration.iceServersFinal = TRUE;
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pc));
    MEMSET(&iceServer, 0x00, SIZEOF(iceServer));
    STRCPY(iceServer.urls, "stun:192.0.2.3:3478");

    EXPECT_EQ(STATUS_ICE_SERVERS_FINAL, peerConnectionUpdateIceServers(pc, &iceServer, 1));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionSetIceServers(pc, &iceServer, 1));

    freePeerConnection(&pc);
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
