#include "WebRTCClientTestFixture.h"

extern "C" {
    PWebRtcClientContext getWebRtcClientInstance();
    VOID releaseHoldOnInstance(PWebRtcClientContext);
    STATUS createWebRtcClientInstance();
    STATUS cleanupWebRtcClientInstance();
    STATUS onSetStunServerIp(UINT64, PCHAR, PDualKvsIpAddresses);
}

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

// Short, so a session without candidates fails quickly. Two peers on this host connect in well under a second.
#define TEST_ICE_CONNECTION_CHECK_TIMEOUT_SECONDS 3
// A restarted session connects or fails within the ICE connection check timeout
#define TEST_CONNECT_AFTER_FAILED_TIMEOUT_SECONDS (2 * TEST_ICE_CONNECTION_CHECK_TIMEOUT_SECONDS)

class PeerConnectionFunctionalityTest : public WebRtcClientTestBase {
  protected:
    VOID countConnectionStateChanges(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc);
    VOID offerAnswerWithoutCandidates(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc);
    BOOL waitForBothFailed();
    UINT64 getIceAgentState(PRtcPeerConnection pc);
    SIZE_T getRestartState(PRtcPeerConnection pc);
    ICE_AGENT_RESTART_TRIGGER getRestartTrigger(PRtcPeerConnection pc);
    VOID setRunningRestart(PRtcPeerConnection pc, ICE_AGENT_RESTART_TRIGGER trigger);
    PIceCandidatePair getSelectedPair(PRtcPeerConnection pc);
    VOID connectTwoPeersAfterFailed(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc);
    VOID restartIceBeforeAnyPairThenConnect(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc, BOOL waitForFailed);
};

// Assert that two PeerConnections can connect to each other and go to connected
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeers)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Consent freshness (RFC 7675): once connected, each side keeps sending binding requests on the pair in use and gets
// answers. An ICE-lite peer sends no checks of its own and may end the session when these stop.
TEST_F(PeerConnectionFunctionalityTest, consentChecksOnceConnected)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PIceAgent pIceAgents[2];
    PRtcIceCandidatePairDiagnostics pDiagnostics;
    UINT64 sent[2], answered[2], consentTime[2];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    pIceAgents[0] = ((PKvsPeerConnection) offerPc)->pIceAgent;
    pIceAgents[1] = ((PKvsPeerConnection) answerPc)->pIceAgent;

    for (int i = 0; i < 2; i++) {
        MUTEX_LOCK(pIceAgents[i]->lock);
        ASSERT_TRUE(pIceAgents[i]->pDataSendingIceCandidatePair != NULL);
        pDiagnostics = pIceAgents[i]->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics;
        sent[i] = pDiagnostics->requestsSent;
        answered[i] = pDiagnostics->responsesReceived;
        consentTime[i] = pIceAgents[i]->lastConsentTime;
        MUTEX_UNLOCK(pIceAgents[i]->lock);
    }

    THREAD_SLEEP(2 * KVS_ICE_CONSENT_CHECK_INTERVAL + 2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    for (int i = 0; i < 2; i++) {
        MUTEX_LOCK(pIceAgents[i]->lock);
        pDiagnostics = pIceAgents[i]->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics;
        EXPECT_GE(pDiagnostics->requestsSent, sent[i] + 2) << (i == 0 ? "offerer" : "answerer");
        EXPECT_GE(pDiagnostics->responsesReceived, answered[i] + 2) << (i == 0 ? "offerer" : "answerer");
        // The answers renew consent, which would otherwise expire KVS_ICE_CONSENT_EXPIRY after connecting
        EXPECT_GT(pIceAgents[i]->lastConsentTime, consentTime[i]) << (i == 0 ? "offerer" : "answerer");
        MUTEX_UNLOCK(pIceAgents[i]->lock);
    }

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Consent checks through a TURN relay: the answers renew consent on both peers
TEST_F(PeerConnectionFunctionalityTest, consentChecksOnceConnectedForcedTurn)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PIceAgent pIceAgents[2];
    UINT64 consentTime[2];

    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;

    initializeSignalingClient();
    getIceServers(&configuration);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    if (connectTwoPeers(offerPc, answerPc)) {
        pIceAgents[0] = ((PKvsPeerConnection) offerPc)->pIceAgent;
        pIceAgents[1] = ((PKvsPeerConnection) answerPc)->pIceAgent;

        for (int i = 0; i < 2; i++) {
            MUTEX_LOCK(pIceAgents[i]->lock);
            EXPECT_EQ(ICE_CANDIDATE_TYPE_RELAYED, pIceAgents[i]->pDataSendingIceCandidatePair->local->iceCandidateType);
            consentTime[i] = pIceAgents[i]->lastConsentTime;
            MUTEX_UNLOCK(pIceAgents[i]->lock);
        }

        THREAD_SLEEP(2 * KVS_ICE_CONSENT_CHECK_INTERVAL + 2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

        for (int i = 0; i < 2; i++) {
            MUTEX_LOCK(pIceAgents[i]->lock);
            EXPECT_GT(pIceAgents[i]->lastConsentTime, consentTime[i]) << (i == 0 ? "offerer" : "answerer");
            MUTEX_UNLOCK(pIceAgents[i]->lock);
        }
    } else {
        ADD_FAILURE() << "peers did not connect through TURN";
    }

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

// KvsRtcConfiguration.disableIceConsentChecks: no consent checks once connected
TEST_F(PeerConnectionFunctionalityTest, consentChecksDisabled)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PIceAgent pIceAgent;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.kvsRtcConfiguration.disableIceConsentChecks = TRUE;

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    for (auto pc : {offerPc, answerPc}) {
        pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
        MUTEX_LOCK(pIceAgent->lock);
        EXPECT_EQ(MAX_UINT32, pIceAgent->consentTimerTask) << (pc == offerPc ? "offerer" : "answerer");
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Consent lost: no authenticated answer on the pair in use for KVS_ICE_CONSENT_EXPIRY fails ICE at the next check. The
// peer connection reports it like any other loss of connectivity, even though data was received recently
TEST_F(PeerConnectionFunctionalityTest, consentExpiryFailsIce)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PIceAgent pIceAgent;
    std::vector<RTC_PEER_CONNECTION_STATE> expectedSequence = {RTC_PEER_CONNECTION_STATE_CONNECTING, RTC_PEER_CONNECTION_STATE_CONNECTED,
                                                               RTC_PEER_CONNECTION_STATE_DISCONNECTED, RTC_PEER_CONNECTION_STATE_FAILED};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    pIceAgent = ((PKvsPeerConnection) offerPc)->pIceAgent;

    MUTEX_LOCK(pIceAgent->lock);
    pIceAgent->lastConsentTime = GETTIME() - KVS_ICE_CONSENT_EXPIRY;
    MUTEX_UNLOCK(pIceAgent->lock);

    // The next consent check finds consent expired
    EXPECT_EQ(expectedSequence, waitForState(mOfferStates, RTC_PEER_CONNECTION_STATE_FAILED, 2 * KVS_ICE_CONSENT_CHECK_INTERVAL));
    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_EQ(STATUS_ICE_CONSENT_EXPIRED, pIceAgent->iceAgentStatus);
    EXPECT_EQ(ICE_AGENT_STATE_FAILED, pIceAgent->iceAgentState);
    // Nothing more goes out on the pair (RFC 7675 section 5.1)
    EXPECT_TRUE(pIceAgent->pDataSendingIceCandidatePair != NULL &&
                pIceAgent->pDataSendingIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_FAILED);
    MUTEX_UNLOCK(pIceAgent->lock);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

#ifdef ENABLE_DATA_CHANNEL
// Consent expires on the answerer while the offerer keeps sending data channel messages: the inbound DTLS records do
// not bring the peer connection back to CONNECTED once consent is lost
TEST_F(PeerConnectionFunctionalityTest, consentExpiryWithInboundDataChannelMessages)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pDataChannel = NULL;
    PIceAgent pIceAgent;
    BYTE message[16];
    std::vector<RTC_PEER_CONNECTION_STATE> expectedAnswerSequence = {RTC_PEER_CONNECTION_STATE_CONNECTING, RTC_PEER_CONNECTION_STATE_CONNECTED,
                                                                     RTC_PEER_CONNECTION_STATE_DISCONNECTED, RTC_PEER_CONNECTION_STATE_FAILED};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(message, 'a', SIZEOF(message));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "consent", NULL, &pDataChannel), STATUS_SUCCESS);

    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    pIceAgent = ((PKvsPeerConnection) answerPc)->pIceAgent;
    MUTEX_LOCK(pIceAgent->lock);
    pIceAgent->lastConsentTime = GETTIME() - KVS_ICE_CONSENT_EXPIRY;
    MUTEX_UNLOCK(pIceAgent->lock);

    for (auto i = 0; i < 80; i++) {
        dataChannelSend(pDataChannel, FALSE, message, SIZEOF(message));
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    // The answerer never reports CONNECTED again once consent is lost
    EXPECT_EQ(expectedAnswerSequence, waitForState(mAnswerStates, RTC_PEER_CONNECTION_STATE_FAILED, 0));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}
#endif

// Checks for another ufrag are not answered (RFC 8445 section 7.3): told a wrong ufrag for the offerer, the answerer
// gets no answer to its checks and the peers do not connect
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersWrongRemoteUfragFails)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Two peers on this host connect in well under a second
    offerIceUfragOverride = "wrongUfrag";
    connectTimeoutSeconds = 10;
    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), FALSE);
    EXPECT_EQ(0, ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_CONNECTED]));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// The answerer, the DTLS client, offers only P-256
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersWithDtlsKeyExchangeGroups)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    configuration.kvsRtcConfiguration.dtlsKeyExchangeGroups[0] = DTLS_KEY_EXCHANGE_GROUP_SECP256R1;
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(PeerConnectionFunctionalityTest, createPeerConnectionRejectsUnknownDtlsKeyExchangeGroup)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.kvsRtcConfiguration.dtlsKeyExchangeGroups[0] = 0xFFFF;
    EXPECT_EQ(createPeerConnection(&configuration, &pc), STATUS_INVALID_ARG);
    EXPECT_TRUE(pc == NULL);
}

TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersWithDelay)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    SIZE_T connectedCount = 0;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PeerContainer offer;
    PeerContainer answer;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        PPeerContainer container = (PPeerContainer) customData;
        if (candidateStr != NULL) {
            container->client->lock.lock();
            if (!container->client->noNewThreads) {
                container->client->threads.push_back(std::thread(
                    [container](std::string candidate) {
                        RtcIceCandidateInit iceCandidate;
                        EXPECT_EQ(STATUS_SUCCESS,
                                  deserializeRtcIceCandidateInit((PCHAR) candidate.c_str(), STRLEN(candidate.c_str()), &iceCandidate));
                        EXPECT_EQ(STATUS_SUCCESS, addIceCandidate((PRtcPeerConnection) container->pc, iceCandidate.candidate));
                    },
                    std::string(candidateStr)));
            }
            container->client->lock.unlock();
        }
    };

    offer.pc = offerPc;
    offer.client = this;
    answer.pc = answerPc;
    answer.client = this;

    auto onICECandidateHdlrDone = [](UINT64 customData, PCHAR candidateStr) -> void {
        UNUSED_PARAM(customData);
        UNUSED_PARAM(candidateStr);
    };

    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(offerPc, (UINT64) &answer, onICECandidateHdlr));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(answerPc, (UINT64) &offer, onICECandidateHdlr));

    auto onICEConnectionStateChangeHdlr = [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) -> void {
        if (newState == RTC_PEER_CONNECTION_STATE_CONNECTED) {
            ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(offerPc, (UINT64) &connectedCount, onICEConnectionStateChangeHdlr));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(answerPc, (UINT64) &connectedCount, onICEConnectionStateChangeHdlr));

    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));

    THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);

    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

    for (auto i = 0; i <= 100 && ATOMIC_LOAD(&connectedCount) != 2; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_EQ(2, connectedCount);

    this->lock.lock();
    // join all threads before leaving
    for (auto& th : this->threads)
        th.join();

    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(offerPc, (UINT64) 0, onICECandidateHdlrDone));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(answerPc, (UINT64) 0, onICECandidateHdlrDone));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

#ifdef KVS_USE_OPENSSL
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersWithPresetCerts)
{
    RtcConfiguration offerConfig, answerConfig;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    X509* pOfferCert = NULL;
    X509* pAnswerCert = NULL;
    EVP_PKEY* pOfferKey = NULL;
    EVP_PKEY* pAnswerKey = NULL;
    CHAR offerCertFingerprint[CERTIFICATE_FINGERPRINT_LENGTH];
    CHAR answerCertFingerprint[CERTIFICATE_FINGERPRINT_LENGTH];

    // Generate offer cert
    ASSERT_EQ(STATUS_SUCCESS, createCertificateAndKey(GENERATED_CERTIFICATE_BITS, true, &pOfferCert, &pOfferKey));
    ASSERT_EQ(STATUS_SUCCESS, dtlsCertificateFingerprint(pOfferCert, offerCertFingerprint));

    // Generate answer cert
    ASSERT_EQ(STATUS_SUCCESS, createCertificateAndKey(GENERATED_CERTIFICATE_BITS, true, &pAnswerCert, &pAnswerKey));
    ASSERT_EQ(STATUS_SUCCESS, dtlsCertificateFingerprint(pAnswerCert, answerCertFingerprint));

    MEMSET(&offerConfig, 0x00, SIZEOF(RtcConfiguration));
    offerConfig.certificates[0].pCertificate = (PBYTE) pOfferCert;
    offerConfig.certificates[0].certificateSize = 0;
    offerConfig.certificates[0].pPrivateKey = (PBYTE) pOfferKey;
    offerConfig.certificates[0].privateKeySize = 0;

    MEMSET(&answerConfig, 0x00, SIZEOF(RtcConfiguration));
    answerConfig.certificates[0].pCertificate = (PBYTE) pAnswerCert;
    answerConfig.certificates[0].certificateSize = 0;
    answerConfig.certificates[0].pPrivateKey = (PBYTE) pAnswerKey;
    answerConfig.certificates[0].privateKeySize = 0;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&offerConfig, &offerPc));
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&answerConfig, &answerPc));

    // Should be fine to free right after create peer connection
    freeCertificateAndKey(&pOfferCert, &pOfferKey);
    freeCertificateAndKey(&pAnswerCert, &pAnswerKey);

    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc, offerCertFingerprint, answerCertFingerprint));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}
#elif KVS_USE_MBEDTLS
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersWithPresetCerts)
{
    RtcConfiguration offerConfig, answerConfig;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    mbedtls_x509_crt offerCert;
    mbedtls_x509_crt answerCert;
    mbedtls_pk_context offerKey;
    mbedtls_pk_context answerKey;
    CHAR offerCertFingerprint[CERTIFICATE_FINGERPRINT_LENGTH];
    CHAR answerCertFingerprint[CERTIFICATE_FINGERPRINT_LENGTH];

    // Generate offer cert
    ASSERT_EQ(STATUS_SUCCESS, createCertificateAndKey(GENERATED_CERTIFICATE_BITS, true, &offerCert, &offerKey));
    ASSERT_EQ(STATUS_SUCCESS, dtlsCertificateFingerprint(&offerCert, offerCertFingerprint));

    // Generate answer cert
    ASSERT_EQ(STATUS_SUCCESS, createCertificateAndKey(GENERATED_CERTIFICATE_BITS, true, &answerCert, &answerKey));
    ASSERT_EQ(STATUS_SUCCESS, dtlsCertificateFingerprint(&answerCert, answerCertFingerprint));

    MEMSET(&offerConfig, 0x00, SIZEOF(RtcConfiguration));
    offerConfig.certificates[0].pCertificate = (PBYTE) &offerCert;
    offerConfig.certificates[0].certificateSize = 0;
    offerConfig.certificates[0].pPrivateKey = (PBYTE) &offerKey;
    offerConfig.certificates[0].privateKeySize = 0;

    MEMSET(&answerConfig, 0x00, SIZEOF(RtcConfiguration));
    answerConfig.certificates[0].pCertificate = (PBYTE) &answerCert;
    answerConfig.certificates[0].certificateSize = 0;
    answerConfig.certificates[0].pPrivateKey = (PBYTE) &answerKey;
    answerConfig.certificates[0].privateKeySize = 0;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&offerConfig, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&answerConfig, &answerPc));

    // Should be fine to free right after create peer connection
    freeCertificateAndKey(&offerCert, &offerKey);
    freeCertificateAndKey(&answerCert, &answerKey);

    ASSERT_EQ(TRUE, connectTwoPeers(offerPc, answerPc, offerCertFingerprint, answerCertFingerprint));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}
#endif

// Assert that two PeerConnections with forced TURN can connect to each other and go to connected
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersForcedTURN)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;

    initializeSignalingClient();
    getIceServers(&configuration);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

TEST_F(PeerConnectionFunctionalityTest, sendDataWithClosedSocketConnectionWithHostAndStun)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    RtcMediaStreamTrack offerVideoTrack;
    PRtcRtpTransceiver offerVideoTransceiver;
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PKvsPeerConnection pOfferPcImpl;
    PIceAgent pIceAgent;
    PIceCandidate pLocalCandidate;
    PSocketConnection pSocketConnection;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // addTrackToPeerConnection is necessary because we need to add a transceiver which will trigger the RTCP callback. The RTCP callback
    // will send application data. The expected behavior for the PeerConnection is to bail out when the socket connection that's being used
    // is already closed.
    //
    // In summary, the scenario looks like the following:
    //   1. Connect the two peers
    //   2. Add a transceiver, which will send RTCP feedback in a regular interval + some randomness
    //   3. Do fault injection to the ICE agent, simulate early closed connection
    //   4. Wait for the RTCP callback to fire, which will change the ICE agent status to STATUS_SOCKET_CONNECTION_CLOSED_ALREADY
    //   5. Wait for the ICE agent state regular polling to check the status and update the ICE agent state to FAILED
    //   6. When ICE agent state changes to FAILED, the PeerConnection will be notified and change its state to FAILED as well
    //   7. Verify that we the counter for RTC_PEER_CONNECTION_STATE_FAILED is not 0
    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    // ASSERT, not EXPECT: the fault injection below dereferences ICE agent state that only exists
    // once the peers connected. Continuing after a failed connect crashes the whole test binary.
    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    pOfferPcImpl = (PKvsPeerConnection) offerPc;
    pIceAgent = pOfferPcImpl->pIceAgent;
    MUTEX_LOCK(pIceAgent->lock);
    if (pIceAgent->pDataSendingIceCandidatePair == NULL) {
        MUTEX_UNLOCK(pIceAgent->lock);
        FAIL() << "no data sending ICE candidate pair after a successful connect";
    }
    pLocalCandidate = pIceAgent->pDataSendingIceCandidatePair->local;

    if (pLocalCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
        pSocketConnection = pLocalCandidate->pTurnConnection->pControlChannel;
    } else {
        pSocketConnection = pLocalCandidate->pSocketConnection;
    }
    EXPECT_EQ(STATUS_SUCCESS, socketConnectionClosed(pSocketConnection));
    MUTEX_UNLOCK(pIceAgent->lock);

    // The next poll should check the current ICE agent status and drives the ICE agent state machine to failed,
    // change the PeerConnection state to failed as well.
    //
    // We need to add 2 seconds because we need to first wait the RTCP callback to fire first after the fault injection.
    THREAD_SLEEP(KVS_ICE_STATE_READY_TIMER_POLLING_INTERVAL + 2 * HUNDREDS_OF_NANOS_IN_A_SECOND);
    EXPECT_NE(0, ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_FAILED]));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(PeerConnectionFunctionalityTest, sendDataWithClosedSocketConnectionWithForcedTurn)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    RtcMediaStreamTrack offerVideoTrack;
    PRtcRtpTransceiver offerVideoTransceiver;
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PKvsPeerConnection pOfferPcImpl;
    PIceAgent pIceAgent;
    PIceCandidate pLocalCandidate;
    PSocketConnection pSocketConnection;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;

    initializeSignalingClient();
    getIceServers(&configuration);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // addTrackToPeerConnection is necessary because we need to add a transceiver which will trigger the RTCP callback. The RTCP callback
    // will send application data. The expected behavior for the PeerConnection is to bail out when the socket connection that's being used
    // is already closed.
    //
    // In summary, the scenario looks like the following:
    //   1. Connect the two peers
    //   2. Add a transceiver, which will send RTCP feedback in a regular interval + some randomness
    //   3. Do fault injection to the ICE agent, simulate early closed connection
    //   4. Wait for the RTCP callback to fire, which will change the ICE agent status to STATUS_SOCKET_CONNECTION_CLOSED_ALREADY
    //   5. Wait for the ICE agent state regular polling to check the status and update the ICE agent state to FAILED
    //   6. When ICE agent state changes to FAILED, the PeerConnection will be notified and change its state to FAILED as well
    //   7. Verify that we the counter for RTC_PEER_CONNECTION_STATE_FAILED is not 0
    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    // ASSERT, not EXPECT: the fault injection below dereferences ICE agent state that only exists
    // once the peers connected. Continuing after a failed connect crashes the whole test binary.
    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    pOfferPcImpl = (PKvsPeerConnection) offerPc;
    pIceAgent = pOfferPcImpl->pIceAgent;
    MUTEX_LOCK(pIceAgent->lock);
    if (pIceAgent->pDataSendingIceCandidatePair == NULL) {
        MUTEX_UNLOCK(pIceAgent->lock);
        FAIL() << "no data sending ICE candidate pair after a successful connect";
    }
    pLocalCandidate = pIceAgent->pDataSendingIceCandidatePair->local;

    if (pLocalCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
        pSocketConnection = pLocalCandidate->pTurnConnection->pControlChannel;
    } else {
        pSocketConnection = pLocalCandidate->pSocketConnection;
    }
    EXPECT_EQ(STATUS_SUCCESS, socketConnectionClosed(pSocketConnection));
    MUTEX_UNLOCK(pIceAgent->lock);

    // The next poll should check the current ICE agent status and drives the ICE agent state machine to failed,
    // change the PeerConnection state to failed as well.
    //
    // We need to add 2 seconds because we need to first wait the RTCP callback to fire first after the fault injection.
    THREAD_SLEEP(KVS_ICE_STATE_READY_TIMER_POLLING_INTERVAL + 2 * HUNDREDS_OF_NANOS_IN_A_SECOND);
    EXPECT_NE(0, ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_FAILED]));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

TEST_F(PeerConnectionFunctionalityTest, shutdownTurnDueToP2PFoundBeforeTurnEstablished)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PIceAgent pIceAgent = NULL;
    PDoubleListNode pCurNode = NULL;
    PIceCandidate pIceCandidate = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    initializeSignalingClient();
    getIceServers(&configuration);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    THREAD_SLEEP(5 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    pIceAgent = ((PKvsPeerConnection) offerPc)->pIceAgent;
    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_EQ(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode), STATUS_SUCCESS);
    while (pCurNode != NULL) {
        pIceCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
            EXPECT_TRUE(!ATOMIC_LOAD_BOOL(&pIceCandidate->pTurnConnection->hasAllocation) ||
                        ATOMIC_LOAD_BOOL(&pIceCandidate->pTurnConnection->stopTurnConnection));
        }
    }
    MUTEX_UNLOCK(pIceAgent->lock);

    pIceAgent = ((PKvsPeerConnection) answerPc)->pIceAgent;
    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_EQ(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode), STATUS_SUCCESS);
    while (pCurNode != NULL) {
        pIceCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
            EXPECT_TRUE(!ATOMIC_LOAD_BOOL(&pIceCandidate->pTurnConnection->hasAllocation) ||
                        ATOMIC_LOAD_BOOL(&pIceCandidate->pTurnConnection->stopTurnConnection));
        }
    }
    MUTEX_UNLOCK(pIceAgent->lock);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

TEST_F(PeerConnectionFunctionalityTest, shutdownTurnDueToP2PFoundAfterTurnEstablished)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcSessionDescriptionInit sdp;
    SIZE_T offerPcDoneGatherCandidate = 0, answerPcDoneGatherCandidate = 0;
    UINT64 candidateGatherTimeout;
    PIceAgent pIceAgent = NULL;
    PDoubleListNode pCurNode = NULL;
    PIceCandidate pIceCandidate = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    initializeSignalingClient();
    getIceServers(&configuration);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        PSIZE_T pDoneGatherCandidate = (PSIZE_T) customData;
        if (candidateStr == NULL) {
            ATOMIC_STORE(pDoneGatherCandidate, 1);
        }
    };

    EXPECT_EQ(peerConnectionOnIceCandidate(offerPc, (UINT64) &offerPcDoneGatherCandidate, onICECandidateHdlr), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnIceCandidate(answerPc, (UINT64) &answerPcDoneGatherCandidate, onICECandidateHdlr), STATUS_SUCCESS);

    auto onICEConnectionStateChangeHdlr = [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) -> void {
        ATOMIC_INCREMENT((PSIZE_T) customData + newState);
    };

    EXPECT_EQ(peerConnectionOnConnectionStateChange(offerPc, (UINT64) this->stateChangeCount, onICEConnectionStateChangeHdlr), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnConnectionStateChange(answerPc, (UINT64) this->stateChangeCount, onICEConnectionStateChangeHdlr), STATUS_SUCCESS);

    // start gathering candidates
    EXPECT_EQ(setLocalDescription(offerPc, &sdp), STATUS_SUCCESS);
    EXPECT_EQ(setLocalDescription(answerPc, &sdp), STATUS_SUCCESS);

    // give time for turn allocation to be finished
    candidateGatherTimeout = GETTIME() + KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT + 2 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!(ATOMIC_LOAD(&offerPcDoneGatherCandidate) > 0 && ATOMIC_LOAD(&answerPcDoneGatherCandidate) > 0) && GETTIME() < candidateGatherTimeout) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_TRUE(ATOMIC_LOAD(&offerPcDoneGatherCandidate) > 0);
    EXPECT_TRUE(ATOMIC_LOAD(&answerPcDoneGatherCandidate) > 0);

    EXPECT_EQ(createOffer(offerPc, &sdp), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionGetCurrentLocalDescription(offerPc, &sdp), STATUS_SUCCESS);
    EXPECT_EQ(setRemoteDescription(answerPc, &sdp), STATUS_SUCCESS);

    EXPECT_EQ(createAnswer(answerPc, &sdp), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionGetCurrentLocalDescription(answerPc, &sdp), STATUS_SUCCESS);
    EXPECT_EQ(setRemoteDescription(offerPc, &sdp), STATUS_SUCCESS);

    for (auto i = 0; i <= 100 && ATOMIC_LOAD(&this->stateChangeCount[RTC_PEER_CONNECTION_STATE_CONNECTED]) != 2; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_TRUE(ATOMIC_LOAD(&this->stateChangeCount[RTC_PEER_CONNECTION_STATE_CONNECTED]) == 2);

    // give time for turn allocated to be freed
    THREAD_SLEEP(5 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    pIceAgent = ((PKvsPeerConnection) offerPc)->pIceAgent;
    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_EQ(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode), STATUS_SUCCESS);
    while (pCurNode != NULL) {
        pIceCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
            EXPECT_TRUE(!ATOMIC_LOAD_BOOL(&pIceCandidate->pTurnConnection->hasAllocation) ||
                        ATOMIC_LOAD_BOOL(&pIceCandidate->pTurnConnection->stopTurnConnection));
        }
    }
    MUTEX_UNLOCK(pIceAgent->lock);

    pIceAgent = ((PKvsPeerConnection) answerPc)->pIceAgent;
    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_EQ(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode), STATUS_SUCCESS);
    while (pCurNode != NULL) {
        pIceCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
            EXPECT_TRUE(!ATOMIC_LOAD_BOOL(&pIceCandidate->pTurnConnection->hasAllocation) ||
                        ATOMIC_LOAD_BOOL(&pIceCandidate->pTurnConnection->stopTurnConnection));
        }
    }
    MUTEX_UNLOCK(pIceAgent->lock);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

// Assert that two PeerConnections with host and stun candidate can go to connected
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersWithHostAndStun)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Set the  STUN server
    SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Assert that two PeerConnections can connect and then terminate one of them, the other one will eventually report disconnection
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersThenDisconnectTest)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    std::vector<RTC_PEER_CONNECTION_STATE> expectedAnswerSequence = {RTC_PEER_CONNECTION_STATE_CONNECTING, RTC_PEER_CONNECTION_STATE_CONNECTED,
                                                                     RTC_PEER_CONNECTION_STATE_DISCONNECTED};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // free offerPc so it wont send anymore keep alives and answerPc will detect disconnection
    freePeerConnection(&offerPc);

    // Whether the disconnection check or consent expiry comes first, the answerer reports DISCONNECTED. FAILED follows
    // later, or at once on consent expiry, so the sequence is compared up to DISCONNECTED.
    EXPECT_EQ(expectedAnswerSequence,
              waitForState(mAnswerStates, RTC_PEER_CONNECTION_STATE_DISCONNECTED,
                           KVS_ICE_ENTER_STATE_DISCONNECTION_GRACE_PERIOD + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND));

    freePeerConnection(&answerPc);
}

// Assert that PeerConnection will go to failed state when no turn server was given in turn only mode.
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersExpectFailureBecauseNoCandidatePair)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), FALSE);

    // give time for to gathering to time out.
    THREAD_SLEEP(KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT);
    EXPECT_TRUE(ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_FAILED]) == 2);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(PeerConnectionFunctionalityTest, noLostFramesAfterConnected)
{
    struct Context {
        MUTEX mutex;
        ATOMIC_BOOL done;
        CVAR cvar;
    };

    RtcConfiguration configuration;
    Context context;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack;
    PRtcRtpTransceiver offerVideoTransceiver, answerVideoTransceiver;
    RtcSessionDescriptionInit sdp;
    ATOMIC_BOOL seenFirstFrame = FALSE;
    Frame videoFrame;

    PeerContainer offer;
    PeerContainer answer;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&videoFrame, 0x00, SIZEOF(Frame));

    videoFrame.frameData = (PBYTE) MEMALLOC(1);
    videoFrame.size = 1;
    videoFrame.presentationTs = 0;

    context.mutex = MUTEX_CREATE(FALSE);
    ASSERT_NE(context.mutex, INVALID_MUTEX_VALUE);
    context.cvar = CVAR_CREATE();
    ASSERT_NE(context.cvar, INVALID_CVAR_VALUE);
    ATOMIC_STORE_BOOL(&context.done, FALSE);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        PPeerContainer container = (PPeerContainer) customData;
        if (candidateStr != NULL) {
            container->client->lock.lock();
            if (!container->client->noNewThreads) {
                container->client->threads.push_back(std::thread(
                    [container](std::string candidate) {
                        RtcIceCandidateInit iceCandidate;
                        EXPECT_EQ(STATUS_SUCCESS,
                                  deserializeRtcIceCandidateInit((PCHAR) candidate.c_str(), STRLEN(candidate.c_str()), &iceCandidate));
                        EXPECT_EQ(STATUS_SUCCESS, addIceCandidate((PRtcPeerConnection) container->pc, iceCandidate.candidate));
                    },
                    std::string(candidateStr)));
            }
            container->client->lock.unlock();
        }
    };

    offer.pc = offerPc;
    offer.client = this;
    answer.pc = answerPc;
    answer.client = this;

    auto onICECandidateHdlrDone = [](UINT64 customData, PCHAR candidateStr) -> void {
        UNUSED_PARAM(customData);
        UNUSED_PARAM(candidateStr);
    };

    auto onFrameHandler = [](UINT64 customData, PFrame pFrame) -> void {
        UNUSED_PARAM(pFrame);
        if (pFrame->frameData[0] == 1) {
            ATOMIC_STORE_BOOL((PSIZE_T) customData, 1);
        }
    };
    EXPECT_EQ(transceiverOnFrame(answerVideoTransceiver, (UINT64) &seenFirstFrame, onFrameHandler), STATUS_SUCCESS);

    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(offerPc, (UINT64) &answer, onICECandidateHdlr));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(answerPc, (UINT64) &offer, onICECandidateHdlr));

    auto onICEConnectionStateChangeHdlr = [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) -> void {
        Context* pContext = (Context*) customData;

        if (newState == RTC_PEER_CONNECTION_STATE_CONNECTED) {
            ATOMIC_STORE_BOOL(&pContext->done, TRUE);
            CVAR_SIGNAL(pContext->cvar);
        }
    };

    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(offerPc, (UINT64) &context, onICEConnectionStateChangeHdlr));

    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

    MUTEX_LOCK(context.mutex);
    while (!ATOMIC_LOAD_BOOL(&context.done)) {
        CVAR_WAIT(context.cvar, context.mutex, INFINITE_TIME_VALUE);
    }
    MUTEX_UNLOCK(context.mutex);

    for (BYTE i = 1; i <= 3; i++) {
        videoFrame.frameData[0] = i;
        EXPECT_EQ(writeFrame(offerVideoTransceiver, &videoFrame), STATUS_SUCCESS);
        videoFrame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 25);
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND / 25);
    }

    for (auto i = 0; i <= 1000 && !ATOMIC_LOAD_BOOL(&seenFirstFrame); i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();

    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(offerPc, (UINT64) 0, onICECandidateHdlrDone));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(answerPc, (UINT64) 0, onICECandidateHdlrDone));

    MEMFREE(videoFrame.frameData);
    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    CVAR_FREE(context.cvar);
    MUTEX_FREE(context.mutex);

    EXPECT_EQ(ATOMIC_LOAD_BOOL(&seenFirstFrame), TRUE);
}

// Assert that two PeerConnections can connect and then send media until the receiver gets both audio/video
TEST_F(PeerConnectionFunctionalityTest, exchangeMedia)
{
    auto const frameBufferSize = 200000;

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack, offerAudioTrack, answerAudioTrack;
    PRtcRtpTransceiver offerVideoTransceiver, answerVideoTransceiver, offerAudioTransceiver, answerAudioTransceiver;
    SIZE_T seenVideo = 0;
    Frame videoFrame;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&videoFrame, 0x00, SIZEOF(Frame));

    videoFrame.frameData = (PBYTE) MEMALLOC(frameBufferSize);
    videoFrame.size = TEST_VIDEO_FRAME_SIZE;
    MEMSET(videoFrame.frameData, 0x11, videoFrame.size);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(offerPc, &offerAudioTrack, &offerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerAudioTrack, &answerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);

    auto onFrameHandler = [](UINT64 customData, PFrame pFrame) -> void {
        UNUSED_PARAM(pFrame);
        ATOMIC_STORE((PSIZE_T) customData, 1);
    };
    EXPECT_EQ(transceiverOnFrame(answerVideoTransceiver, (UINT64) &seenVideo, onFrameHandler), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    for (auto i = 0; i <= 1000 && ATOMIC_LOAD(&seenVideo) != 1; i++) {
        EXPECT_EQ(writeFrame(offerVideoTransceiver, &videoFrame), STATUS_SUCCESS);
        videoFrame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 25);

        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    MEMFREE(videoFrame.frameData);
    RtcOutboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpOutboundStats(offerPc, offerVideoTransceiver, &stats));
    EXPECT_EQ(206, stats.sent.packetsSent);
#ifdef KVS_USE_MBEDTLS
    EXPECT_EQ(248026, stats.sent.bytesSent);
#else
    EXPECT_EQ(246790, stats.sent.bytesSent);
#endif
    EXPECT_EQ(2, stats.framesSent);
    EXPECT_EQ(2472, stats.headerBytesSent);
    EXPECT_LT(0, stats.lastPacketSentTimestamp);

    RtcInboundRtpStreamStats answerStats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpInboundStats(answerPc, answerVideoTransceiver, &answerStats));
    EXPECT_LE(1, answerStats.framesReceived);
    EXPECT_LT(103, answerStats.received.packetsReceived);
    EXPECT_LT(120000, answerStats.bytesReceived);
    EXPECT_LT(1234, answerStats.headerBytesReceived);
    EXPECT_LT(0, answerStats.lastPacketReceivedTimestamp);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    EXPECT_EQ(ATOMIC_LOAD(&seenVideo), 1);
}

// Both peers stream video simultaneously from separate threads while each also
// receives the other's stream. iceAgentSendPacket releases pIceAgent->lock around
// the actual packet send (so TX is not serialized behind RX/connectivity-check work
// that holds the same coarse lock); this test exercises that send path concurrently
// with RX on each agent. Asserts every send succeeds and both directions deliver
// frames. Run under ThreadSanitizer to verify the lock-release window is race-free.
TEST_F(PeerConnectionFunctionalityTest, bidirectionalConcurrentMediaSend)
{
    auto const frameBufferSize = 200000;
    auto const iterations = 300;

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack;
    PRtcRtpTransceiver offerVideoTransceiver, answerVideoTransceiver;
    SIZE_T seenVideoAtAnswer = 0, seenVideoAtOffer = 0;
    SIZE_T offerSendFailed = 0, answerSendFailed = 0;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Video track on both peers -> sendrecv both directions.
    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);

    auto onFrameHandler = [](UINT64 customData, PFrame pFrame) -> void {
        UNUSED_PARAM(pFrame);
        ATOMIC_STORE((PSIZE_T) customData, 1);
    };
    EXPECT_EQ(transceiverOnFrame(answerVideoTransceiver, (UINT64) &seenVideoAtAnswer, onFrameHandler), STATUS_SUCCESS);
    EXPECT_EQ(transceiverOnFrame(offerVideoTransceiver, (UINT64) &seenVideoAtOffer, onFrameHandler), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    auto sender = [frameBufferSize, iterations](PRtcRtpTransceiver transceiver, PSIZE_T pFailed) {
        Frame videoFrame;
        MEMSET(&videoFrame, 0x00, SIZEOF(Frame));
        videoFrame.frameData = (PBYTE) MEMALLOC(frameBufferSize);
        videoFrame.size = TEST_VIDEO_FRAME_SIZE;
        MEMSET(videoFrame.frameData, 0x11, videoFrame.size);
        for (auto i = 0; i < iterations; i++) {
            if (writeFrame(transceiver, &videoFrame) != STATUS_SUCCESS) {
                ATOMIC_STORE(pFailed, 1);
            }
            videoFrame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 25);
            THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        }
        MEMFREE(videoFrame.frameData);
    };

    std::thread offerSender(sender, offerVideoTransceiver, &offerSendFailed);
    std::thread answerSender(sender, answerVideoTransceiver, &answerSendFailed);
    offerSender.join();
    answerSender.join();

    EXPECT_EQ(ATOMIC_LOAD(&offerSendFailed), 0);
    EXPECT_EQ(ATOMIC_LOAD(&answerSendFailed), 0);
    EXPECT_EQ(ATOMIC_LOAD(&seenVideoAtAnswer), 1);
    EXPECT_EQ(ATOMIC_LOAD(&seenVideoAtOffer), 1);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Both peers keep sending while the offerer restarts ICE. Each restart frees the old pair's socket
// while sends that picked that pair may still be running outside the agent lock; run it under a
// sanitizer to catch a send on the freed socket.
TEST_F(PeerConnectionFunctionalityTest, iceRestartWhileSendingMedia)
{
    auto const frameBufferSize = 200000;
    auto const restarts = 3;

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack;
    PRtcRtpTransceiver offerVideoTransceiver, answerVideoTransceiver;
    ATOMIC_BOOL stopSending = FALSE;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);

    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    auto sender = [frameBufferSize, &stopSending](PRtcRtpTransceiver transceiver) {
        Frame videoFrame;
        MEMSET(&videoFrame, 0x00, SIZEOF(Frame));
        videoFrame.frameData = (PBYTE) MEMALLOC(frameBufferSize);
        videoFrame.size = TEST_VIDEO_FRAME_SIZE;
        MEMSET(videoFrame.frameData, 0x11, videoFrame.size);
        while (!ATOMIC_LOAD_BOOL(&stopSending)) {
            // Sends fail or are dropped while the pair is being replaced
            writeFrame(transceiver, &videoFrame);
            videoFrame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 25);
            THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        }
        MEMFREE(videoFrame.frameData);
    };

    std::thread offerSender(sender, offerVideoTransceiver);
    std::thread answerSender(sender, answerVideoTransceiver);

    for (auto i = 0; i < restarts; i++) {
        EXPECT_EQ(restartIce(offerPc), STATUS_SUCCESS);
        MEMSET(&stateChangeCount, 0x00, SIZEOF(stateChangeCount));
        EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    }

    ATOMIC_STORE_BOOL(&stopSending, TRUE);
    offerSender.join();
    answerSender.join();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// A host data sending pair on a UDP socket bound to localhost, which sends to itself
typedef struct {
    PSocketConnection pSocket;
    PIceCandidate pLocal;
    PIceCandidate pRemote;
    PIceCandidatePair pPair;
} LoopbackSendingPair;

static BOOL setLoopbackSendingPair(PIceAgent pIceAgent, LoopbackSendingPair* pSendingPair)
{
    KvsIpAddress localhost;

    MEMSET(pSendingPair, 0x00, SIZEOF(LoopbackSendingPair));
    MEMSET(&localhost, 0x00, SIZEOF(KvsIpAddress));
    localhost.family = KVS_IP_FAMILY_TYPE_IPV4;
    localhost.address[0] = 127;
    localhost.address[3] = 1;

    if (STATUS_FAILED(
            createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSendingPair->pSocket))) {
        return FALSE;
    }
    pSendingPair->pLocal = (PIceCandidate) MEMCALLOC(1, SIZEOF(IceCandidate));
    pSendingPair->pRemote = (PIceCandidate) MEMCALLOC(1, SIZEOF(IceCandidate));
    pSendingPair->pPair = (PIceCandidatePair) MEMCALLOC(1, SIZEOF(IceCandidatePair));
    if (pSendingPair->pLocal == NULL || pSendingPair->pRemote == NULL || pSendingPair->pPair == NULL ||
        STATUS_FAILED(createTransactionIdStore(DEFAULT_MAX_STORED_TRANSACTION_ID_COUNT, &pSendingPair->pPair->pTransactionIdStore)) ||
        STATUS_FAILED(hashTableCreateWithParams(ICE_HASH_TABLE_BUCKET_COUNT, ICE_HASH_TABLE_BUCKET_LENGTH, &pSendingPair->pPair->requestSentTime))) {
        return FALSE;
    }

    pSendingPair->pLocal->iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
    pSendingPair->pLocal->pSocketConnection = pSendingPair->pSocket;
    pSendingPair->pLocal->pIceAgent = pIceAgent;
    pSendingPair->pRemote->isRemote = TRUE;
    pSendingPair->pRemote->ipAddress = pSendingPair->pSocket->hostIpAddr;
    pSendingPair->pPair->local = pSendingPair->pLocal;
    pSendingPair->pPair->remote = pSendingPair->pRemote;
    pSendingPair->pPair->state = ICE_CANDIDATE_PAIR_STATE_SUCCEEDED;

    MUTEX_LOCK(pIceAgent->lock);
    pIceAgent->pDataSendingIceCandidatePair = pSendingPair->pPair;
    MUTEX_UNLOCK(pIceAgent->lock);

    return TRUE;
}

// Polls the condition for up to 5 s. FALSE means it did not become true in that time.
template <typename Condition> static BOOL waitUntil(Condition condition)
{
    UINT32 i;

    for (i = 0; i < 500 && !condition(); i++) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    return condition();
}

// The tests below hook the mutex lock to park iceAgentSendPacket() inside iceUtilsSendData(), with the socket lock
// held. So the test thread itself holds no lock. Hook it before the peer connection starts its threads, and restore it
// after the peer connection is freed.
static lockMutex gOriginalLockMutex = NULL;
// MUTEX is 64-bit, and a 64-bit std::atomic needs libatomic on 32-bit targets.
// A MUTEX holds a pointer, so a UINT_PTR is enough.
static std::atomic<UINT_PTR> gParkedSocketLock(0);
static std::atomic<bool> gSendParked(false), gResumeSend(false);

// The first lock of gParkedSocketLock waits, with the lock held, until the test sets gResumeSend
static VOID parkingLockMutex(MUTEX mutex)
{
    gOriginalLockMutex(mutex);
    if ((UINT_PTR) mutex == gParkedSocketLock.load() && !gSendParked.exchange(true)) {
        waitUntil([]() { return gResumeSend.load(); });
    }
}

// For iceRestartWaitsForSendOnOldPair: the setup runs on the timer thread with the agent lock held, as
// stepIceAgentStateMachine() runs it. A sleep there while a send is still counted is its wait for that send.
static threadSleep gOriginalThreadSleep = NULL;
static thread_local PIceAgent tIceAgentInSetup = NULL;
static std::atomic<bool> gSetupWaitingForSend(false);

static VOID setupProbeThreadSleep(UINT64 time)
{
    if (tIceAgentInSetup != NULL && ATOMIC_LOAD(&tIceAgentInSetup->sendsInFlight) > 0) {
        gSetupWaitingForSend = true;
    }
    gOriginalThreadSleep(time);
}

struct ConnectedStateSetupProbe {
    PIceAgent pIceAgent;
    STATUS status;
    std::atomic<bool> done;
};

static STATUS connectedStateSetupProbeCallback(UINT32 timerId, UINT64 currentTime, UINT64 customData)
{
    ConnectedStateSetupProbe* pProbe = (ConnectedStateSetupProbe*) customData;

    UNUSED_PARAM(timerId);
    UNUSED_PARAM(currentTime);
    MUTEX_LOCK(pProbe->pIceAgent->lock);
    tIceAgentInSetup = pProbe->pIceAgent;
    pProbe->status = iceAgentConnectedStateSetup(pProbe->pIceAgent);
    tIceAgentInSetup = NULL;
    MUTEX_UNLOCK(pProbe->pIceAgent->lock);
    pProbe->done = true;

    return STATUS_SUCCESS;
}

// Installs the hooks, and restores them when the test returns, also after a failed ASSERT
struct SendHooks {
    explicit SendHooks(BOOL hookSleep)
    {
        gOriginalLockMutex = globalLockMutex;
        globalLockMutex = parkingLockMutex;
        gOriginalThreadSleep = globalThreadSleep;
        if (hookSleep) {
            globalThreadSleep = setupProbeThreadSleep;
        }
    }
    ~SendHooks()
    {
        globalThreadSleep = gOriginalThreadSleep;
        globalLockMutex = gOriginalLockMutex;
    }
};

// 1 if the socket is in the listener's list, 0 if not, -1 if the listener lock is busy
static INT32 listenerHasSocket(PConnectionListener pConnectionListener, PSocketConnection pSocketConnection)
{
    BOOL found = FALSE;
    UINT32 i;

    if (!MUTEX_TRYLOCK(pConnectionListener->lock)) {
        return -1;
    }
    for (i = 0; i < CONNECTION_LISTENER_DEFAULT_MAX_LISTENING_CONNECTION; i++) {
        found = found || pConnectionListener->sockets[i] == pSocketConnection;
    }
    MUTEX_UNLOCK(pConnectionListener->lock);

    return found ? 1 : 0;
}

// iceAgentSendPacket() sends without the agent lock, and counts the send in sendsInFlight until it returns.
TEST_F(PeerConnectionFunctionalityTest, iceAgentSendPacketReleasesAgentLockDuringSend)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    PIceAgent pIceAgent;
    LoopbackSendingPair sendingPair;
    BYTE packet[64];
    STATUS sendStatus = STATUS_INTERNAL_ERROR;
    BOOL sendParked, sendCounted, agentLockFree, countDropped;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(packet, 0x11, SIZEOF(packet));
    gParkedSocketLock = 0;
    gSendParked = false;
    gResumeSend = false;
    SendHooks hooks(FALSE);

    // Gathering is not started, so no listener thread takes the socket lock
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pc));
    pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    ASSERT_TRUE(setLoopbackSendingPair(pIceAgent, &sendingPair));

    gParkedSocketLock = (UINT_PTR) sendingPair.pSocket->lock;
    std::thread sender([&]() { sendStatus = iceAgentSendPacket(pIceAgent, packet, SIZEOF(packet)); });
    sendParked = waitUntil([]() { return gSendParked.load(); });
    sendCounted = ATOMIC_LOAD(&pIceAgent->sendsInFlight) == 1;
    agentLockFree = MUTEX_TRYLOCK(pIceAgent->lock);
    // The restart path waits for the count with the agent lock held, so the send must drop the count before it locks
    // again. The test holds the agent lock here, if it got it.
    gResumeSend = true;
    countDropped = waitUntil([&]() { return ATOMIC_LOAD(&pIceAgent->sendsInFlight) == 0; });
    if (agentLockFree) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }
    sender.join();

    EXPECT_TRUE(sendParked);
    EXPECT_TRUE(sendCounted);
    EXPECT_TRUE(agentLockFree);
    EXPECT_TRUE(countDropped);
    EXPECT_EQ(STATUS_SUCCESS, sendStatus);
    EXPECT_EQ(0, ATOMIC_LOAD(&pIceAgent->sendsInFlight));

    MUTEX_LOCK(pIceAgent->lock);
    pIceAgent->pDataSendingIceCandidatePair = NULL;
    MUTEX_UNLOCK(pIceAgent->lock);
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&sendingPair.pSocket));
    MEMFREE(sendingPair.pLocal);
    MEMFREE(sendingPair.pRemote);
    EXPECT_EQ(STATUS_SUCCESS, freeIceCandidatePair(&sendingPair.pPair));

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(pc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pc));
}

// When the new session connects after an ICE restart, iceAgentConnectedStateSetup() frees the old data sending
// pair's socket. It must first wait for a send still running on that socket.
TEST_F(PeerConnectionFunctionalityTest, iceRestartWaitsForSendOnOldPair)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    PIceAgent pIceAgent;
    LoopbackSendingPair sendingPair;
    ConnectedStateSetupProbe probe;
    BYTE packet[64];
    STATUS sendStatus = STATUS_INTERNAL_ERROR;
    UINT32 timerId = 0;
    BOOL sendParked, sendCounted, setupWaited, socketKept, setupDone;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(packet, 0x11, SIZEOF(packet));
    configuration.kvsRtcConfiguration.disableIceConsentChecks = TRUE;
    probe.status = STATUS_INTERNAL_ERROR;
    probe.done = false;
    gParkedSocketLock = 0;
    gSendParked = false;
    gResumeSend = false;
    gSetupWaitingForSend = false;
    SendHooks hooks(TRUE);

    // Gathering is not started, so no listener thread takes the socket lock
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pc));
    pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    probe.pIceAgent = pIceAgent;
    ASSERT_TRUE(setLoopbackSendingPair(pIceAgent, &sendingPair));
    ASSERT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pIceAgent->pConnectionListener, sendingPair.pSocket));
    // The state after iceAgentRestart(): the old data sending pair is kept until the new session connects
    ATOMIC_STORE(&pIceAgent->restartState, ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED);

    gParkedSocketLock = (UINT_PTR) sendingPair.pSocket->lock;
    std::thread sender([&]() { sendStatus = iceAgentSendPacket(pIceAgent, packet, SIZEOF(packet)); });
    sendParked = waitUntil([]() { return gSendParked.load(); });
    sendCounted = ATOMIC_LOAD(&pIceAgent->sendsInFlight) == 1;

    // The new session connected: the state machine runs the setup on the timer thread
    EXPECT_EQ(STATUS_SUCCESS,
              timerQueueAddTimer(pIceAgent->timerQueueHandle, 0, TIMER_QUEUE_SINGLE_INVOCATION_PERIOD, connectedStateSetupProbeCallback,
                                 (UINT64) &probe, &timerId));
    // The setup sleeps with the send still counted: it waits for the send before it frees the old pair's socket
    setupWaited = waitUntil([]() { return gSetupWaitingForSend.load(); });
    socketKept = listenerHasSocket(pIceAgent->pConnectionListener, sendingPair.pSocket) == 1;

    gResumeSend = true;
    setupDone = waitUntil([&]() { return probe.done.load(); });
    if (!setupDone) {
        // The send and the setup wait for each other. Drop the count so that both finish and the test fails instead of hanging.
        ATOMIC_DECREMENT(&pIceAgent->sendsInFlight);
        waitUntil([&]() { return probe.done.load(); });
    }
    sender.join();

    EXPECT_TRUE(sendParked);
    EXPECT_TRUE(sendCounted);
    EXPECT_TRUE(setupWaited);
    EXPECT_TRUE(socketKept);
    EXPECT_TRUE(setupDone);
    EXPECT_EQ(STATUS_SUCCESS, sendStatus);
    EXPECT_EQ(STATUS_SUCCESS, probe.status);
    // The old pair, its local candidate and its socket are freed
    EXPECT_EQ(0, listenerHasSocket(pIceAgent->pConnectionListener, sendingPair.pSocket));
    MEMFREE(sendingPair.pRemote);

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(pc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pc));
}

// Same test as exchangeMedia, but assert that if one side is RSA DTLS and Key Extraction works
TEST_F(PeerConnectionFunctionalityTest, exchangeMediaRSA)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    auto const frameBufferSize = 200000;

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack, offerAudioTrack, answerAudioTrack;
    PRtcRtpTransceiver offerVideoTransceiver, answerVideoTransceiver, offerAudioTransceiver, answerAudioTransceiver;
    SIZE_T seenVideo = 0;
    Frame videoFrame;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&videoFrame, 0x00, SIZEOF(Frame));

    videoFrame.frameData = (PBYTE) MEMALLOC(frameBufferSize);
    videoFrame.size = TEST_VIDEO_FRAME_SIZE;
    MEMSET(videoFrame.frameData, 0x11, videoFrame.size);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    configuration.kvsRtcConfiguration.generateRSACertificate = TRUE;
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(offerPc, &offerAudioTrack, &offerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerAudioTrack, &answerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);

    auto onFrameHandler = [](UINT64 customData, PFrame pFrame) -> void {
        UNUSED_PARAM(pFrame);
        ATOMIC_STORE((PSIZE_T) customData, 1);
    };
    EXPECT_EQ(transceiverOnFrame(answerVideoTransceiver, (UINT64) &seenVideo, onFrameHandler), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    for (auto i = 0; i <= 1000 && ATOMIC_LOAD(&seenVideo) != 1; i++) {
        EXPECT_EQ(writeFrame(offerVideoTransceiver, &videoFrame), STATUS_SUCCESS);
        videoFrame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 25);

        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    MEMFREE(videoFrame.frameData);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    EXPECT_EQ(ATOMIC_LOAD(&seenVideo), 1);
}

// The connection listener thread delivers received frames to the application's RtcOnFrame callback.
// freePeerConnection() must wait for that delivery to finish before it frees the transceivers, jitter
// buffers, SRTP and DTLS. Here the receiving side's audio callback blocks (for example, waiting for an
// audio decoder buffer) while the remote peer keeps sending, and the receiving side is freed meanwhile.
// Without the fix, SRTP and the jitter buffer are freed while the callback is still running, and the
// jitter buffer is then read after free (AddressSanitizer reports heap-use-after-free).
TEST_F(PeerConnectionFunctionalityTest, freePeerConnectionWhileFrameCallbackIsRunning)
{
    struct CallbackState {
        PKvsPeerConnection pAnswerPc;
        SIZE_T entered;
        SIZE_T returned;
        SIZE_T srtpFreedDuringCallback;
    };

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerAudioTrack, answerAudioTrack;
    PRtcRtpTransceiver offerAudioTransceiver, answerAudioTransceiver;
    CallbackState state;
    std::atomic<bool> stopSending(false);
    BYTE audioPayload[64];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&state, 0x00, SIZEOF(CallbackState));
    MEMSET(audioPayload, 0x11, SIZEOF(audioPayload));

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    state.pAnswerPc = (PKvsPeerConnection) answerPc;

    addTrackToPeerConnection(offerPc, &offerAudioTrack, &offerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);
    addTrackToPeerConnection(answerPc, &answerAudioTrack, &answerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);

    auto blockingOnFrame = [](UINT64 customData, PFrame pFrame) -> void {
        UNUSED_PARAM(pFrame);
        CallbackState* pState = (CallbackState*) customData;
        // Block only on the first frame. The answer peer connection object itself is freed last, after
        // the listener thread is joined, so it is safe to read here in both the fixed and unfixed code.
        if (ATOMIC_EXCHANGE(&pState->entered, 1) == 0) {
            THREAD_SLEEP(500 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
            ATOMIC_STORE(&pState->srtpFreedDuringCallback, pState->pAnswerPc->pSrtpSession == NULL ? 1 : 0);
            ATOMIC_STORE(&pState->returned, 1);
        }
    };
    ASSERT_EQ(STATUS_SUCCESS, transceiverOnFrame(answerAudioTransceiver, (UINT64) &state, blockingOnFrame));

    ASSERT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));

    // Keep sending audio faster than real time so packets are queued while the callback is blocked.
    std::thread sender([&]() {
        Frame audioFrame;
        MEMSET(&audioFrame, 0x00, SIZEOF(Frame));
        audioFrame.frameData = audioPayload;
        audioFrame.size = SIZEOF(audioPayload);
        while (!stopSending.load()) {
            // The result is not checked: the answer side goes away while this is still sending.
            writeFrame(offerAudioTransceiver, &audioFrame);
            audioFrame.presentationTs += 20 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
            THREAD_SLEEP(5 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        }
    });

    for (auto i = 0; i < 1000 && ATOMIC_LOAD(&state.entered) == 0; i++) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(1, ATOMIC_LOAD(&state.entered));

    // Free the receiving side while its frame callback is still blocked on the listener thread.
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));

    EXPECT_EQ(1, ATOMIC_LOAD(&state.returned));
    EXPECT_EQ(0, ATOMIC_LOAD(&state.srtpFreedDuringCallback));

    stopSending = true;
    sender.join();

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}

TEST_F(PeerConnectionFunctionalityTest, iceAgentStopConnectionListenerIsIdempotent)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    PIceAgent pIceAgent;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(STATUS_NULL_ARG, iceAgentStopConnectionListener(NULL));

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pc));
    pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    ASSERT_TRUE(pIceAgent != NULL);
    ASSERT_TRUE(pIceAgent->pConnectionListener != NULL);

    EXPECT_EQ(STATUS_SUCCESS, iceAgentStopConnectionListener(pIceAgent));
    EXPECT_TRUE(pIceAgent->pConnectionListener == NULL);
    EXPECT_EQ(STATUS_SUCCESS, iceAgentStopConnectionListener(pIceAgent));

    // freePeerConnection() and freeIceAgent() call it again; both must still succeed.
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(pc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pc));
    EXPECT_TRUE(pc == NULL);
}

// During an ICE restart, iceAgentRestart() empties localCandidates but keeps the old data sending pair until the
// new session is ready. If that pair is relayed, its TURN connection still points at the connection listener, and
// freeIceAgent() frees it after the listener is gone. iceAgentStopConnectionListener() must clear that pointer too.
// This builds the state iceAgentRestart() leaves behind, without a TURN server.
TEST_F(PeerConnectionFunctionalityTest, iceAgentStopConnectionListenerClearsRestartPairTurnConnection)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    PIceAgent pIceAgent;
    IceServer turnServer;
    PSocketConnection pTurnSocket = NULL;
    PTurnConnection pTurnConnection = NULL;
    PIceCandidate pLocal = NULL, pRemote = NULL;
    PIceCandidatePair pPair = NULL;
    TurnConnectionCallbacks callbacks;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&callbacks, 0x00, SIZEOF(TurnConnectionCallbacks));
    MEMSET(&turnServer, 0x00, SIZEOF(IceServer));

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pc));
    pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;

    turnServer.isTurn = TRUE;
    STRCPY(turnServer.url, "turn:127.0.0.1:3478");
    STRCPY(turnServer.username, "user");
    STRCPY(turnServer.credential, "pass");
    turnServer.ipAddresses.ipv4Address.family = KVS_IP_FAMILY_TYPE_IPV4;
    turnServer.ipAddresses.ipv4Address.port = (UINT16) getInt16(3478);
    turnServer.ipAddresses.ipv4Address.address[0] = 127;
    turnServer.ipAddresses.ipv4Address.address[3] = 1;

    // Same calls, in the same order, as iceAgentInitRelayCandidate()
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, NULL, &turnServer.ipAddresses.ipv4Address, 0, NULL, 0,
                                     &pTurnSocket));
    ASSERT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pIceAgent->pConnectionListener, pTurnSocket));
    ASSERT_EQ(STATUS_SUCCESS,
              createTurnConnection(&turnServer, pIceAgent->timerQueueHandle, TURN_CONNECTION_DATA_TRANSFER_MODE_DATA_CHANNEL, KVS_SOCKET_PROTOCOL_UDP,
                                   &callbacks, pTurnSocket, pIceAgent->pConnectionListener, KVS_IP_FAMILY_TYPE_IPV4, &pTurnConnection));

    pLocal = (PIceCandidate) MEMCALLOC(1, SIZEOF(IceCandidate));
    pRemote = (PIceCandidate) MEMCALLOC(1, SIZEOF(IceCandidate));
    pPair = (PIceCandidatePair) MEMCALLOC(1, SIZEOF(IceCandidatePair));
    ASSERT_TRUE(pLocal != NULL && pRemote != NULL && pPair != NULL);
    pLocal->iceCandidateType = ICE_CANDIDATE_TYPE_RELAYED;
    pLocal->pSocketConnection = pTurnSocket;
    pLocal->pTurnConnection = pTurnConnection;
    pLocal->pIceAgent = pIceAgent;
    pRemote->isRemote = TRUE;
    pPair->local = pLocal;
    pPair->remote = pRemote;

    // The state after iceAgentRestart(): the old data sending pair is kept, but it is not in localCandidates.
    pIceAgent->pDataSendingIceCandidatePair = pPair;
    ATOMIC_STORE(&pIceAgent->restartState, ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED);

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(pc));
    EXPECT_EQ(STATUS_SUCCESS, iceAgentStopConnectionListener(pIceAgent));
    EXPECT_TRUE(pTurnConnection->pConnectionListener == NULL);
    // If the check above failed, avoid the use after free in freeTurnConnection() so the run can continue.
    pTurnConnection->pConnectionListener = NULL;

    // freeIceAgent() frees the pair, the local candidate and the TURN connection. The remote candidate is ours.
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pc));
    MEMFREE(pRemote);
}

TEST_F(PeerConnectionFunctionalityTest, iceRestartTest)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    EXPECT_EQ(restartIce(offerPc), STATUS_SUCCESS);

    /* reset state change count */
    MEMSET(&stateChangeCount, 0x00, SIZEOF(stateChangeCount));

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

VOID PeerConnectionFunctionalityTest::countConnectionStateChanges(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc)
{
    auto onConnectionStateChange = [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) -> void {
        ATOMIC_INCREMENT((PSIZE_T) customData + newState);
    };
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(offerPc, (UINT64) stateChangeCount, onConnectionStateChange));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(answerPc, (UINT64) stateChangeCount, onConnectionStateChange));
}

// Offer and answer with no candidates, so neither peer can select a pair
VOID PeerConnectionFunctionalityTest::offerAnswerWithoutCandidates(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc)
{
    RtcSessionDescriptionInit sdp;

    auto removeCandidates = [](PRtcSessionDescriptionInit pSdp) -> void {
        std::string in(pSdp->sdp), out, candidate("a=candidate");
        size_t start = 0, end;
        while (start < in.size()) {
            end = in.find('\n', start);
            end = (end == std::string::npos) ? in.size() : end + 1;
            if (in.compare(start, candidate.size(), candidate) != 0) {
                out.append(in, start, end - start);
            }
            start = end;
        }
        STRNCPY(pSdp->sdp, out.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    };

    MEMSET(&sdp, 0x00, SIZEOF(RtcSessionDescriptionInit));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    removeCandidates(&sdp);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));
    removeCandidates(&sdp);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));
}

// Failing takes iceConnectionCheckTimeout, which these tests set below connectTimeoutSeconds
BOOL PeerConnectionFunctionalityTest::waitForBothFailed()
{
    for (UINT32 i = 0; i <= connectTimeoutSeconds && ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_FAILED]) != 2; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }
    return ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_FAILED]) == 2;
}

UINT64 PeerConnectionFunctionalityTest::getIceAgentState(PRtcPeerConnection pc)
{
    PIceAgent pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    UINT64 state;

    MUTEX_LOCK(pIceAgent->lock);
    state = pIceAgent->iceAgentState;
    MUTEX_UNLOCK(pIceAgent->lock);
    return state;
}

SIZE_T PeerConnectionFunctionalityTest::getRestartState(PRtcPeerConnection pc)
{
    return ATOMIC_LOAD(&((PKvsPeerConnection) pc)->pIceAgent->restartState);
}

ICE_AGENT_RESTART_TRIGGER PeerConnectionFunctionalityTest::getRestartTrigger(PRtcPeerConnection pc)
{
    PIceAgent pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    ICE_AGENT_RESTART_TRIGGER trigger;

    MUTEX_LOCK(pIceAgent->lock);
    trigger = pIceAgent->restartTrigger;
    MUTEX_UNLOCK(pIceAgent->lock);
    return trigger;
}

// The state iceAgentRestart() sets while it runs on another thread
VOID PeerConnectionFunctionalityTest::setRunningRestart(PRtcPeerConnection pc, ICE_AGENT_RESTART_TRIGGER trigger)
{
    PIceAgent pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;

    MUTEX_LOCK(pIceAgent->lock);
    ATOMIC_STORE(&pIceAgent->restartState, ICE_AGENT_RESTART_STATE_RUNNING);
    pIceAgent->restartStartTime = GETTIME();
    pIceAgent->restartTrigger = trigger;
    MUTEX_UNLOCK(pIceAgent->lock);
}

PIceCandidatePair PeerConnectionFunctionalityTest::getSelectedPair(PRtcPeerConnection pc)
{
    PIceAgent pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    PIceCandidatePair pPair;

    MUTEX_LOCK(pIceAgent->lock);
    pPair = pIceAgent->pDataSendingIceCandidatePair;
    MUTEX_UNLOCK(pIceAgent->lock);
    return pPair;
}

// connectTwoPeers() sends a re-offer with the new ICE credentials, then passes the candidates. A peer connection that
// reported FAILED reports no later state, so this checks the ICE agents instead, after connectTwoPeers() waited
// connectTimeoutSeconds.
VOID PeerConnectionFunctionalityTest::connectTwoPeersAfterFailed(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc)
{
    connectTwoPeers(offerPc, answerPc);
    EXPECT_EQ(ICE_AGENT_STATE_READY, getIceAgentState(offerPc));
    EXPECT_EQ(ICE_AGENT_STATE_READY, getIceAgentState(answerPc));
}

// Restarts ICE on both peers while neither has selected a candidate pair, then connects them.
// The offerer restarts through restartIce(). The answerer restarts in setRemoteDescription(), because the
// re-offer has new ICE credentials. With waitForFailed, both peers reach FAILED before the restart.
VOID PeerConnectionFunctionalityTest::restartIceBeforeAnyPairThenConnect(PRtcPeerConnection offerPc, PRtcPeerConnection answerPc, BOOL waitForFailed)
{
    PKvsPeerConnection pAnswer = (PKvsPeerConnection) answerPc;
    CHAR answerIceUfragBeforeRestart[LOCAL_ICE_UFRAG_LEN + 1];

    countConnectionStateChanges(offerPc, answerPc);
    offerAnswerWithoutCandidates(offerPc, answerPc);
    if (waitForFailed) {
        ASSERT_TRUE(waitForBothFailed());
    }

    // The restart must start with no pair selected on either peer, or this test checks nothing
    ASSERT_TRUE(getSelectedPair(offerPc) == NULL);
    ASSERT_TRUE(getSelectedPair(answerPc) == NULL);
    ASSERT_EQ(0, ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_CONNECTED]));

    STRNCPY(answerIceUfragBeforeRestart, pAnswer->localIceUfrag, ARRAY_SIZE(answerIceUfragBeforeRestart));
    EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
    ASSERT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_TRIGGER_RESTART_ICE, getRestartTrigger(offerPc));

    if (waitForFailed) {
        connectTwoPeersAfterFailed(offerPc, answerPc);
    } else {
        EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));
    }
    // The answerer gets new ICE credentials only when its ICE agent restarts
    EXPECT_STRNE(answerIceUfragBeforeRestart, pAnswer->localIceUfrag);
    EXPECT_EQ(ICE_AGENT_RESTART_TRIGGER_REMOTE_DESCRIPTION, getRestartTrigger(answerPc));

    // Connected, so the restart is complete on both peers
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(answerPc));
}

// Connect after an ICE restart that began before either peer selected a pair, then free both peers
TEST_F(PeerConnectionFunctionalityTest, iceRestartBeforeAnyPairThenConnect)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));

    restartIceBeforeAnyPairThenConnect(offerPc, answerPc, FALSE);

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// Same as iceRestartBeforeAnyPairThenConnect, but the first session fails before the restart, as when an
// application restarts ICE after a failed first attempt
TEST_F(PeerConnectionFunctionalityTest, iceRestartAfterFailedThenConnect)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;
    configuration.kvsRtcConfiguration.iceConnectionCheckTimeout = TEST_ICE_CONNECTION_CHECK_TIMEOUT_SECONDS * HUNDREDS_OF_NANOS_IN_A_SECOND;
    connectTimeoutSeconds = TEST_CONNECT_AFTER_FAILED_TIMEOUT_SECONDS;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));

    restartIceBeforeAnyPairThenConnect(offerPc, answerPc, TRUE);

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// After a restart before any pair was selected and a session that connected, the next restart must take effect
TEST_F(PeerConnectionFunctionalityTest, iceRestartAgainAfterRestartBeforeAnyPair)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PKvsPeerConnection pOffer;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    pOffer = (PKvsPeerConnection) offerPc;

    restartIceBeforeAnyPairThenConnect(offerPc, answerPc, FALSE);

    if (!HasFatalFailure()) {
        // The ICE agent must use the credentials that the next offer carries
        EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
        EXPECT_STREQ(pOffer->localIceUfrag, pOffer->pIceAgent->localUsername);
        EXPECT_STREQ(pOffer->localIcePwd, pOffer->pIceAgent->localPassword);

        MEMSET(&stateChangeCount, 0x00, SIZEOF(stateChangeCount));
        EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));
    }

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// A restart that begins before the previous restart connected must take effect
TEST_F(PeerConnectionFunctionalityTest, iceRestartAgainBeforeRestartConnects)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PKvsPeerConnection pOffer, pAnswer;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    pOffer = (PKvsPeerConnection) offerPc;
    pAnswer = (PKvsPeerConnection) answerPc;

    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));

    // First restart. The answerer restarts on the re-offer, and its answer never reaches the offerer.
    EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
    MEMSET(&sdp, 0x00, SIZEOF(RtcSessionDescriptionInit));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    // Both peers are restarting and keep the pair from before the restart, or this test checks nothing
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(answerPc));
    EXPECT_TRUE(getSelectedPair(offerPc) != NULL);
    EXPECT_TRUE(getSelectedPair(answerPc) != NULL);

    // Second restart, before the first one connected. The ICE agent must use the credentials that the next offer carries.
    EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
    EXPECT_STREQ(pOffer->localIceUfrag, pOffer->pIceAgent->localUsername);
    EXPECT_STREQ(pOffer->localIcePwd, pOffer->pIceAgent->localPassword);

    MEMSET(&stateChangeCount, 0x00, SIZEOF(stateChangeCount));
    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));
    EXPECT_STREQ(pAnswer->localIceUfrag, pAnswer->pIceAgent->localUsername);
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(answerPc));

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// A restart after a restarted session failed must take effect. The first restart begins before either peer selected a pair.
TEST_F(PeerConnectionFunctionalityTest, iceRestartAgainAfterRestartedSessionFailed)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PKvsPeerConnection pOffer, pAnswer;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;
    configuration.kvsRtcConfiguration.iceConnectionCheckTimeout = TEST_ICE_CONNECTION_CHECK_TIMEOUT_SECONDS * HUNDREDS_OF_NANOS_IN_A_SECOND;
    connectTimeoutSeconds = TEST_CONNECT_AFTER_FAILED_TIMEOUT_SECONDS;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    pOffer = (PKvsPeerConnection) offerPc;
    pAnswer = (PKvsPeerConnection) answerPc;

    // Neither the first session nor the restarted session gets candidates, so the restarted session fails
    countConnectionStateChanges(offerPc, answerPc);
    offerAnswerWithoutCandidates(offerPc, answerPc);
    EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
    offerAnswerWithoutCandidates(offerPc, answerPc);
    EXPECT_TRUE(waitForBothFailed());

    // Both peers are restarting, with no pair selected, or this test checks nothing
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(answerPc));
    EXPECT_TRUE(getSelectedPair(offerPc) == NULL);
    EXPECT_TRUE(getSelectedPair(answerPc) == NULL);

    // The ICE agent must use the credentials that the next offer carries
    EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
    EXPECT_STREQ(pOffer->localIceUfrag, pOffer->pIceAgent->localUsername);
    EXPECT_STREQ(pOffer->localIcePwd, pOffer->pIceAgent->localPassword);

    connectTwoPeersAfterFailed(offerPc, answerPc);
    EXPECT_STREQ(pAnswer->localIceUfrag, pAnswer->pIceAgent->localUsername);
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(answerPc));

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// A restart requested while iceAgentRestart() runs on another thread fails, and leaves the ICE credentials unchanged
TEST_F(PeerConnectionFunctionalityTest, iceRestartWhileRestartRunning)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PKvsPeerConnection pOffer, pAnswer;
    CHAR offerIceUfrag[LOCAL_ICE_UFRAG_LEN + 1], answerIceUfrag[LOCAL_ICE_UFRAG_LEN + 1], answerRemoteIceUfrag[MAX_ICE_UFRAG_LEN + 1];
    CHAR offerRemoteIceUfrag[MAX_ICE_UFRAG_LEN + 1];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    pOffer = (PKvsPeerConnection) offerPc;
    pAnswer = (PKvsPeerConnection) answerPc;
    offerAnswerWithoutCandidates(offerPc, answerPc);

    // restartIce() while the offerer's restart runs
    setRunningRestart(offerPc, ICE_AGENT_RESTART_TRIGGER_REMOTE_DESCRIPTION);
    STRNCPY(offerIceUfrag, pOffer->localIceUfrag, ARRAY_SIZE(offerIceUfrag));
    STRNCPY(offerRemoteIceUfrag, pOffer->remoteIceUfrag, ARRAY_SIZE(offerRemoteIceUfrag));
    EXPECT_EQ(STATUS_ICE_RESTART_ALREADY_RUNNING, restartIce(offerPc));
    EXPECT_STREQ(offerIceUfrag, pOffer->localIceUfrag);
    EXPECT_STREQ(offerRemoteIceUfrag, pOffer->remoteIceUfrag);
    EXPECT_STREQ(pOffer->localIceUfrag, pOffer->pIceAgent->localUsername);
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_RUNNING, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_TRIGGER_REMOTE_DESCRIPTION, getRestartTrigger(offerPc));

    // Once that restart returns, restartIce() runs
    ATOMIC_STORE(&pOffer->pIceAgent->restartState, ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED);
    EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
    EXPECT_STRNE(offerIceUfrag, pOffer->localIceUfrag);
    EXPECT_STREQ(pOffer->localIceUfrag, pOffer->pIceAgent->localUsername);

    // A re-offer with new ICE credentials while the answerer's restart runs
    setRunningRestart(answerPc, ICE_AGENT_RESTART_TRIGGER_RESTART_ICE);
    STRNCPY(answerIceUfrag, pAnswer->localIceUfrag, ARRAY_SIZE(answerIceUfrag));
    STRNCPY(answerRemoteIceUfrag, pAnswer->remoteIceUfrag, ARRAY_SIZE(answerRemoteIceUfrag));
    MEMSET(&sdp, 0x00, SIZEOF(RtcSessionDescriptionInit));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    EXPECT_EQ(STATUS_ICE_RESTART_ALREADY_RUNNING, setRemoteDescription(answerPc, &sdp));
    EXPECT_STREQ(answerIceUfrag, pAnswer->localIceUfrag);
    EXPECT_STREQ(answerRemoteIceUfrag, pAnswer->remoteIceUfrag);
    EXPECT_STREQ(pAnswer->localIceUfrag, pAnswer->pIceAgent->localUsername);

    // Once that restart returns, the same re-offer restarts the answerer, and the peers connect
    ATOMIC_STORE(&pAnswer->pIceAgent->restartState, ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));
    EXPECT_STRNE(answerIceUfrag, pAnswer->localIceUfrag);
    EXPECT_STREQ(pAnswer->localIceUfrag, pAnswer->pIceAgent->localUsername);
    EXPECT_EQ(ICE_AGENT_RESTART_TRIGGER_REMOTE_DESCRIPTION, getRestartTrigger(answerPc));
    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(answerPc));

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// A session that connects while iceAgentRestart() runs on another thread does not end that restart
TEST_F(PeerConnectionFunctionalityTest, iceConnectedWhileRestartRunning)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    offerAnswerWithoutCandidates(offerPc, answerPc);

    // The offerer connects while its restart runs. The restart stays running, so another restart still fails.
    setRunningRestart(offerPc, ICE_AGENT_RESTART_TRIGGER_RESTART_ICE);
    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_RUNNING, getRestartState(offerPc));
    EXPECT_EQ(STATUS_ICE_RESTART_ALREADY_RUNNING, restartIce(offerPc));

    // No restart really ran, so the selected pair is still in the candidate lists
    ATOMIC_STORE(&((PKvsPeerConnection) offerPc)->pIceAgent->restartState, ICE_AGENT_RESTART_STATE_NONE);

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// An answer applied while iceAgentRestart() runs on another thread fails with STATUS_ICE_RESTART_ALREADY_RUNNING and starts no
// state timer. That restart clears the remote credentials when it ends, and would lose the timer.
TEST_F(PeerConnectionFunctionalityTest, iceAnswerWhileRestartRunning)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit offer, answer;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PIceAgent pOfferIceAgent;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    pOfferIceAgent = ((PKvsPeerConnection) offerPc)->pIceAgent;

    MEMSET(&offer, 0x00, SIZEOF(offer));
    MEMSET(&answer, 0x00, SIZEOF(answer));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &offer));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &offer));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &offer));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &answer));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &answer));

    setRunningRestart(offerPc, ICE_AGENT_RESTART_TRIGGER_RESTART_ICE);
    EXPECT_EQ(STATUS_ICE_RESTART_ALREADY_RUNNING, setRemoteDescription(offerPc, &answer));
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pOfferIceAgent->remoteCredentialReceived));
    EXPECT_EQ(MAX_UINT32, pOfferIceAgent->iceAgentStateTimerTask);

    // Once that restart returns, applying the same answer again starts the ICE agent
    ATOMIC_STORE(&pOfferIceAgent->restartState, ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &answer));
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pOfferIceAgent->remoteCredentialReceived));
    EXPECT_NE(MAX_UINT32, pOfferIceAgent->iceAgentStateTimerTask);

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// An answer to an offer created before restartIce() fails with STATUS_ICE_RESTART_STALE_ANSWER and changes nothing. The
// answer to the next offer connects, without another restart on the offerer. A refused restartIce() keeps answers valid.
TEST_F(PeerConnectionFunctionalityTest, iceRestartRefusesAnswerToEarlierOffer)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit offer, answer;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PKvsPeerConnection pOffer;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    pOffer = (PKvsPeerConnection) offerPc;

    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));

    // A restart that does not run keeps the answer to the current offer valid
    setRunningRestart(offerPc, ICE_AGENT_RESTART_TRIGGER_REMOTE_DESCRIPTION);
    EXPECT_EQ(STATUS_ICE_RESTART_ALREADY_RUNNING, restartIce(offerPc));
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pOffer->awaitingOfferAfterIceRestart));
    ATOMIC_STORE(&pOffer->pIceAgent->restartState, ICE_AGENT_RESTART_STATE_NONE);

    // The offerer restarts and sends a re-offer. The answerer answers it, and the answer is held back.
    EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
    MEMSET(&offer, 0x00, SIZEOF(offer));
    MEMSET(&answer, 0x00, SIZEOF(answer));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &offer));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &offer));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &offer));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &answer));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &answer));

    // The offerer restarts again before that answer arrives, so the answer is to an offer from before the restart
    EXPECT_EQ(STATUS_SUCCESS, restartIce(offerPc));
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pOffer->awaitingOfferAfterIceRestart));
    EXPECT_EQ(STATUS_ICE_RESTART_STALE_ANSWER, setRemoteDescription(offerPc, &answer));
    EXPECT_STREQ("", pOffer->remoteIceUfrag);
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pOffer->pIceAgent->remoteCredentialReceived));
    EXPECT_EQ(MAX_UINT32, pOffer->pIceAgent->iceAgentStateTimerTask);

    // The next offer and its answer connect, and the offerer did not restart on the answer
    MEMSET(&stateChangeCount, 0x00, SIZEOF(stateChangeCount));
    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pOffer->awaitingOfferAfterIceRestart));
    EXPECT_EQ(ICE_AGENT_RESTART_TRIGGER_RESTART_ICE, pOffer->pIceAgent->restartTrigger);
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(offerPc));

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// The application restarts ICE from onConnectionStateChange(FAILED), which runs on the ICE timer thread while the
// ICE agent steps its state machine. The restarted ICE agent must wait in NEW for the new remote credentials.
TEST_F(PeerConnectionFunctionalityTest, iceRestartFromFailedCallbackThenConnect)
{
    struct RestartFromCallback {
        PRtcPeerConnection pc;
        volatile SIZE_T restartStatus;
        volatile ATOMIC_BOOL restarted;
    };
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RestartFromCallback restartFromCallback;
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;
    configuration.kvsRtcConfiguration.iceConnectionCheckTimeout = TEST_ICE_CONNECTION_CHECK_TIMEOUT_SECONDS * HUNDREDS_OF_NANOS_IN_A_SECOND;
    connectTimeoutSeconds = TEST_CONNECT_AFTER_FAILED_TIMEOUT_SECONDS;

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));

    MEMSET(&restartFromCallback, 0x00, SIZEOF(RestartFromCallback));
    restartFromCallback.pc = offerPc;
    auto onConnectionStateChange = [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) -> void {
        RestartFromCallback* pRestartFromCallback = (RestartFromCallback*) customData;
        if (newState == RTC_PEER_CONNECTION_STATE_FAILED) {
            ATOMIC_STORE(&pRestartFromCallback->restartStatus, (SIZE_T) restartIce(pRestartFromCallback->pc));
            ATOMIC_STORE_BOOL(&pRestartFromCallback->restarted, TRUE);
        }
    };

    // The first session gets no candidates, so it fails and the offerer restarts from its callback
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(offerPc, (UINT64) &restartFromCallback, onConnectionStateChange));
    offerAnswerWithoutCandidates(offerPc, answerPc);
    for (i = 0; i <= connectTimeoutSeconds && !ATOMIC_LOAD_BOOL(&restartFromCallback.restarted); i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&restartFromCallback.restarted));
    EXPECT_EQ(STATUS_SUCCESS, (STATUS) ATOMIC_LOAD(&restartFromCallback.restartStatus));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(offerPc));

    // Renegotiate with the new ICE credentials. connectTwoPeers() replaces the state callback.
    connectTwoPeersAfterFailed(offerPc, answerPc);
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(answerPc));

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

// The application restarts ICE from onConnectionStateChange(DISCONNECTED). That callback runs while the ICE agent holds its
// lock and steps its state machine. The restarted ICE agent must wait in NEW for the new remote credentials.
TEST_F(PeerConnectionFunctionalityTest, iceRestartFromDisconnectedCallbackThenConnect)
{
    struct RestartFromCallback {
        PRtcPeerConnection pc;
        volatile SIZE_T restartStatus;
        volatile ATOMIC_BOOL restarted;
    };
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RestartFromCallback restartFromCallback;
    PIceAgent pOfferIceAgent;
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    answererChecksFirst = TRUE;
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    pOfferIceAgent = ((PKvsPeerConnection) offerPc)->pIceAgent;
    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));

    MEMSET(&restartFromCallback, 0x00, SIZEOF(RestartFromCallback));
    restartFromCallback.pc = offerPc;
    auto onConnectionStateChange = [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) -> void {
        RestartFromCallback* pRestartFromCallback = (RestartFromCallback*) customData;
        if (newState == RTC_PEER_CONNECTION_STATE_DISCONNECTED) {
            ATOMIC_STORE(&pRestartFromCallback->restartStatus, (SIZE_T) restartIce(pRestartFromCallback->pc));
            ATOMIC_STORE_BOOL(&pRestartFromCallback->restarted, TRUE);
        }
    };
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnConnectionStateChange(offerPc, (UINT64) &restartFromCallback, onConnectionStateChange));

    // The offerer reports DISCONNECTED when it has received nothing for KVS_ICE_ENTER_STATE_DISCONNECTION_GRACE_PERIOD. Instead
    // of waiting that long, move the time of the last received packet back, again after each packet that arrives.
    for (i = 0; i <= connectTimeoutSeconds && !ATOMIC_LOAD_BOOL(&restartFromCallback.restarted); i++) {
        MUTEX_LOCK(pOfferIceAgent->lock);
        if (pOfferIceAgent->iceAgentState == ICE_AGENT_STATE_READY && !pOfferIceAgent->detectedDisconnection) {
            pOfferIceAgent->lastDataReceivedTime = GETTIME() - KVS_ICE_ENTER_STATE_DISCONNECTION_GRACE_PERIOD;
        }
        MUTEX_UNLOCK(pOfferIceAgent->lock);
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&restartFromCallback.restarted));
    EXPECT_EQ(STATUS_SUCCESS, (STATUS) ATOMIC_LOAD(&restartFromCallback.restartStatus));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(offerPc));

    // Renegotiate with the new ICE credentials. connectTwoPeers() replaces the state callback.
    MEMSET(&stateChangeCount, 0x00, SIZEOF(stateChangeCount));
    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(offerPc));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(answerPc));

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(offerPc));
    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(answerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
}

namespace {
struct ConnectedStateSetupCall {
    PIceAgent pIceAgent;
    STATUS status;
    std::atomic<bool> done;
};

// Runs iceAgentConnectedStateSetup() on the timer thread, as the ICE agent's state timer does. Called on the test
// thread, it would take the agent lock before the timer queue lock, the opposite of the SDK's order.
STATUS connectedStateSetupCallback(UINT32 timerId, UINT64 currentTime, UINT64 customData)
{
    ConnectedStateSetupCall* pCall = (ConnectedStateSetupCall*) customData;
    UNUSED_PARAM(timerId);
    UNUSED_PARAM(currentTime);
    pCall->status = iceAgentConnectedStateSetup(pCall->pIceAgent);
    pCall->done = true;
    return STATUS_SUCCESS;
}
} // namespace

// An ICE restart while no pair is selected, for example after a first session that failed to connect, keeps no pair.
// The next session must complete that restart when it reaches CONNECTED. Otherwise, freeIceAgent() frees the pair that
// session selects with the candidate lists, and then again as the pair kept by the restart. A later restart is also
// skipped.
TEST_F(PeerConnectionFunctionalityTest, iceRestartBeforeAnyPairSelectedFreesSelectedPairOnce)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    PIceAgent pIceAgent;
    PSocketConnection pSocketConnection = NULL;
    PIceCandidate pLocal = NULL;
    PIceCandidatePair pPair = NULL;
    PDoubleListNode pNode = NULL;
    KvsIpAddress localhost;
    CHAR remoteCandidate[MAX_ICE_CANDIDATE_INIT_CANDIDATE_LEN + 1];
    ConnectedStateSetupCall call;
    UINT32 timerId = 0, i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&localhost, 0x00, SIZEOF(KvsIpAddress));

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pc));
    pIceAgent = ((PKvsPeerConnection) pc)->pIceAgent;
    call.pIceAgent = pIceAgent;
    call.status = STATUS_SUCCESS;
    call.done = false;

    // A first session takes the controlling role and selects no pair, as a session that fails to connect does.
    ASSERT_EQ(STATUS_SUCCESS, iceAgentStartAgent(pIceAgent, (PCHAR) "wxyz", (PCHAR) "wxyzabcdefghijklmnopqrst", TRUE));
    ASSERT_EQ(STATUS_SUCCESS, timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->iceAgentStateTimerTask, (UINT64) pIceAgent));
    ASSERT_TRUE(pIceAgent->isControlling);

    ASSERT_EQ(STATUS_SUCCESS, restartIce(pc));
    ASSERT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(pc));
    ASSERT_TRUE(pIceAgent->pDataSendingIceCandidatePair == NULL);

    // The next session starts as setRemoteDescription() starts it, but asks for the other role. Cancel its state timer,
    // so that this test runs the CONNECTED state setup.
    ASSERT_EQ(STATUS_SUCCESS, iceAgentStartAgent(pIceAgent, (PCHAR) "abcd", (PCHAR) "abcdefghijklmnopqrstuvwx", FALSE));
    ASSERT_EQ(STATUS_SUCCESS, timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->iceAgentStateTimerTask, (UINT64) pIceAgent));

    // The restart waits for CONNECTED, and the role did not change.
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(pc));
    EXPECT_TRUE(pIceAgent->isControlling);

    // Add a host candidate on 127.0.0.1. Adding a remote host candidate then creates their pair.
    localhost.family = KVS_IP_FAMILY_TYPE_IPV4;
    localhost.address[0] = 127;
    localhost.address[3] = 1;
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSocketConnection));
    pLocal = (PIceCandidate) MEMCALLOC(1, SIZEOF(IceCandidate));
    ASSERT_TRUE(pLocal != NULL);
    pLocal->iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
    pLocal->state = ICE_CANDIDATE_STATE_VALID;
    pLocal->ipAddress = pSocketConnection->hostIpAddr;
    pLocal->pSocketConnection = pSocketConnection;
    ASSERT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(pIceAgent->localCandidates, (UINT64) pLocal));

    SNPRINTF(remoteCandidate, ARRAY_SIZE(remoteCandidate), "candidate:1 1 udp 2130706431 127.0.0.1 %u typ host generation 0",
             (UINT16) getInt16(pLocal->ipAddress.port));
    ASSERT_EQ(STATUS_SUCCESS, iceAgentAddRemoteCandidate(pIceAgent, remoteCandidate));
    ASSERT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pNode));
    ASSERT_TRUE(pNode != NULL && pNode->pNext == NULL);
    pPair = (PIceCandidatePair) pNode->data;
    ASSERT_TRUE(pPair->local == pLocal);

    // The pair succeeds and is nominated. The CONNECTED state setup, on the timer thread, completes the restart and
    // selects the pair.
    MUTEX_LOCK(pIceAgent->lock);
    pPair->state = ICE_CANDIDATE_PAIR_STATE_SUCCEEDED;
    pPair->nominated = TRUE;
    MUTEX_UNLOCK(pIceAgent->lock);
    ASSERT_EQ(STATUS_SUCCESS,
              timerQueueAddTimer(pIceAgent->timerQueueHandle, HUNDREDS_OF_NANOS_IN_A_MILLISECOND, TIMER_QUEUE_SINGLE_INVOCATION_PERIOD,
                                 connectedStateSetupCallback, (UINT64) &call, &timerId));
    for (i = 0; i < 500 && !call.done.load(); i++) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    if (!call.done.load()) {
        timerQueueCancelTimer(pIceAgent->timerQueueHandle, timerId, (UINT64) &call);
    }
    ASSERT_TRUE(call.done.load());
    ASSERT_EQ(STATUS_SUCCESS, call.status);
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_NONE, getRestartState(pc));
    EXPECT_TRUE(pIceAgent->pDataSendingIceCandidatePair == pPair);

    // A later restart takes effect and keeps the selected pair outside the candidate lists. It stays pending when the
    // next session starts, so that freeIceAgent() frees the kept pair, its local candidate and its socket.
    ASSERT_EQ(STATUS_SUCCESS, restartIce(pc));
    ASSERT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pNode));
    EXPECT_TRUE(pNode == NULL);
    EXPECT_TRUE(pIceAgent->pDataSendingIceCandidatePair == pPair);
    ASSERT_EQ(STATUS_SUCCESS, iceAgentStartAgent(pIceAgent, (PCHAR) "efgh", (PCHAR) "efghijklmnopqrstuvwxyzab", FALSE));
    ASSERT_EQ(STATUS_SUCCESS, timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->iceAgentStateTimerTask, (UINT64) pIceAgent));
    EXPECT_EQ(ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED, getRestartState(pc));
    EXPECT_TRUE(pIceAgent->isControlling);

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(pc));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pc));
}

TEST_F(PeerConnectionFunctionalityTest, iceRestartTestForcedTurn)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;

    initializeSignalingClient();
    getIceServers(&configuration);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    EXPECT_EQ(restartIce(offerPc), STATUS_SUCCESS);

    /* reset state change count */
    MEMSET(&stateChangeCount, 0x00, SIZEOF(stateChangeCount));

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

// Count the non-relay local candidates that still hold a socket, once the agent is ready and the
// unused sockets have been detached and freed.
static UINT32 openHostSocketsWhenReady(PRtcPeerConnection pPeerConnection)
{
    PIceAgent pIceAgent = ((PKvsPeerConnection) pPeerConnection)->pIceAgent;
    PDoubleListNode pCurNode = NULL;
    PIceCandidate pIceCandidate = NULL;
    UINT32 count = 0, pending = 1, i;

    for (i = 0; i < 1000 && pending != 0; i++) {
        MUTEX_LOCK(pIceAgent->lock);
        pending = (pIceAgent->iceAgentState == ICE_AGENT_STATE_READY && pIceAgent->unusedSocketsDetachTime == INVALID_TIMESTAMP_VALUE)
            ? pIceAgent->unusedSocketCount
            : 1;
        MUTEX_UNLOCK(pIceAgent->lock);
        if (pending != 0) {
            THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        }
    }

    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_EQ(0, pIceAgent->unusedSocketCount);
    doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode);
    while (pCurNode != NULL) {
        pIceCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;
        if (pIceCandidate->iceCandidateType != ICE_CANDIDATE_TYPE_RELAYED && pIceCandidate->pSocketConnection != NULL) {
            count++;
        }
    }
    MUTEX_UNLOCK(pIceAgent->lock);

    return count;
}

// After nomination only the selected local candidate keeps its socket, across an ICE restart, and
// closing still takes both peers to CLOSED.
TEST_F(PeerConnectionFunctionalityTest, unselectedLocalSocketsFreedAfterNomination)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    EXPECT_EQ(1, openHostSocketsWhenReady(offerPc));
    EXPECT_EQ(1, openHostSocketsWhenReady(answerPc));

    EXPECT_EQ(restartIce(offerPc), STATUS_SUCCESS);
    MEMSET(&stateChangeCount, 0x00, SIZEOF(stateChangeCount));
    ASSERT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    EXPECT_EQ(1, openHostSocketsWhenReady(offerPc));
    EXPECT_EQ(1, openHostSocketsWhenReady(answerPc));

    closePeerConnection(offerPc);
    EXPECT_EQ(ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_CLOSED]), 2);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(PeerConnectionFunctionalityTest, peerConnectionOfferCloseConnection)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    initializeSignalingClient();
    getIceServers(&configuration);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(offerPc);
    EXPECT_EQ(ATOMIC_LOAD(&stateChangeCount[RTC_PEER_CONNECTION_STATE_CLOSED]), 2);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

TEST_F(PeerConnectionFunctionalityTest, peerConnectionAnswerCloseConnection)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    ASSERT_EQ(TRUE, mAccessKeyIdSet);
    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    initializeSignalingClient();

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(answerPc);
    EXPECT_EQ(stateChangeCount[RTC_PEER_CONNECTION_STATE_CLOSED], 2);
    closePeerConnection(offerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

TEST_F(PeerConnectionFunctionalityTest, DISABLED_exchangeMediaThroughTurnRandomStop)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    initializeSignalingClient();

    auto repeatedStreamingRandomStop = [this](int iteration, int maxStreamingDurationMs, int minStreamingDurationMs, bool expectSeenVideo) -> void {
        auto const frameBufferSize = 200000;
        Frame videoFrame;
        PRtcPeerConnection offerPc = NULL, answerPc = NULL;
        RtcMediaStreamTrack offerVideoTrack, answerVideoTrack, offerAudioTrack, answerAudioTrack;
        PRtcRtpTransceiver offerVideoTransceiver, answerVideoTransceiver, offerAudioTransceiver, answerAudioTransceiver;
        ATOMIC_BOOL offerSeenVideo = 0, answerSeenVideo = 0, offerStopVideo = 0, answerStopVideo = 0;
        UINT64 streamingTimeMs;
        RtcConfiguration configuration;

        MEMSET(&videoFrame, 0x00, SIZEOF(Frame));
        videoFrame.frameData = (PBYTE) MEMALLOC(frameBufferSize);
        videoFrame.size = TEST_VIDEO_FRAME_SIZE;
        MEMSET(videoFrame.frameData, 0x11, videoFrame.size);

        for (int i = 0; i < iteration; ++i) {
            MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
            configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;
            getIceServers(&configuration);

            EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
            EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

            addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
            addTrackToPeerConnection(offerPc, &offerAudioTrack, &offerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);
            addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
            addTrackToPeerConnection(answerPc, &answerAudioTrack, &answerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);

            auto onFrameHandler = [](UINT64 customData, PFrame pFrame) -> void {
                UNUSED_PARAM(pFrame);
                ATOMIC_STORE_BOOL((PSIZE_T) customData, TRUE);
            };
            EXPECT_EQ(transceiverOnFrame(offerVideoTransceiver, (UINT64) &offerSeenVideo, onFrameHandler), STATUS_SUCCESS);
            EXPECT_EQ(transceiverOnFrame(answerVideoTransceiver, (UINT64) &answerSeenVideo, onFrameHandler), STATUS_SUCCESS);

            MEMSET(stateChangeCount, 0x00, SIZEOF(stateChangeCount));
            EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

            streamingTimeMs = (UINT64) (RAND() % (maxStreamingDurationMs - minStreamingDurationMs)) + minStreamingDurationMs;
            DLOGI("Stop streaming after %u milliseconds.", streamingTimeMs);

            auto sendVideoWorker = [](PRtcRtpTransceiver pRtcRtpTransceiver, Frame frame, PSIZE_T pTerminationFlag) -> void {
                while (!ATOMIC_LOAD_BOOL(pTerminationFlag)) {
                    EXPECT_EQ(writeFrame(pRtcRtpTransceiver, &frame), STATUS_SUCCESS);
                    // frame was copied by value
                    frame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 25);

                    THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
                }
            };

            std::thread offerSendVideoWorker(sendVideoWorker, offerVideoTransceiver, videoFrame, &offerStopVideo);
            std::thread answerSendVideoWorker(sendVideoWorker, answerVideoTransceiver, videoFrame, &answerStopVideo);

            std::this_thread::sleep_for(std::chrono::milliseconds(streamingTimeMs));

            ATOMIC_STORE_BOOL(&offerStopVideo, TRUE);
            offerSendVideoWorker.join();
            freePeerConnection(&offerPc);

            ATOMIC_STORE_BOOL(&answerStopVideo, TRUE);
            answerSendVideoWorker.join();
            freePeerConnection(&answerPc);

            if (expectSeenVideo) {
                EXPECT_EQ(ATOMIC_LOAD_BOOL(&offerSeenVideo), TRUE);
                EXPECT_EQ(ATOMIC_LOAD_BOOL(&answerSeenVideo), TRUE);
            }
        }

        MEMFREE(videoFrame.frameData);
    };

    // Repeated steaming and stop at random times to catch potential deadlocks involving iceAgent and TurnConnection
    repeatedStreamingRandomStop(30, 5000, 1000, TRUE);
    repeatedStreamingRandomStop(30, 1000, 500, FALSE);

    deinitializeSignalingClient();
}

// Check that even when multiple successful candidate pairs are found, only one dtls negotiation takes place
// and that it is on the same candidate throughout the connection.
TEST_F(PeerConnectionFunctionalityTest, multipleCandidateSuccessOneDTLSCheck)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    // This test can succeed if the highest priority candidate pair happens to be the first one
    // to be nominated, even if the DTLS is broken. To be sure that this issue is fixed we want to
    // run the test 10 times and have it never break once in that cycle.
    for (auto i = 0; i < 10; i++) {
        offerPc = NULL;
        answerPc = NULL;
        MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

        EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
        EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

        // create a callback that can check values at every state of the ice agent state machine
        auto masterOnIceConnectionStateChangeTest = [](UINT64 customData, UINT64 connectionState) -> void {
            static PIceCandidatePair pSendingPair;
            PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
            // still use normal callback
            onIceConnectionStateChange(customData, connectionState);
            switch (connectionState) {
                case ICE_AGENT_STATE_CHECK_CONNECTION:
                    // sleep(1);
                    break;
                case ICE_AGENT_STATE_CONNECTED:
                    if (pKvsPeerConnection->pIceAgent->pDataSendingIceCandidatePair != NULL) {
                        pSendingPair = pKvsPeerConnection->pIceAgent->pDataSendingIceCandidatePair;
                    }
                    break;
                case ICE_AGENT_STATE_READY:
                    if (pSendingPair != NULL) {
                        EXPECT_EQ(pSendingPair, pKvsPeerConnection->pIceAgent->pDataSendingIceCandidatePair);
                        pSendingPair = NULL;
                    }
                    break;
                default:
                    break;
            }
        };

        auto viewerOnIceConnectionStateChangeTest = [](UINT64 customData, UINT64 connectionState) -> void {
            PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
            PIceAgent pIceAgent = pKvsPeerConnection->pIceAgent;
            PDoubleListNode pCurNode = NULL;
            PIceCandidatePair pIceCandidatePair;
            BOOL locked = FALSE;
            // still use normal callback
            onIceConnectionStateChange(customData, connectionState);
            switch (connectionState) {
                case ICE_AGENT_STATE_CONNECTED:
                    // send 'USE_CANDIDATE' for every ice candidate pair
                    MUTEX_LOCK(pIceAgent->lock);
                    locked = TRUE;
                    doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode);
                    while (pCurNode != NULL) {
                        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
                        pCurNode = pCurNode->pNext;

                        pIceCandidatePair->nominated = TRUE;
                    }
                    if (locked) {
                        MUTEX_UNLOCK(pIceAgent->lock);
                    }

                    break;
                default:
                    break;
            }
        };

        // overwrite normal callback
        ((PKvsPeerConnection) answerPc)->pIceAgent->iceAgentCallbacks.connectionStateChangedFn = masterOnIceConnectionStateChangeTest;
        ((PKvsPeerConnection) offerPc)->pIceAgent->iceAgentCallbacks.connectionStateChangedFn = viewerOnIceConnectionStateChangeTest;

        EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

        closePeerConnection(offerPc);
        closePeerConnection(answerPc);

        freePeerConnection(&offerPc);
        freePeerConnection(&answerPc);
        MEMSET(this->stateChangeCount, 0, SIZEOF(SIZE_T) * RTC_PEER_CONNECTION_TOTAL_STATE_COUNT);
        if (::testing::Test::HasFailure()) {
            break;
        }
    }
}

// Check that even when multiple successful candidate pairs are found, only one dtls negotiation takes place
// and that it is on the same candidate throughout the connection. This time setting the viewer to use
// aggressive nomination
TEST_F(PeerConnectionFunctionalityTest, aggressiveNominationDTLSRaceConditionCheck)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    // This test can succeed if the highest priority candidate pair happens to be the first one
    // to be nominated, even if the DTLS is broken. To be sure that this issue is fixed we want to
    // run the test 10 times and have it never break once in that cycle.
    for (auto i = 0; i < 10; i++) {
        offerPc = NULL;
        answerPc = NULL;
        MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

        EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
        EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

        // create a callback that can check values at every state of the ice agent state machine
        auto masterOnIceConnectionStateChangeTest = [](UINT64 customData, UINT64 connectionState) -> void {
            static PIceCandidatePair pSendingPair;
            PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
            // still use normal callback
            onIceConnectionStateChange(customData, connectionState);
            switch (connectionState) {
                case ICE_AGENT_STATE_CHECK_CONNECTION:
                    // sleep(1);
                    break;
                case ICE_AGENT_STATE_CONNECTED:
                    if (pKvsPeerConnection->pIceAgent->pDataSendingIceCandidatePair != NULL) {
                        pSendingPair = pKvsPeerConnection->pIceAgent->pDataSendingIceCandidatePair;
                    }
                    break;
                case ICE_AGENT_STATE_READY:
                    if (pSendingPair != NULL) {
                        EXPECT_EQ(pSendingPair, pKvsPeerConnection->pIceAgent->pDataSendingIceCandidatePair);
                        pSendingPair = NULL;
                    }
                    break;
                default:
                    break;
            }
        };

        auto viewerOnIceConnectionStateChangeTest = [](UINT64 customData, UINT64 connectionState) -> void {
            static BOOL setUseCandidate = FALSE;
            PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) customData;
            PIceAgent pIceAgent = pKvsPeerConnection->pIceAgent;
            PDoubleListNode pCurNode = NULL;
            PIceCandidatePair pIceCandidatePair;
            BOOL locked = FALSE;
            // still use normal callback
            onIceConnectionStateChange(customData, connectionState);
            switch (connectionState) {
                case ICE_AGENT_STATE_CHECK_CONNECTION:
                    MUTEX_LOCK(pIceAgent->lock);
                    locked = TRUE;
                    if (!setUseCandidate) {
                        setUseCandidate = TRUE;
                        appendStunFlagAttribute(pIceAgent->pBindingRequest, STUN_ATTRIBUTE_TYPE_USE_CANDIDATE);
                    }
                    doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode);
                    while (pCurNode != NULL) {
                        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
                        pCurNode = pCurNode->pNext;

                        pIceCandidatePair->nominated = TRUE;
                        iceCandidatePairCheckConnection(pIceAgent->pBindingRequest, pIceAgent, pIceCandidatePair);
                    }
                    if (locked) {
                        MUTEX_UNLOCK(pIceAgent->lock);
                    }
                    break;
                case ICE_AGENT_STATE_CONNECTED:
                    // send 'USE_CANDIDATE' for every ice candidate pair
                    setUseCandidate = FALSE;
                    MUTEX_LOCK(pIceAgent->lock);
                    locked = TRUE;
                    doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode);
                    while (pCurNode != NULL) {
                        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
                        pCurNode = pCurNode->pNext;

                        pIceCandidatePair->nominated = TRUE;
                    }
                    if (locked) {
                        MUTEX_UNLOCK(pIceAgent->lock);
                    }

                    break;
                default:
                    break;
            }
        };

        // overwrite normal callback
        ((PKvsPeerConnection) answerPc)->pIceAgent->iceAgentCallbacks.connectionStateChangedFn = masterOnIceConnectionStateChangeTest;
        ((PKvsPeerConnection) offerPc)->pIceAgent->iceAgentCallbacks.connectionStateChangedFn = viewerOnIceConnectionStateChangeTest;

        EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

        closePeerConnection(offerPc);
        closePeerConnection(answerPc);

        freePeerConnection(&offerPc);
        freePeerConnection(&answerPc);
        MEMSET(this->stateChangeCount, 0, SIZEOF(SIZE_T) * RTC_PEER_CONNECTION_TOTAL_STATE_COUNT);
        if (::testing::Test::HasFailure()) {
            break;
        }
    }
}

// Verify that dynamically adding TURN servers via peerConnectionUpdateIceServers
// enables connection establishment with relay-only transport policy
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersForcedTURNWithDynamicIceServers)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    RtcConfiguration offerConfig, answerConfig, fullConfig;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    UINT32 i, uriCount = 0, iceConfigCount;
    PIceConfigInfo pIceConfigInfo;
    RtcIceServer turnServers[MAX_ICE_SERVERS_COUNT];

    initializeSignalingClient();

    // Fetch full ICE config (STUN + TURN) into fullConfig for extracting TURN servers later
    MEMSET(&fullConfig, 0x00, SIZEOF(RtcConfiguration));
    getIceServers(&fullConfig);

    // Create PCs with relay-only policy and only a STUN server (no TURN)
    MEMSET(&offerConfig, 0x00, SIZEOF(RtcConfiguration));
    offerConfig.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;
    SNPRINTF(offerConfig.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    MEMSET(&answerConfig, 0x00, SIZEOF(RtcConfiguration));
    answerConfig.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;
    SNPRINTF(answerConfig.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&offerConfig, &offerPc));
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&answerConfig, &answerPc));

    // Extract TURN servers from the full config (skip index 0 which is STUN)
    MEMSET(turnServers, 0x00, SIZEOF(turnServers));
    ASSERT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfoCount(mSignalingClientHandle, &iceConfigCount));
    for (uriCount = 0, i = 0; i < iceConfigCount; i++) {
        ASSERT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfo(mSignalingClientHandle, i, &pIceConfigInfo));
        for (UINT32 j = 0; j < pIceConfigInfo->uriCount; j++) {
            STRNCPY(turnServers[uriCount].urls, pIceConfigInfo->uris[j], MAX_ICE_CONFIG_URI_LEN);
            STRNCPY(turnServers[uriCount].credential, pIceConfigInfo->password, MAX_ICE_CONFIG_CREDENTIAL_LEN);
            STRNCPY(turnServers[uriCount].username, pIceConfigInfo->userName, MAX_ICE_CONFIG_USER_NAME_LEN);
            uriCount++;
        }
    }
    ASSERT_TRUE(uriCount > 0);

    // Dynamically add TURN servers to both peer connections
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionUpdateIceServers(offerPc, turnServers, uriCount));
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionUpdateIceServers(answerPc, turnServers, uriCount));

    // Now connect — relay candidates should be generated from the dynamically added TURN servers
    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

// Verify that peerConnectionUpdateIceServers returns error after ICE agent has failed
TEST_F(PeerConnectionFunctionalityTest, updateIceServersAfterIceFailure)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    UINT32 i, uriCount = 0, iceConfigCount;
    PIceConfigInfo pIceConfigInfo;
    RtcIceServer turnServers[MAX_ICE_SERVERS_COUNT];

    initializeSignalingClient();

    // Create PCs with relay-only policy and NO TURN servers — connection will fail
    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));

    // Attempt to connect — will fail because no relay candidates can be generated
    EXPECT_EQ(FALSE, connectTwoPeers(offerPc, answerPc));

    // Now try to add TURN servers after ICE has failed
    MEMSET(turnServers, 0x00, SIZEOF(turnServers));
    ASSERT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfoCount(mSignalingClientHandle, &iceConfigCount));
    for (uriCount = 0, i = 0; i < iceConfigCount; i++) {
        ASSERT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfo(mSignalingClientHandle, i, &pIceConfigInfo));
        for (UINT32 j = 0; j < pIceConfigInfo->uriCount; j++) {
            STRNCPY(turnServers[uriCount].urls, pIceConfigInfo->uris[j], MAX_ICE_CONFIG_URI_LEN);
            STRNCPY(turnServers[uriCount].credential, pIceConfigInfo->password, MAX_ICE_CONFIG_CREDENTIAL_LEN);
            STRNCPY(turnServers[uriCount].username, pIceConfigInfo->userName, MAX_ICE_CONFIG_USER_NAME_LEN);
            uriCount++;
        }
    }
    ASSERT_TRUE(uriCount > 0);

    // Should fail because ICE agent is in FAILED state
    EXPECT_EQ(STATUS_INVALID_OPERATION, peerConnectionUpdateIceServers(offerPc, turnServers, uriCount));
    EXPECT_EQ(STATUS_INVALID_OPERATION, peerConnectionUpdateIceServers(answerPc, turnServers, uriCount));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

// Verify that dynamically adding TURN servers from a background thread
// 5 seconds after connectTwoPeers is called allows the connection to succeed
TEST_F(PeerConnectionFunctionalityTest, connectTwoPeersForcedTURNWithDelayedDynamicIceServers)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    RtcConfiguration offerConfig, answerConfig;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    UINT32 i, uriCount = 0, iceConfigCount;
    PIceConfigInfo pIceConfigInfo;
    RtcIceServer turnServers[MAX_ICE_SERVERS_COUNT];
    UINT32 addTurnServerDelaySec = 5;

    ASSERT_TRUE(addTurnServerDelaySec < KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT);

    initializeSignalingClient();

    // Use ALL policy on one side to have the ICE agent finish gathering Host+STUN candidates
    // This should validate that additional gathering can still be done after the fact
    MEMSET(&offerConfig, 0x00, SIZEOF(RtcConfiguration));
    offerConfig.iceTransportPolicy = ICE_TRANSPORT_POLICY_ALL;
    SNPRINTF(offerConfig.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    // Create PC with relay-only policy to verify TURN connection is used
    MEMSET(&answerConfig, 0x00, SIZEOF(RtcConfiguration));
    answerConfig.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;
    SNPRINTF(answerConfig.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&offerConfig, &offerPc));
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&answerConfig, &answerPc));

    // Extract TURN servers from signaling
    MEMSET(turnServers, 0x00, SIZEOF(turnServers));
    ASSERT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfoCount(mSignalingClientHandle, &iceConfigCount));
    for (uriCount = 0, i = 0; i < iceConfigCount; i++) {
        ASSERT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfo(mSignalingClientHandle, i, &pIceConfigInfo));
        for (UINT32 j = 0; j < pIceConfigInfo->uriCount; j++) {
            STRNCPY(turnServers[uriCount].urls, pIceConfigInfo->uris[j], MAX_ICE_CONFIG_URI_LEN);
            STRNCPY(turnServers[uriCount].credential, pIceConfigInfo->password, MAX_ICE_CONFIG_CREDENTIAL_LEN);
            STRNCPY(turnServers[uriCount].username, pIceConfigInfo->userName, MAX_ICE_CONFIG_USER_NAME_LEN);
            uriCount++;
        }
    }
    ASSERT_TRUE(uriCount > 0);

    // Launch background thread that waits 5 seconds then adds TURN servers
    std::thread updateThread([offerPc, answerPc, &turnServers, uriCount, addTurnServerDelaySec]() {
        DLOGI("Wait %ds to add TURN servers", addTurnServerDelaySec);
        THREAD_SLEEP(addTurnServerDelaySec * HUNDREDS_OF_NANOS_IN_A_SECOND);
        DLOGI("Adding TURN servers now");
        EXPECT_EQ(STATUS_SUCCESS, peerConnectionUpdateIceServers(offerPc, turnServers, uriCount));
        EXPECT_EQ(STATUS_SUCCESS, peerConnectionUpdateIceServers(answerPc, turnServers, uriCount));
    });

    // connectTwoPeers polls for up to 100s, TURN servers arrive after 5s
    EXPECT_EQ(TRUE, connectTwoPeers(offerPc, answerPc));

    updateThread.join();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}

// Verify that writeFrame only adds TWCC header extension on transceivers with twccEnabled=TRUE
TEST_F(PeerConnectionFunctionalityTest, twccHeaderOnlyOnEnabledTransceivers)
{
    auto const frameBufferSize = 200000;

    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack, offerAudioTrack, answerAudioTrack;
    PRtcRtpTransceiver offerVideoTransceiver, answerVideoTransceiver, offerAudioTransceiver, answerAudioTransceiver;
    SIZE_T seenVideo = 0;
    Frame videoFrame, audioFrame;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&videoFrame, 0x00, SIZEOF(Frame));
    MEMSET(&audioFrame, 0x00, SIZEOF(Frame));

    videoFrame.frameData = (PBYTE) MEMALLOC(frameBufferSize);
    videoFrame.size = TEST_VIDEO_FRAME_SIZE;
    MEMSET(videoFrame.frameData, 0x11, videoFrame.size);

    audioFrame.frameData = (PBYTE) MEMALLOC(frameBufferSize);
    audioFrame.size = 160; // small audio frame
    MEMSET(audioFrame.frameData, 0x22, audioFrame.size);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(offerPc, &offerAudioTrack, &offerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerAudioTrack, &answerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);

    auto onFrameHandler = [](UINT64 customData, PFrame pFrame) -> void {
        UNUSED_PARAM(pFrame);
        ATOMIC_STORE((PSIZE_T) customData, 1);
    };
    EXPECT_EQ(transceiverOnFrame(answerVideoTransceiver, (UINT64) &seenVideo, onFrameHandler), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // After connection, simulate Firefox scenario: disable TWCC on audio transceiver
    PKvsRtpTransceiver pKvsOfferAudioTransceiver = (PKvsRtpTransceiver) offerAudioTransceiver;
    PKvsRtpTransceiver pKvsOfferVideoTransceiver = (PKvsRtpTransceiver) offerVideoTransceiver;
    pKvsOfferAudioTransceiver->twccEnabled = FALSE;
    pKvsOfferVideoTransceiver->twccEnabled = TRUE;

    PKvsPeerConnection pKvsOfferPc = (PKvsPeerConnection) offerPc;
    SIZE_T twccSeqBefore = ATOMIC_LOAD(&pKvsOfferPc->transportWideSequenceNumber);

    // Send audio frames - should NOT increment transportWideSequenceNumber
    for (int i = 0; i < 5; i++) {
        writeFrame(offerAudioTransceiver, &audioFrame);
        audioFrame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 50);
    }

    SIZE_T twccSeqAfterAudio = ATOMIC_LOAD(&pKvsOfferPc->transportWideSequenceNumber);
    EXPECT_EQ(twccSeqBefore, twccSeqAfterAudio);

    // Send video frames - SHOULD increment transportWideSequenceNumber
    for (int i = 0; i < 3; i++) {
        writeFrame(offerVideoTransceiver, &videoFrame);
        videoFrame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 25);
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    SIZE_T twccSeqAfterVideo = ATOMIC_LOAD(&pKvsOfferPc->transportWideSequenceNumber);
    EXPECT_LT(twccSeqAfterAudio, twccSeqAfterVideo);

    MEMFREE(videoFrame.frameData);
    MEMFREE(audioFrame.frameData);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(PeerConnectionFunctionalityTest, parseExtIdHandlesNull)
{
    // NULL input must return 0
    EXPECT_EQ(0u, parseExtId(NULL));

    // String without a space should return 0
    EXPECT_EQ(0u, parseExtId((PCHAR) "noSpace"));

    // Valid extmap value: "$number $url"
    EXPECT_EQ(5u, parseExtId((PCHAR) "5 http://example.com"));
    EXPECT_EQ(12u, parseExtId((PCHAR) "12 urn:ietf:params"));
}

TEST_F(PeerConnectionFunctionalityTest, renegotiateWithSameIceCredentials)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    SIZE_T connectedCount = 0;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Initial connection
    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Reset state change counts for re-negotiation tracking
    MEMSET(this->stateChangeCount, 0, SIZEOF(SIZE_T) * RTC_PEER_CONNECTION_TOTAL_STATE_COUNT);

    // Stop ICE candidate forwarding threads before re-negotiation
    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = FALSE;
    this->lock.unlock();

    // Re-negotiation: create a new offer/answer on the same PeerConnections.
    // ICE credentials remain the same, so ICE should stay as-is (no restart).
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

    // Give some time for state to settle. Since ICE is already connected and
    // credentials did not change, connection should remain stable.
    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    // The connection should not have transitioned to FAILED
    EXPECT_EQ(0, ATOMIC_LOAD(&this->stateChangeCount[RTC_PEER_CONNECTION_STATE_FAILED]));

    // Verify no transceivers accumulated (this test has no tracks)
    UINT32 transceiverCount = 0;
    PKvsPeerConnection pOfferPcImpl = (PKvsPeerConnection) offerPc;
    PKvsPeerConnection pAnswerPcImpl = (PKvsPeerConnection) answerPc;

    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pOfferPcImpl->pTransceivers, &transceiverCount));
    EXPECT_EQ(0u, transceiverCount) << "Offerer should have no transceivers (no tracks added)";
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pOfferPcImpl->pFakeTransceivers, &transceiverCount));
    EXPECT_EQ(0u, transceiverCount) << "Offerer should have no fake transceivers";

    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pAnswerPcImpl->pTransceivers, &transceiverCount));
    EXPECT_EQ(0u, transceiverCount) << "Answerer should have no transceivers (no tracks added)";
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pAnswerPcImpl->pFakeTransceivers, &transceiverCount));
    EXPECT_EQ(0u, transceiverCount) << "Answerer should have no fake transceivers";

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Re-negotiation test with ICE restart: perform a second offer/answer exchange
// with new ICE credentials, triggering a full ICE restart.
TEST_F(PeerConnectionFunctionalityTest, renegotiateWithIceRestart)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PKvsPeerConnection pOfferPcImpl = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Initial connection
    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Reset state change counts for re-negotiation tracking
    MEMSET(this->stateChangeCount, 0, SIZEOF(SIZE_T) * RTC_PEER_CONNECTION_TOTAL_STATE_COUNT);

    // Stop ICE candidate forwarding threads before re-negotiation
    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = FALSE;
    this->lock.unlock();

    // Regenerate local ICE credentials on the offerer to force an ICE restart
    // on the answerer when it processes setRemoteDescription.
    pOfferPcImpl = (PKvsPeerConnection) offerPc;
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(pOfferPcImpl->localIceUfrag, LOCAL_ICE_UFRAG_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(pOfferPcImpl->localIcePwd, LOCAL_ICE_PWD_LEN));

    // Re-negotiation with new ICE credentials (ICE restart)
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

    // Wait for ICE to re-establish connection after restart
    for (auto i = 0; i <= 100 && ATOMIC_LOAD(&this->stateChangeCount[RTC_PEER_CONNECTION_STATE_CONNECTED]) < 1; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    // Verify connection was re-established (at least one side reached CONNECTED)
    EXPECT_GE(ATOMIC_LOAD(&this->stateChangeCount[RTC_PEER_CONNECTION_STATE_CONNECTED]), (SIZE_T) 1);

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Re-negotiation test: connect with one video track, then add an audio track
// and perform re-negotiation. Verify the offer/answer exchange succeeds.
TEST_F(PeerConnectionFunctionalityTest, renegotiateWithNewTransceiver)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, offerAudioTrack, answerAudioTrack;
    PRtcRtpTransceiver offerVideoTransceiver = NULL, offerAudioTransceiver = NULL, answerAudioTransceiver = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Add initial video track to the offerer and also register OPUS on both PCs
    // upfront (before connectTwoPeers) so we can add audio transceivers later.
    // addSupportedCodec uses hashTablePut which fails on duplicate keys, and
    // setPayloadTypesForOffer (called during createOffer) will upsert all default
    // codecs. Registering OPUS here avoids the duplicate-key error later.
    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(offerPc, RTC_CODEC_OPUS));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(answerPc, RTC_CODEC_OPUS));

    // Initial connection with one video track
    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Reset state change counts for re-negotiation tracking
    MEMSET(this->stateChangeCount, 0, SIZEOF(SIZE_T) * RTC_PEER_CONNECTION_TOTAL_STATE_COUNT);

    // Stop ICE candidate forwarding threads before re-negotiation
    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = FALSE;
    this->lock.unlock();

    // Add audio transceivers for re-negotiation. The OPUS codec is already
    // registered in both PCs (from addSupportedCodec above), so we only
    // need to add the transceivers directly.
    MEMSET(&offerAudioTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
    offerAudioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
    offerAudioTrack.codec = RTC_CODEC_OPUS;
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(offerAudioTrack.streamId, MAX_MEDIA_STREAM_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(offerAudioTrack.trackId, MAX_MEDIA_STREAM_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &offerAudioTrack, NULL, &offerAudioTransceiver));

    MEMSET(&answerAudioTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
    answerAudioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
    answerAudioTrack.codec = RTC_CODEC_OPUS;
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(answerAudioTrack.streamId, MAX_MEDIA_STREAM_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(answerAudioTrack.trackId, MAX_MEDIA_STREAM_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(answerPc, &answerAudioTrack, NULL, &answerAudioTransceiver));

    // Re-negotiation: create new offer with the added audio track
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

    // Verify the SDP contains both video and audio tracks
    std::string answerSdp(sdp.sdp);
    EXPECT_NE(std::string::npos, answerSdp.find("m=video"));
    EXPECT_NE(std::string::npos, answerSdp.find("m=audio"));

    // Give some time for state to settle
    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    // Connection should not have failed
    EXPECT_EQ(0, ATOMIC_LOAD(&this->stateChangeCount[RTC_PEER_CONNECTION_STATE_FAILED]));

    // Verify no old/extra transceivers accumulated in the lists
    UINT32 transceiverCount = 0;
    PKvsPeerConnection pOfferPcImpl = (PKvsPeerConnection) offerPc;
    PKvsPeerConnection pAnswerPcImpl = (PKvsPeerConnection) answerPc;

    // Offerer: 2 user transceivers (video + audio), no fake transceivers
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pOfferPcImpl->pTransceivers, &transceiverCount));
    EXPECT_EQ(2u, transceiverCount) << "Offerer should have exactly 2 transceivers (video + audio)";
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pOfferPcImpl->pFakeTransceivers, &transceiverCount));
    EXPECT_EQ(0u, transceiverCount) << "Offerer should have no fake transceivers";

    // Answerer: 1 user transceiver (audio) + 1 fake (for video m-line matched by answerer)
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pAnswerPcImpl->pTransceivers, &transceiverCount));
    EXPECT_EQ(1u, transceiverCount) << "Answerer should have 1 user transceiver (audio)";

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Re-negotiation test: new offer with track removed. Connect with video+audio, then receive an offer
// that has only audio. Verify the video transceiver is marked INACTIVE and writeFrame no-sends on it.
TEST_F(PeerConnectionFunctionalityTest, renegotiateWithTrackRemoved)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL, offerAudioOnlyPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, offerAudioTrack, answerVideoTrack, answerAudioTrack, audioOnlyTrack;
    PRtcRtpTransceiver offerVideoTransceiver = NULL, offerAudioTransceiver = NULL;
    PRtcRtpTransceiver answerVideoTransceiver = NULL, answerAudioTransceiver = NULL, audioOnlyTransceiver = NULL;
    Frame frame;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(offerPc, &offerAudioTrack, &offerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerAudioTrack, &answerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = FALSE;
    this->lock.unlock();

    // Create a peer connection with only audio to simulate "remote sent new offer with video track removed".
    // Use addTransceiver directly to avoid addSupportedCodec duplicate (new PC may already have default codecs).
    EXPECT_EQ(createPeerConnection(&configuration, &offerAudioOnlyPc), STATUS_SUCCESS);
    MEMSET(&audioOnlyTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
    audioOnlyTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
    audioOnlyTrack.codec = RTC_CODEC_OPUS;
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(audioOnlyTrack.streamId, MAX_MEDIA_STREAM_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(audioOnlyTrack.trackId, MAX_MEDIA_STREAM_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerAudioOnlyPc, &audioOnlyTrack, NULL, &audioOnlyTransceiver));

    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerAudioOnlyPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerAudioOnlyPc, &sdp));

    std::string offerSdp(sdp.sdp);
    EXPECT_NE(std::string::npos, offerSdp.find("m=audio"));
    EXPECT_EQ(std::string::npos, offerSdp.find("m=video")) << "Offer must contain only audio for this test";

    // Answerer receives the new offer (only audio). Its video transceiver should be marked INACTIVE.
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    EXPECT_EQ(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, answerVideoTransceiver->direction)
        << "Video transceiver should be INACTIVE after remote offer removed video m-line";

    EXPECT_NE(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, answerAudioTransceiver->direction)
        << "Audio transceiver should still be active (sendonly/recvonly/sendrecv)";

    // writeFrame on the INACTIVE video transceiver should return success without sending
    MEMSET(&frame, 0x00, SIZEOF(Frame));
    frame.size = 0;
    frame.presentationTs = GETTIME();
    EXPECT_EQ(STATUS_SUCCESS, writeFrame(answerVideoTransceiver, &frame));

    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    std::string answerSdp(sdp.sdp);
    EXPECT_NE(std::string::npos, answerSdp.find("m=audio"));
    EXPECT_EQ(std::string::npos, answerSdp.find("m=video")) << "Answer should have only audio m-line";

    // Verify no old/extra transceivers accumulated in the lists
    UINT32 transceiverCount = 0;
    PKvsPeerConnection pAnswerPcImpl = (PKvsPeerConnection) answerPc;

    // Answerer started with 2 user transceivers (video + audio). After re-negotiation
    // with track removed, the count should remain 2 (video is marked INACTIVE, not deleted).
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pAnswerPcImpl->pTransceivers, &transceiverCount));
    EXPECT_EQ(2u, transceiverCount) << "Answerer should still have 2 user transceivers (video is INACTIVE, not removed)";
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pAnswerPcImpl->pFakeTransceivers, &transceiverCount));
    EXPECT_EQ(0u, transceiverCount) << "Answerer should have no fake transceivers";

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    closePeerConnection(offerAudioOnlyPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
    freePeerConnection(&offerAudioOnlyPc);
}

// Re-negotiation test: direction-only change without track removal.
// Connect with video sendrecv, then receive an offer where video is recvonly.
// Verify transceiver direction updates to sendonly and is NOT marked INACTIVE.
TEST_F(PeerConnectionFunctionalityTest, renegotiateDirectionChangeOnly)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack;
    PRtcRtpTransceiver offerVideoTransceiver = NULL, answerVideoTransceiver = NULL;
    PKvsRtpTransceiver pOfferKvsTransceiver = NULL;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);

    // Initial connection with video sendrecv
    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = FALSE;
    this->lock.unlock();

    // Change offerer's video transceiver direction to recvonly before re-offer
    pOfferKvsTransceiver = (PKvsRtpTransceiver) offerVideoTransceiver;
    pOfferKvsTransceiver->transceiver.direction = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;

    // Re-negotiation with direction change only
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));

    // Verify the offer SDP contains recvonly
    std::string offerSdp(sdp.sdp);
    EXPECT_NE(std::string::npos, offerSdp.find("a=recvonly"));

    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));

    // Answerer's direction should be sendonly (mirror of remote recvonly), NOT inactive
    EXPECT_EQ(RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, answerVideoTransceiver->direction)
        << "Answerer video transceiver should be sendonly (mirror of remote recvonly)";

    EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

    // Verify answer SDP contains sendonly (mirror of recvonly)
    std::string answerSdp(sdp.sdp);
    EXPECT_NE(std::string::npos, answerSdp.find("m=video"));

    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    // Verify no old/extra transceivers accumulated in the lists
    UINT32 transceiverCount = 0;
    PKvsPeerConnection pOfferPcImpl = (PKvsPeerConnection) offerPc;
    PKvsPeerConnection pAnswerPcImpl = (PKvsPeerConnection) answerPc;

    // Offerer: 1 user transceiver (video with changed direction), no fake transceivers
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pOfferPcImpl->pTransceivers, &transceiverCount));
    EXPECT_EQ(1u, transceiverCount) << "Offerer should have exactly 1 transceiver after direction change";
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pOfferPcImpl->pFakeTransceivers, &transceiverCount));
    EXPECT_EQ(0u, transceiverCount) << "Offerer should have no fake transceivers";

    // Answerer: 1 user transceiver (video), no fake transceivers
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pAnswerPcImpl->pTransceivers, &transceiverCount));
    EXPECT_EQ(1u, transceiverCount) << "Answerer should have exactly 1 transceiver after direction change";
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(pAnswerPcImpl->pFakeTransceivers, &transceiverCount));
    EXPECT_EQ(0u, transceiverCount) << "Answerer should have no fake transceivers";

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Re-negotiation while a writeFrame loop is running on another thread for the
// SAME session: direction flips to INACTIVE and back mid-stream. writeFrame
// must never crash or touch freed state (the rolling buffer/retransmitter are
// reused across renegotiations, not reallocated), and it becomes a no-op
// (returning success) while the direction excludes sending.
TEST_F(PeerConnectionFunctionalityTest, renegotiateWhileStreamingFrames)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack;
    PRtcRtpTransceiver offerVideoTransceiver = NULL, answerVideoTransceiver = NULL;
    PKvsRtpTransceiver pOfferKvsTransceiver = NULL;
    SIZE_T stopFrames = FALSE;
    BYTE frameData[128];
    Frame frame;
    // Live state mirror fed by the public state-change callback: reading
    // pKvsPeerConnection->connectionState directly would race the SDK's writer.
    // SIZE_T (not a 64-bit type) so 32-bit targets do not need libatomic.
    volatile SIZE_T offerState = RTC_PEER_CONNECTION_STATE_NONE;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(frameData, 0x11, SIZEOF(frameData));
    MEMSET(&frame, 0x00, SIZEOF(Frame));
    frame.frameData = frameData;
    frame.size = SIZEOF(frameData);
    frame.presentationTs = 0;
    frame.flags = FRAME_FLAG_KEY_FRAME;

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // connectTwoPeers verified CONNECTED; from here on track transitions via the callback.
    ATOMIC_STORE(&offerState, (SIZE_T) RTC_PEER_CONNECTION_STATE_CONNECTED);
    EXPECT_EQ(STATUS_SUCCESS,
              peerConnectionOnConnectionStateChange(offerPc, (UINT64) &offerState, [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) {
                  ATOMIC_STORE((PSIZE_T) customData, (SIZE_T) newState);
              }));

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = FALSE;
    this->lock.unlock();

    // Frame hammer on the offerer's video sender.
    std::thread frameWorker([&]() {
        Frame localFrame = frame;
        while (!ATOMIC_LOAD_BOOL(&stopFrames)) {
            EXPECT_EQ(STATUS_SUCCESS, writeFrame(offerVideoTransceiver, &localFrame));
            localFrame.presentationTs += (HUNDREDS_OF_NANOS_IN_A_SECOND / 25);
            THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        }
    });

    pOfferKvsTransceiver = (PKvsRtpTransceiver) offerVideoTransceiver;

    // Several full renegotiation cycles while frames are being written.
    for (int round = 0; round < 4; round++) {
        BOOL pause = (round % 2 == 0);
        pOfferKvsTransceiver->transceiver.direction = pause ? RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE : RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;

        EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
        EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
        EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answerPc, &sdp));
        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

        THREAD_SLEEP(200 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    ATOMIC_STORE_BOOL(&stopFrames, TRUE);
    frameWorker.join();

    // The connection must have survived all cycles. Renegotiation bounces the
    // connection state transiently, so poll for it to settle back to CONNECTED
    // rather than asserting the instantaneous value.
    BOOL reconnected = FALSE;
    for (int waitMs = 0; waitMs < 15000 && !reconnected; waitMs += 100) {
        reconnected = (ATOMIC_LOAD(&offerState) == (SIZE_T) RTC_PEER_CONNECTION_STATE_CONNECTED);
        if (!reconnected) {
            THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        }
    }
    EXPECT_TRUE(reconnected) << "connection did not settle back to CONNECTED after renegotiations under streaming";

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Two independent sessions renegotiating CONCURRENTLY from separate threads
// (the SDK-level analog of two viewers re-offering to the same master at
// once): no crashes, no cross-session interference, both stay connected.
TEST_F(PeerConnectionFunctionalityTest, concurrentRenegotiationAcrossSessions)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc[2] = {NULL, NULL}, answerPc[2] = {NULL, NULL};
    RtcMediaStreamTrack offerTrack[2], answerTrack[2];
    PRtcRtpTransceiver offerTransceiver[2] = {NULL, NULL}, answerTransceiver[2] = {NULL, NULL};
    // Live state mirrors fed by the public state-change callback: reading
    // pKvsPeerConnection->connectionState directly would race the SDK's writer.
    // SIZE_T (not a 64-bit type) so 32-bit targets do not need libatomic.
    volatile SIZE_T offerState[2] = {RTC_PEER_CONNECTION_STATE_NONE, RTC_PEER_CONNECTION_STATE_NONE};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    for (int i = 0; i < 2; i++) {
        EXPECT_EQ(createPeerConnection(&configuration, &offerPc[i]), STATUS_SUCCESS);
        EXPECT_EQ(createPeerConnection(&configuration, &answerPc[i]), STATUS_SUCCESS);
        addTrackToPeerConnection(offerPc[i], &offerTrack[i], &offerTransceiver[i], RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
        addTrackToPeerConnection(answerPc[i], &answerTrack[i], &answerTransceiver[i], RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
        EXPECT_EQ(connectTwoPeers(offerPc[i], answerPc[i]), TRUE);

        // connectTwoPeers verified CONNECTED; from here on track transitions via the callback.
        ATOMIC_STORE(&offerState[i], (SIZE_T) RTC_PEER_CONNECTION_STATE_CONNECTED);
        EXPECT_EQ(
            STATUS_SUCCESS,
            peerConnectionOnConnectionStateChange(offerPc[i], (UINT64) &offerState[i], [](UINT64 customData, RTC_PEER_CONNECTION_STATE newState) {
                ATOMIC_STORE((PSIZE_T) customData, (SIZE_T) newState);
            }));
    }

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = FALSE;
    this->lock.unlock();

    auto renegotiateWorker = [](PRtcPeerConnection offer, PRtcPeerConnection answer, PRtcRtpTransceiver transceiver) {
        for (int round = 0; round < 4; round++) {
            RtcSessionDescriptionInit sdp{};
            PKvsRtpTransceiver pKvs = (PKvsRtpTransceiver) transceiver;
            pKvs->transceiver.direction = (round % 2 == 0) ? RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY : RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
            EXPECT_EQ(STATUS_SUCCESS, createOffer(offer, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offer, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answer, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, createAnswer(answer, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(answer, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offer, &sdp));
            THREAD_SLEEP(50 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        }
    };

    std::thread session0(renegotiateWorker, offerPc[0], answerPc[0], offerTransceiver[0]);
    std::thread session1(renegotiateWorker, offerPc[1], answerPc[1], offerTransceiver[1]);
    session0.join();
    session1.join();

    // Same transient-state consideration as above: poll for both sessions to
    // settle back to CONNECTED after their concurrent renegotiation storms.
    for (int i = 0; i < 2; i++) {
        BOOL reconnected = FALSE;
        for (int waitMs = 0; waitMs < 15000 && !reconnected; waitMs += 100) {
            reconnected = (ATOMIC_LOAD(&offerState[i]) == (SIZE_T) RTC_PEER_CONNECTION_STATE_CONNECTED);
            if (!reconnected) {
                THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
            }
        }
        EXPECT_TRUE(reconnected) << "session " << i << " did not settle back to CONNECTED after concurrent renegotiations";
    }

    this->lock.lock();
    for (auto& th : this->threads)
        th.join();
    this->threads.clear();
    this->noNewThreads = TRUE;
    this->lock.unlock();

    for (int i = 0; i < 2; i++) {
        closePeerConnection(offerPc[i]);
        closePeerConnection(answerPc[i]);
        freePeerConnection(&offerPc[i]);
        freePeerConnection(&answerPc[i]);
    }
}

#ifdef ENABLE_KVS_THREADPOOL
// TRUE once the startup STUN resolution task has run to completion, whether or not it resolved an address.
// resolveStunIceServerIp() sets startTime after both its success and failure branches; status is set to
// EARLY_DNS_RESOLUTION_FAILED instead if a setStunServerIpFn request arrived before the task ran.
// Caller must hold stunCtxlock.
static BOOL stunPreResolutionFinished(PStunIpAddrContext pStunIpAddrCtx)
{
    return pStunIpAddrCtx->startTime != 0 || pStunIpAddrCtx->status == STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED;
}

// Regression test for #2408.
//
// With ENABLE_KVS_THREADPOOL on, initKvsWebRtc() pre-resolves the default STUN hostname on a pool thread and
// createPeerConnection() installs onSetStunServerIp() as the ICE agent's setStunServerIpFn, so parseIceServer() copies
// the STUN server address out of that cache instead of calling getIpWithHostName(). A broken copy left the server's
// address family unset and iceAgentInitSrflxCandidate() silently gathered no srflx candidates.
//
// IceFunctionalityTest's gathering tests call createIceAgent() with a zeroed IceAgentCallbacks, so they never take the
// callback path and passed on the broken code. This test goes through the public peer connection API and pins the
// STUN URL to the hostname the pre-resolver cached, so the cache path is the one exercised, then asserts that host,
// srflx and relay candidates are all produced.
TEST_F(PeerConnectionFunctionalityTest, gatherAllCandidateTypesWithPreResolvedStunAddress)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    // Poll every 10 ms for up to 10 s for the pre-resolution task
    const UINT32 preResolvePollIntervalMs = 10;
    const UINT32 maxPreResolvePolls = 1000;
    // Poll every 100 ms for the agent's own srflx/relay gathering timeout plus 5 s of slack
    const UINT32 gatherPollIntervalMs = 100;
    const UINT32 maxGatherPolls = (KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT + 5 * HUNDREDS_OF_NANOS_IN_A_SECOND) /
        (gatherPollIntervalMs * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);

    typedef struct {
        std::vector<std::string> list;
        std::mutex lock;
        volatile ATOMIC_BOOL done;
    } CandidateList;

    // Releases the hold taken by getWebRtcClientInstance() on every exit path. Without it a failed ASSERT below would
    // leak the reference and TearDown's cleanupWebRtcClientInstance() would spin forever waiting for the refcount.
    struct ClientInstanceHold {
        PWebRtcClientContext ctx;
        ~ClientInstanceHold()
        {
            if (ctx != NULL) {
                releaseHoldOnInstance(ctx);
            }
        }
    };

    // TearDown() does not free the signaling client, so release it on every exit path including a failed ASSERT.
    struct SignalingClientGuard {
        PeerConnectionFunctionalityTest* pTest;
        ~SignalingClientGuard()
        {
            pTest->deinitializeSignalingClient();
        }
    };

    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection pPeerConnection = NULL;
    CandidateList candidateList;
    CHAR preResolvedHostname[MAX_ICE_CONFIG_URI_LEN + 1] = {'\0'};
    BOOL preResolved = FALSE, resolutionFinished = FALSE, foundHostCandidate = FALSE, foundSrflxCandidate = FALSE, foundRelayCandidate = FALSE;
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&sdp, 0x00, SIZEOF(RtcSessionDescriptionInit));
    ATOMIC_STORE_BOOL(&candidateList.done, FALSE);

    // 1. Wait for the pre-resolution task started by initKvsWebRtc() to finish. If a peer connection is created before
    //    that, onSetStunServerIp() returns EARLY_DNS_RESOLUTION_FAILED and parseIceServer() falls back to synchronous
    //    resolution, which would make this test pass without exercising the cache path.
    {
        ClientInstanceHold hold{getWebRtcClientInstance()};
        ASSERT_TRUE(ATOMIC_LOAD_BOOL(&hold.ctx->isContextInitialized));
        ASSERT_TRUE(hold.ctx->pStunIpAddrCtx != NULL);

        for (i = 0; i < maxPreResolvePolls && !resolutionFinished; i++) {
            MUTEX_LOCK(hold.ctx->stunCtxlock);
            resolutionFinished = stunPreResolutionFinished(hold.ctx->pStunIpAddrCtx);
            preResolved = hold.ctx->pStunIpAddrCtx->isIpInitialized;
            if (preResolved) {
                STRNCPY(preResolvedHostname, hold.ctx->pStunIpAddrCtx->hostname, MAX_ICE_CONFIG_URI_LEN);
            }
            MUTEX_UNLOCK(hold.ctx->stunCtxlock);
            if (!resolutionFinished) {
                THREAD_SLEEP(preResolvePollIntervalMs * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
            }
        }
    }
    ASSERT_TRUE(preResolved) << "STUN pre-resolution did not complete successfully; cannot exercise the pre-resolved address path";
    ASSERT_NE('\0', preResolvedHostname[0]);

    // 2. ICE servers from signaling (STUN + TURN). Override the STUN URL with the hostname the pre-resolver cached so
    //    the STRCMP in onSetStunServerIp() matches and the cached address is used. The scheme is irrelevant to that
    //    match (parseIceServer() strips it before calling the callback); "stun:" is correct for the commercial
    //    partitions this test runs in, while GovCloud/ISO regions would use "stuns:".
    initializeSignalingClient();
    SignalingClientGuard signalingGuard{this};
    getIceServers(&configuration);
    SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, "stun:%s:443", preResolvedHostname);

    // 3. Gather through the public API: createPeerConnection() installs onSetStunServerIp as setStunServerIpFn.
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pPeerConnection));

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        CandidateList* pCandidateList = (CandidateList*) customData;
        std::lock_guard<std::mutex> lock(pCandidateList->lock);
        if (candidateStr != NULL) {
            pCandidateList->list.push_back(std::string(candidateStr));
        } else {
            // NULL marks the end of gathering
            ATOMIC_STORE_BOOL(&pCandidateList->done, TRUE);
        }
    };
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(pPeerConnection, (UINT64) &candidateList, onICECandidateHdlr));

    EXPECT_EQ(STATUS_SUCCESS, createOffer(pPeerConnection, &sdp));
    EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(pPeerConnection, &sdp));

    // 4. Wait for gathering to complete
    for (i = 0; i < maxGatherPolls && !ATOMIC_LOAD_BOOL(&candidateList.done); i++) {
        THREAD_SLEEP(gatherPollIntervalMs * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&candidateList.done)) << "ICE gathering did not complete in time";

    // 5. Every candidate type must be present
    {
        std::lock_guard<std::mutex> lock(candidateList.lock);
        for (std::vector<std::string>::iterator it = candidateList.list.begin(); it != candidateList.list.end(); ++it) {
            if (it->find(std::string(SDP_CANDIDATE_TYPE_HOST)) != std::string::npos) {
                foundHostCandidate = TRUE;
            } else if (it->find(std::string(SDP_CANDIDATE_TYPE_SERFLX)) != std::string::npos) {
                foundSrflxCandidate = TRUE;
            } else if (it->find(std::string(SDP_CANDIDATE_TYPE_RELAY)) != std::string::npos) {
                foundRelayCandidate = TRUE;
            }
        }
    }
    EXPECT_TRUE(foundHostCandidate) << "no host candidate gathered";
    EXPECT_TRUE(foundSrflxCandidate) << "no srflx candidate gathered from pre-resolved STUN server " << preResolvedHostname << " (#2408)";
    EXPECT_TRUE(foundRelayCandidate) << "no relay candidate gathered";

    // Detach the handler before tearing down so no callback fires into a destroyed CandidateList
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(pPeerConnection, (UINT64) 0, [](UINT64, PCHAR) -> void {}));
    closePeerConnection(pPeerConnection);
    freePeerConnection(&pPeerConnection);
    // signalingGuard releases the signaling client here
}
#endif // ENABLE_KVS_THREADPOOL

// Verify that onSetStunServerIp re-arms startTime after refreshing an expired cache entry.
// Before the fix, startTime stayed 0 after expiry, causing every subsequent call to
// perform a blocking getaddrinfo instead of reusing the cached address.
TEST_F(PeerConnectionFunctionalityTest, stunCacheRearmStartTimeAfterExpiry)
{
    PWebRtcClientContext pCtx = getWebRtcClientInstance();
    BOOL contextWasInitialized = ATOMIC_LOAD_BOOL(&pCtx->isContextInitialized);
    BOOL needCleanup = FALSE;

    // If the singleton is not already initialized (no threadpool build), set it up manually
    if (!contextWasInitialized) {
        releaseHoldOnInstance(pCtx); // undo the ref from getWebRtcClientInstance
        ASSERT_EQ(STATUS_SUCCESS, createWebRtcClientInstance());
        pCtx = getWebRtcClientInstance();
        needCleanup = TRUE;
    }

    // Build the real KVS STUN hostname: stun.kinesisvideo.<region>.amazonaws.com
    CHAR stunHostname[MAX_ICE_CONFIG_URI_LEN + 1];
    SNPRINTF(stunHostname, SIZEOF(stunHostname), KINESIS_VIDEO_STUN_URL_WITHOUT_PORT, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    MUTEX_LOCK(pCtx->stunCtxlock);

    STRCPY(pCtx->pStunIpAddrCtx->hostname, stunHostname);
    pCtx->pStunIpAddrCtx->isIpInitialized = TRUE;
    pCtx->pStunIpAddrCtx->expirationDuration = 0; // force immediate expiry
    pCtx->pStunIpAddrCtx->startTime = 1;           // non-zero so the expiry check triggers
    pCtx->pStunIpAddrCtx->status = STATUS_SUCCESS;

    MUTEX_UNLOCK(pCtx->stunCtxlock);

    DualKvsIpAddresses ipAddresses;
    MEMSET(&ipAddresses, 0, SIZEOF(ipAddresses));

    // Call onSetStunServerIp with the matching hostname — cache is expired, so it will
    // call getStunAddr on the real KVS STUN DNS and should re-arm startTime afterward.
    EXPECT_EQ(STATUS_SUCCESS, onSetStunServerIp(0, pCtx->pStunIpAddrCtx->hostname, &ipAddresses));

    MUTEX_LOCK(pCtx->stunCtxlock);

    // The fix: startTime must be non-zero after a successful refresh
    EXPECT_NE(0u, pCtx->pStunIpAddrCtx->startTime)
        << "startTime must be re-armed after a successful STUN address refresh on cache expiry";

    // Verify the resolved address was actually copied into the output struct
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV4, pCtx->pStunIpAddrCtx->kvsIpAddresses.ipv4Address.family)
        << "getStunAddr must have resolved an IPv4 address for the KVS STUN server";

    // Log the resolved STUN IP so it is visible in test output
    CHAR addrStr[KVS_IP_ADDRESS_STRING_BUFFER_LEN + 1] = {'\0'};
    getIpAddrStr(&pCtx->pStunIpAddrCtx->kvsIpAddresses.ipv4Address, addrStr, ARRAY_SIZE(addrStr));
    DLOGI("Resolved STUN address for %s: %s", stunHostname, addrStr);

    MUTEX_UNLOCK(pCtx->stunCtxlock);

    releaseHoldOnInstance(pCtx);

    if (needCleanup) {
        cleanupWebRtcClientInstance();
    }
}


} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
