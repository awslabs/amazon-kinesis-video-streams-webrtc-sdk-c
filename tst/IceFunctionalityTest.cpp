#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>

#include "WebRTCClientTestFixture.h"
#include "SendtoFailureInjection.h"

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class IceFunctionalityTest : public WebRtcClientTestBase {};

// check if iceCandidatePairs is in descending order
BOOL candidatePairsInOrder(PDoubleList iceCandidatePairs)
{
    BOOL inOrder = TRUE;
    UINT64 previousPriority = MAX_UINT64;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;

    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL && inOrder) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidatePair->priority > previousPriority) {
            inOrder = FALSE;
        }

        previousPriority = pIceCandidatePair->priority;
    }

    return inOrder;
}

TEST_F(IceFunctionalityTest, sortIceCandidatePairsTest)
{
    IceAgent iceAgent;
    IceCandidatePair iceCandidatePair[10];
    UINT32 i;

    doubleListCreate(&iceAgent.iceCandidatePairs);

    EXPECT_EQ(TRUE, candidatePairsInOrder(iceAgent.iceCandidatePairs));

    iceCandidatePair[0].priority = 1;
    EXPECT_EQ(STATUS_SUCCESS, insertIceCandidatePair(iceAgent.iceCandidatePairs, &iceCandidatePair[0]));
    EXPECT_EQ(TRUE, candidatePairsInOrder(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));

    iceCandidatePair[0].priority = 1;
    iceCandidatePair[1].priority = 2;
    for (i = 0; i < 2; ++i) {
        EXPECT_EQ(STATUS_SUCCESS, insertIceCandidatePair(iceAgent.iceCandidatePairs, &iceCandidatePair[i]));
    }
    EXPECT_EQ(TRUE, candidatePairsInOrder(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));

    iceCandidatePair[0].priority = 2;
    iceCandidatePair[1].priority = 1;
    for (i = 0; i < 2; ++i) {
        EXPECT_EQ(STATUS_SUCCESS, insertIceCandidatePair(iceAgent.iceCandidatePairs, &iceCandidatePair[i]));
    }
    EXPECT_EQ(TRUE, candidatePairsInOrder(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));

    iceCandidatePair[0].priority = 1;
    iceCandidatePair[1].priority = 1;
    iceCandidatePair[2].priority = 2;
    for (i = 0; i < 3; ++i) {
        EXPECT_EQ(STATUS_SUCCESS, insertIceCandidatePair(iceAgent.iceCandidatePairs, &iceCandidatePair[i]));
    }
    EXPECT_EQ(TRUE, candidatePairsInOrder(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));

    iceCandidatePair[0].priority = 1;
    iceCandidatePair[1].priority = 2;
    iceCandidatePair[2].priority = 1;
    for (i = 0; i < 3; ++i) {
        EXPECT_EQ(STATUS_SUCCESS, insertIceCandidatePair(iceAgent.iceCandidatePairs, &iceCandidatePair[i]));
    }
    EXPECT_EQ(TRUE, candidatePairsInOrder(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));

    iceCandidatePair[0].priority = 12312;
    iceCandidatePair[1].priority = 23;
    iceCandidatePair[2].priority = 656;
    iceCandidatePair[3].priority = 123123;
    iceCandidatePair[4].priority = 432432;
    iceCandidatePair[5].priority = 312312312;
    iceCandidatePair[6].priority = 123123;
    iceCandidatePair[7].priority = 4546457;
    iceCandidatePair[8].priority = 87867;
    iceCandidatePair[9].priority = 87678;
    for (i = 0; i < 10; ++i) {
        EXPECT_EQ(STATUS_SUCCESS, insertIceCandidatePair(iceAgent.iceCandidatePairs, &iceCandidatePair[i]));
    }
    EXPECT_EQ(TRUE, candidatePairsInOrder(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.iceCandidatePairs));
}

///////////////////////////////////////////////
// ConnectionListener Test
///////////////////////////////////////////////

typedef struct {
    PConnectionListener pConnectionListener;
    UINT32 connectionToAdd;
    KVS_IP_FAMILY_TYPE family;
    PSocketConnection socketConnectionList[10];
} ConnectionListenerTestCustomData, *PConnectionListenerTestCustomData;

PVOID connectionListenAddConnectionRoutine(PVOID arg)
{
    PConnectionListenerTestCustomData pCustomData = (PConnectionListenerTestCustomData) arg;
    UINT32 i;
    UINT64 randomDelay;
    PSocketConnection pSocketConnection = NULL;
    KvsIpAddress localhost;

    MEMSET(&localhost, 0x00, SIZEOF(KvsIpAddress));

    localhost.isPointToPoint = FALSE;
    localhost.port = 0;
    localhost.family = pCustomData->family;
    if (pCustomData->family == KVS_IP_FAMILY_TYPE_IPV4) {
        // 127.0.0.1
        localhost.address[0] = 0x7f;
        localhost.address[1] = 0x00;
        localhost.address[2] = 0x00;
        localhost.address[3] = 0x01;
    } else {
        // ::1
        localhost.address[15] = 1;
    }

    for (i = 0; i < pCustomData->connectionToAdd; ++i) {
        randomDelay = (UINT64) (RAND() % 300) * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
        THREAD_SLEEP(randomDelay);
        CHECK(STATUS_SUCCEEDED(createSocketConnection((KVS_IP_FAMILY_TYPE) localhost.family, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0,
                                                      &pSocketConnection)));
        pCustomData->socketConnectionList[i] = pSocketConnection;
        CHECK(STATUS_SUCCEEDED(connectionListenerAddConnection(pCustomData->pConnectionListener, pSocketConnection)));
    }

    return 0;
}

TEST_F(IceFunctionalityTest, connectionListenerFunctionalityTest)
{
    PConnectionListener pConnectionListener;
    ConnectionListenerTestCustomData routine1CustomData, routine2CustomData;
    TID routine1, routine2;
    UINT32 connectionCount, newConnectionCount, i;
    PSocketConnection pSocketConnection = NULL;
    KvsIpAddress localhost;
    TID threadId;

    MEMSET(&routine1CustomData, 0x0, SIZEOF(ConnectionListenerTestCustomData));
    MEMSET(&routine2CustomData, 0x0, SIZEOF(ConnectionListenerTestCustomData));
    MEMSET(&localhost, 0x0, SIZEOF(KvsIpAddress));

    localhost.family = KVS_IP_FAMILY_TYPE_IPV4;
    localhost.isPointToPoint = FALSE;
    // 127.0.0.1
    localhost.address[0] = 0x7f;
    localhost.address[1] = 0x00;
    localhost.address[2] = 0x00;
    localhost.address[3] = 0x01;
    localhost.port = 0;

    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerStart(pConnectionListener));

    routine1CustomData.pConnectionListener = pConnectionListener;
    routine2CustomData.pConnectionListener = pConnectionListener;
    routine1CustomData.connectionToAdd = 3;
    routine2CustomData.connectionToAdd = 7;
    routine1CustomData.family = KVS_IP_FAMILY_TYPE_IPV4;
    routine2CustomData.family = KVS_IP_FAMILY_TYPE_IPV6;

    THREAD_CREATE(&routine1, connectionListenAddConnectionRoutine, (PVOID) &routine1CustomData);
    THREAD_CREATE(&routine2, connectionListenAddConnectionRoutine, (PVOID) &routine2CustomData);

    THREAD_JOIN(routine1, NULL);
    THREAD_JOIN(routine2, NULL);

    connectionCount = pConnectionListener->socketCount;
    EXPECT_EQ(connectionCount, routine1CustomData.connectionToAdd + routine2CustomData.connectionToAdd);

    CHECK(STATUS_SUCCEEDED(
        createSocketConnection((KVS_IP_FAMILY_TYPE) localhost.family, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSocketConnection)));
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pConnectionListener, pSocketConnection));

    newConnectionCount = pConnectionListener->socketCount;
    EXPECT_EQ(connectionCount + 1, newConnectionCount);

    EXPECT_EQ(STATUS_SUCCESS, connectionListenerRemoveConnection(pConnectionListener, pSocketConnection));
    newConnectionCount = pConnectionListener->socketCount;
    EXPECT_EQ(connectionCount, newConnectionCount);

    // Keeping TSAN happy need to lock/unlock when retrieving the value of TID
    MUTEX_LOCK(pConnectionListener->lock);
    threadId = pConnectionListener->receiveDataRoutine;
    MUTEX_UNLOCK(pConnectionListener->lock);
    EXPECT_TRUE(IS_VALID_TID_VALUE(threadId));
    ATOMIC_STORE_BOOL(&pConnectionListener->terminate, TRUE);

    EXPECT_EQ(STATUS_SUCCESS, freeConnectionListener(&pConnectionListener));

    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pSocketConnection));

    for (i = 0; i < routine1CustomData.connectionToAdd; ++i) {
        EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&routine1CustomData.socketConnectionList[i]));
    }

    for (i = 0; i < routine2CustomData.connectionToAdd; ++i) {
        EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&routine2CustomData.socketConnectionList[i]));
    }
}

struct CapturedDatagrams {
    std::mutex mtx;
    std::vector<std::vector<BYTE>> datagrams;
};

static STATUS captureDatagram(UINT64 customData, PSocketConnection pSocketConnection, PBYTE pBuffer, UINT32 bufferLen, PKvsIpAddress pSrc,
                              PKvsIpAddress pDest)
{
    CapturedDatagrams* pCaptured = (CapturedDatagrams*) customData;
    UNUSED_PARAM(pSocketConnection);
    UNUSED_PARAM(pSrc);
    UNUSED_PARAM(pDest);
    std::lock_guard<std::mutex> lock(pCaptured->mtx);
    pCaptured->datagrams.push_back(std::vector<BYTE>(pBuffer, pBuffer + bufferLen));
    return STATUS_SUCCESS;
}

// The key exchange groups the ClientHello of a secure UDP socket connection (as for a stuns: server) offers
static std::vector<UINT16> secureUdpConnectionOfferedGroups(PUINT16 pDtlsKeyExchangeGroups)
{
    CapturedDatagrams captured;
    std::vector<std::vector<BYTE>> datagrams;
    PConnectionListener pConnectionListener = NULL;
    PSocketConnection pReceiver = NULL, pSender = NULL;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    KvsIpAddress receiverAddress, senderAddress;
    UINT64 sleepDelay = 20 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;

    MEMSET(&receiverAddress, 0x00, SIZEOF(KvsIpAddress));
    receiverAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
    // 127.0.0.1, any port
    receiverAddress.address[0] = 0x7f;
    receiverAddress.address[3] = 0x01;
    senderAddress = receiverAddress;

    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &receiverAddress, NULL, (UINT64) &captured, captureDatagram, 0,
                                     &pReceiver));
    ATOMIC_STORE_BOOL(&pReceiver->receiveData, TRUE);
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pConnectionListener, pReceiver));
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerStart(pConnectionListener));

    // The sender's DTLS goes to the receiver's bound address
    EXPECT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &senderAddress, &pReceiver->hostIpAddr, 0, NULL, 0, &pSender));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, socketConnectionInitSecureConnection(pSender, FALSE, timerQueueHandle, pDtlsKeyExchangeGroups));

    for (UINT64 duration = 0; duration < MAX_TEST_AWAIT_DURATION && datagrams.empty(); duration += sleepDelay) {
        THREAD_SLEEP(sleepDelay);
        std::lock_guard<std::mutex> lock(captured.mtx);
        datagrams = captured.datagrams;
    }

    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pSender));
    timerQueueFree(&timerQueueHandle);
    EXPECT_EQ(STATUS_SUCCESS, freeConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pReceiver));

    return dtlsClientHelloGroups(datagrams);
}

// A secure UDP socket connection, which stuns: servers use, offers the configured DTLS key exchange groups
TEST_F(IceFunctionalityTest, secureUdpConnectionOffersDtlsKeyExchangeGroups)
{
    UINT16 groups[MAX_DTLS_KEY_EXCHANGE_GROUPS] = {DTLS_KEY_EXCHANGE_GROUP_SECP256R1};
    std::vector<UINT16> offered = secureUdpConnectionOfferedGroups(NULL);

    EXPECT_NE(offered.end(), std::find(offered.begin(), offered.end(), DTLS_KEY_EXCHANGE_GROUP_SECP256R1));
    EXPECT_LT(1U, offered.size());

    EXPECT_EQ((std::vector<UINT16>{DTLS_KEY_EXCHANGE_GROUP_SECP256R1}), secureUdpConnectionOfferedGroups(groups));
}

// The ICE agent hands KvsRtcConfiguration.dtlsKeyExchangeGroups to the DTLS session of a stuns: srflx candidate
TEST_F(IceFunctionalityTest, iceAgentStunsCandidateUsesDtlsKeyExchangeGroups)
{
    PIceAgent pIceAgent = NULL;
    CHAR localIceUfrag[LOCAL_ICE_UFRAG_LEN + 1];
    CHAR localIcePwd[LOCAL_ICE_PWD_LEN + 1];
    RtcConfiguration configuration;
    IceAgentCallbacks iceAgentCallbacks;
    PConnectionListener pConnectionListener = NULL;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    PDoubleListNode pCurNode = NULL;
    PIceCandidate pIceCandidate = NULL;
    UINT16 firstGroup = 0;
    BOOL foundSession = FALSE;
    UINT64 sleepDelay = 20 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(localIceUfrag, 0x00, SIZEOF(localIceUfrag));
    MEMSET(localIcePwd, 0x00, SIZEOF(localIcePwd));
    MEMSET(&iceAgentCallbacks, 0x00, SIZEOF(IceAgentCallbacks));

    // Nothing has to answer: the DTLS session exists once the candidate starts its handshake
    STRCPY(configuration.iceServers[0].urls, "stuns:localhost:5349");
    configuration.kvsRtcConfiguration.dtlsKeyExchangeGroups[0] = DTLS_KEY_EXCHANGE_GROUP_SECP256R1;

    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIceUfrag, LOCAL_ICE_UFRAG_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIcePwd, LOCAL_ICE_PWD_LEN));
    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS,
              createIceAgent(localIceUfrag, localIcePwd, &iceAgentCallbacks, &configuration, timerQueueHandle, pConnectionListener, &pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, iceAgentStartGathering(pIceAgent));

    for (UINT64 duration = 0; duration < MAX_TEST_AWAIT_DURATION && !foundSession; duration += sleepDelay) {
        THREAD_SLEEP(sleepDelay);
        MUTEX_LOCK(pIceAgent->lock);
        EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
        for (; pCurNode != NULL && !foundSession; pCurNode = pCurNode->pNext) {
            pIceCandidate = (PIceCandidate) pCurNode->data;
            if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE && pIceCandidate->pSocketConnection != NULL &&
                pIceCandidate->pSocketConnection->pDtlsSession != NULL) {
                foundSession = TRUE;
                firstGroup = pIceCandidate->pSocketConnection->pDtlsSession->keyExchangeGroups[0];
            }
        }
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    EXPECT_TRUE(foundSession);
    EXPECT_EQ(DTLS_KEY_EXCHANGE_GROUP_SECP256R1, firstGroup);

    EXPECT_EQ(STATUS_SUCCESS, iceAgentShutdown(pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueShutdown(timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, freeIceAgent(&pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueFree(&timerQueueHandle));
}

///////////////////////////////////////////////
// IceAgent Test
///////////////////////////////////////////////

TEST_F(IceFunctionalityTest, IceAgentComputeCandidatePairPriorityUnitTest)
{
    // https://tools.ietf.org/html/rfc5245#appendix-B.5
    UINT32 G = 123, D = 456; // G is controlling, D is controlled
    UINT64 priority = (UINT64) pow(2, 32) * MIN(G, D) + 2 * MAX(G, D) + (G > D ? 1 : 0);
    IceCandidate localCandidate, remoteCandidate;
    IceCandidatePair iceCandidatePair;

    localCandidate.priority = G;
    remoteCandidate.priority = D;
    iceCandidatePair.local = &localCandidate;
    iceCandidatePair.remote = &remoteCandidate;

    EXPECT_EQ(priority, computeCandidatePairPriority(&iceCandidatePair, TRUE));
}

TEST_F(IceFunctionalityTest, IceAgentUpdateCandidateAddressUnitTest)
{
    IceCandidate localCandidate;
    KvsIpAddress newIpAddress;

    MEMSET(&newIpAddress, 0x0, SIZEOF(KvsIpAddress));

    newIpAddress.port = 8080;
    newIpAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
    newIpAddress.isPointToPoint = FALSE;
    MEMSET(newIpAddress.address, 0x11, ARRAY_SIZE(newIpAddress.address));

    localCandidate.state = ICE_CANDIDATE_STATE_NEW;

    EXPECT_NE(STATUS_SUCCESS, updateCandidateAddress(NULL, &newIpAddress));
    EXPECT_NE(STATUS_SUCCESS, updateCandidateAddress(&localCandidate, NULL));
    localCandidate.iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
    EXPECT_NE(STATUS_SUCCESS, updateCandidateAddress(&localCandidate, &newIpAddress));
    localCandidate.iceCandidateType = ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE;
    EXPECT_EQ(STATUS_SUCCESS, updateCandidateAddress(&localCandidate, &newIpAddress));

    EXPECT_EQ(localCandidate.ipAddress.port, newIpAddress.port);
    EXPECT_EQ(0, MEMCMP(localCandidate.ipAddress.address, newIpAddress.address, IPV4_ADDRESS_LENGTH));

    newIpAddress.family = KVS_IP_FAMILY_TYPE_IPV6;
    localCandidate.state = ICE_CANDIDATE_STATE_NEW;
    EXPECT_EQ(STATUS_SUCCESS, updateCandidateAddress(&localCandidate, &newIpAddress));

    EXPECT_EQ(localCandidate.ipAddress.port, newIpAddress.port);
    EXPECT_EQ(0, MEMCMP(localCandidate.ipAddress.address, newIpAddress.address, IPV6_ADDRESS_LENGTH));
}

TEST_F(IceFunctionalityTest, IceAgentIceAgentAddIceServerUnitTest)
{
    IceServer iceServer;

    MEMSET(&iceServer, 0x00, SIZEOF(IceServer));

    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "stun:stun.kinesisvideo.us-west-2.amazonaws.com:443", NULL, NULL));
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "stun:stun.kinesisvideo.us-west-2.amazonaws.com:443", (PCHAR) "", (PCHAR) ""));
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "stun:stun.kinesisvideo.us-west-2.amazonaws.com:443?transport=tcp", NULL, NULL));
    EXPECT_FALSE(iceServer.isSecure);
    EXPECT_FALSE(iceServer.isTurn);
    EXPECT_EQ(iceServer.scheme, ICE_SERVER_SCHEME_STUN);
    EXPECT_EQ(iceServer.transport, KVS_SOCKET_PROTOCOL_UDP);
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "stuns:stun.kinesisvideo.us-west-2.amazonaws.com", NULL, NULL));
    EXPECT_TRUE(iceServer.isSecure);
    EXPECT_FALSE(iceServer.isTurn);
    EXPECT_EQ(iceServer.scheme, ICE_SERVER_SCHEME_STUNS);
    EXPECT_EQ(iceServer.transport, KVS_SOCKET_PROTOCOL_UDP);
    EXPECT_EQ(5349, (UINT16) getInt16(iceServer.ipAddresses.ipv4Address.port));

    EXPECT_NE(STATUS_SUCCESS, parseIceServer(&iceServer, NULL, NULL, NULL));
    EXPECT_EQ(STATUS_ICE_URL_MALFORMED, parseIceServer(&iceServer, (PCHAR) "stuns:", NULL, NULL));
    EXPECT_EQ(STATUS_ICE_URL_STUNS_IP_LITERAL_NOT_ALLOWED, parseIceServer(&iceServer, (PCHAR) "stuns:54.202.170.151:443", NULL, NULL));
    EXPECT_EQ(STATUS_ICE_URL_TURN_MISSING_USERNAME, parseIceServer(&iceServer, (PCHAR) "turn:54.202.170.151:443", NULL, NULL));
    EXPECT_EQ(STATUS_ICE_URL_TURN_MISSING_CREDENTIAL, parseIceServer(&iceServer, (PCHAR) "turn:54.202.170.151:443", (PCHAR) "username", NULL));
    EXPECT_EQ(STATUS_ICE_URL_TURN_MISSING_USERNAME, parseIceServer(&iceServer, (PCHAR) "turn:54.202.170.151:443", (PCHAR) "", (PCHAR) ""));
    EXPECT_EQ(STATUS_ICE_URL_TURN_MISSING_CREDENTIAL, parseIceServer(&iceServer, (PCHAR) "turn:54.202.170.151:443", (PCHAR) "username", (PCHAR) ""));
    EXPECT_NE(STATUS_SUCCESS, parseIceServer(NULL, (PCHAR) "turn:54.202.170.151:443", (PCHAR) "username", (PCHAR) "password"));
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "turn:54.202.170.151:443", (PCHAR) "username", (PCHAR) "password"));
    EXPECT_FALSE(iceServer.isSecure);
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "turns:54.202.170.151:443", (PCHAR) "username", (PCHAR) "password"));
    EXPECT_TRUE(iceServer.isSecure);
    EXPECT_EQ(iceServer.scheme, ICE_SERVER_SCHEME_TURNS);
    EXPECT_EQ(iceServer.transport, KVS_SOCKET_PROTOCOL_NONE);
    EXPECT_EQ(STATUS_ICE_URL_INVALID_PREFIX, parseIceServer(&iceServer, (PCHAR) "randomUrl", (PCHAR) "username", (PCHAR) "password"));

    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "turns:54.202.170.151:443?transport=tcp", (PCHAR) "username", (PCHAR) "password"));
    EXPECT_TRUE(iceServer.isSecure);
    EXPECT_EQ(iceServer.transport, KVS_SOCKET_PROTOCOL_TCP);
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "turns:54.202.170.151:443?transport=udp", (PCHAR) "username", (PCHAR) "password"));
    EXPECT_TRUE(iceServer.isSecure);
    EXPECT_EQ(iceServer.transport, KVS_SOCKET_PROTOCOL_UDP);
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "turn:54.202.170.151:443?transport=tcp", (PCHAR) "username", (PCHAR) "password"));
    EXPECT_TRUE(!iceServer.isSecure);
    EXPECT_EQ(iceServer.transport, KVS_SOCKET_PROTOCOL_TCP);
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "turn:54.202.170.151:443?transport=udp", (PCHAR) "username", (PCHAR) "password"));
    EXPECT_TRUE(!iceServer.isSecure);
    EXPECT_EQ(iceServer.transport, KVS_SOCKET_PROTOCOL_UDP);
    EXPECT_EQ(443, (UINT16) getInt16(iceServer.ipAddresses.ipv4Address.port));

    /* we are not doing full validation. Only parsing out what we know */
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) "turn:54.202.170.151:443?randomstuff", (PCHAR) "username", (PCHAR) "password"));
    EXPECT_EQ(iceServer.transport, KVS_SOCKET_PROTOCOL_NONE);

    //
    // Dual-stack checks.
    //

    // Clear the iceServer struct.
    MEMSET(&iceServer, 0x00, SIZEOF(IceServer));

// Set the env var to enable dual-stack mode.
#ifdef _WIN32
    _putenv_s(USE_DUAL_STACK_ENDPOINTS_ENV_VAR, "ON");
#else
    setenv(USE_DUAL_STACK_ENDPOINTS_ENV_VAR, "ON", 1);
#endif

    std::string test_ipv4_addr = "35-90-63-38";
    std::string test_ipv6_addr = "2001-0db8-85a3-0000-0000-8a2e-0370-7334";
    std::string test_hostname = "turn:" + test_ipv4_addr + "_" + test_ipv6_addr + ".test.com";

    // The test IPv4-address.
    CHAR ipv4_addr[KVS_IP_ADDRESS_STRING_BUFFER_LEN] = {0};
    MEMCPY(ipv4_addr, test_ipv4_addr.c_str(), test_ipv4_addr.size());

    // The test IPv6-address.
    CHAR ipv6_addr[KVS_IP_ADDRESS_STRING_BUFFER_LEN] = {0};
    MEMCPY(ipv6_addr, test_ipv6_addr.c_str(), test_ipv6_addr.size());

    // The test hostname (addresses with a suffix).
    CHAR hostname[MAX_ICE_CONFIG_URI_BUFFER_LEN] = {0};
    MEMCPY(hostname, test_hostname.c_str(), test_hostname.size());

    // Failing cases: IP addresses must have a proper prefix.
    EXPECT_EQ(STATUS_ICE_URL_INVALID_PREFIX, parseIceServer(&iceServer, (PCHAR) test_ipv4_addr.c_str(), (PCHAR) "username", (PCHAR) "password"));
    EXPECT_EQ(STATUS_ICE_URL_INVALID_PREFIX, parseIceServer(&iceServer, (PCHAR) test_ipv6_addr.c_str(), (PCHAR) "username", (PCHAR) "password"));

    // Failing cases: both IPv4 and IPv6 addresses should be present in hostname, else will
    // fallback to getAddrInfo and fail.
    EXPECT_EQ(STATUS_RESOLVE_HOSTNAME_FAILED,
              parseIceServer(&iceServer, (PCHAR) ("turn:" + test_ipv4_addr).c_str(), (PCHAR) "username", (PCHAR) "password"));
    EXPECT_EQ(STATUS_RESOLVE_HOSTNAME_FAILED,
              parseIceServer(&iceServer, (PCHAR) ("turn:" + test_ipv6_addr).c_str(), (PCHAR) "username", (PCHAR) "password"));

    // Clear the iceServer struct again incase of partial population from previous calls.
    MEMSET(&iceServer, 0x00, SIZEOF(IceServer));

    // Parse the IP addresses from the hostname.
    EXPECT_EQ(STATUS_SUCCESS, parseIceServer(&iceServer, (PCHAR) hostname, (PCHAR) "username", (PCHAR) "password"));

    // Presence of IP family types indicate successful parsing.
    EXPECT_EQ(iceServer.ipAddresses.ipv4Address.family, KVS_IP_FAMILY_TYPE_IPV4);
    EXPECT_EQ(iceServer.ipAddresses.ipv6Address.family, KVS_IP_FAMILY_TYPE_IPV6);

    std::string decimal_delim_test_ipv4_addr = test_ipv4_addr;
    std::replace(decimal_delim_test_ipv4_addr.begin(), decimal_delim_test_ipv4_addr.end(), '-', '.');
    std::string colon_delim_test_ipv6_addr = test_ipv6_addr;
    std::replace(colon_delim_test_ipv6_addr.begin(), colon_delim_test_ipv6_addr.end(), '-', ':');

    // Validate the parsed IPv4 address.
    CHAR parsed_ipv4_addr[KVS_IP_ADDRESS_STRING_BUFFER_LEN] = {0};
    getIpAddrStr(&iceServer.ipAddresses.ipv4Address, (PCHAR) parsed_ipv4_addr, SIZEOF(parsed_ipv4_addr));
    EXPECT_STREQ(parsed_ipv4_addr, decimal_delim_test_ipv4_addr.c_str());

    // Validate the parsed IPv6 address.
    CHAR parsed_ipv6_addr[KVS_IP_ADDRESS_STRING_BUFFER_LEN] = {0};
    getIpAddrStr(&iceServer.ipAddresses.ipv6Address, (PCHAR) parsed_ipv6_addr, SIZEOF(parsed_ipv6_addr));
    EXPECT_STREQ(parsed_ipv6_addr, colon_delim_test_ipv6_addr.c_str());

// Cleanup the env var.
#ifdef _WIN32
    _putenv_s(USE_DUAL_STACK_ENDPOINTS_ENV_VAR, "");
#else
    unsetenv(USE_DUAL_STACK_ENDPOINTS_ENV_VAR);
#endif
}

TEST_F(IceFunctionalityTest, IceAgentAddRemoteCandidateUnitTest)
{
    IceAgent iceAgent;
    UINT32 remoteCandidateCount = 0, iceCandidateCount = 0;
    PCHAR ip4HostCandidateStr =
        (PCHAR) "sdpMidate:543899094 1 udp 2122260223 12.131.158.132 64616 typ host generation 0 ufrag OFZ/ network-id 1 network-cost 10";
    PCHAR ip6HostCandidateStr = (PCHAR) "candidate:2526845803 1 udp 2122262783 2600:1700:cd70:2540:fd41:66ab:a9cd:f0aa 55216 typ host generation 0 "
                                        "ufrag qnXe network-id 2 network-cost 10";
    PCHAR relayCandidateStr = (PCHAR) "sdpMidate:1501054171 1 udp 41885439 59.189.124.250 62834 typ relay raddr 205.251.233.176 rport 14669 "
                                      "generation 0 ufrag OFZ/ network-id 1 network-cost 10";
    IceCandidate ip4TestLocalCandidate, ip6TestLocalCandidate;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;

    MEMSET(&iceAgent, 0x00, SIZEOF(IceAgent));
    MEMSET(&ip4TestLocalCandidate, 0x00, SIZEOF(IceCandidate));
    MEMSET(&ip6TestLocalCandidate, 0x00, SIZEOF(IceCandidate));
    ip4TestLocalCandidate.state = ICE_CANDIDATE_STATE_VALID;
    ip4TestLocalCandidate.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
    ip6TestLocalCandidate.state = ICE_CANDIDATE_STATE_VALID;
    ip6TestLocalCandidate.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV6;

    // init needed members in iceAgent
    iceAgent.lock = MUTEX_CREATE(TRUE);
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.remoteCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.localCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.iceCandidatePairs));
    iceAgent.iceAgentState = ICE_CANDIDATE_STATE_NEW;

    // invalid input
    EXPECT_NE(STATUS_SUCCESS, iceAgentAddRemoteCandidate(NULL, NULL));
    EXPECT_NE(STATUS_SUCCESS, iceAgentAddRemoteCandidate(&iceAgent, NULL));
    EXPECT_NE(STATUS_SUCCESS, iceAgentAddRemoteCandidate(NULL, ip4HostCandidateStr));
    EXPECT_NE(STATUS_SUCCESS, iceAgentAddRemoteCandidate(&iceAgent, (PCHAR) ""));
    EXPECT_NE(STATUS_SUCCESS, iceAgentAddRemoteCandidate(&iceAgent, (PCHAR) "randomStuff"));

    // add a ip4 local candidate so that iceCandidate pair will be formed when add remote candidate succeeded
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemTail(iceAgent.localCandidates, (UINT64) &ip4TestLocalCandidate));
    EXPECT_EQ(STATUS_SUCCESS, iceAgentAddRemoteCandidate(&iceAgent, ip4HostCandidateStr));
    EXPECT_EQ(STATUS_SUCCESS, iceAgentAddRemoteCandidate(&iceAgent, ip4HostCandidateStr));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.remoteCandidates, &remoteCandidateCount));
    // duplicated candidates are not added
    EXPECT_EQ(1, remoteCandidateCount);

    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.remoteCandidates, &pCurNode));
    // parsing candidate priority correctly
    EXPECT_EQ(2122260223, ((PIceCandidate) pCurNode->data)->priority);

    // candidate pair formed
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    EXPECT_EQ(1, iceCandidateCount);

    // add an ip6 local candidate so that iceCandidate pair will be formed when add remote candidate succeeded
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemTail(iceAgent.localCandidates, (UINT64) &ip6TestLocalCandidate));
    EXPECT_EQ(STATUS_SUCCESS, iceAgentAddRemoteCandidate(&iceAgent, ip6HostCandidateStr));
    EXPECT_EQ(STATUS_SUCCESS, iceAgentAddRemoteCandidate(&iceAgent, ip6HostCandidateStr));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.remoteCandidates, &remoteCandidateCount));
    // duplicated candidates are not added
    EXPECT_EQ(2, remoteCandidateCount);
    // candidate pair formed
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    EXPECT_EQ(2, iceCandidateCount);

    // parsing candidate priority correctly
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.remoteCandidates, &pCurNode));
    EXPECT_EQ(2122262783, ((PIceCandidate) pCurNode->data)->priority);

    iceAgent.iceAgentState = ICE_AGENT_STATE_CHECK_CONNECTION;
    EXPECT_EQ(STATUS_SUCCESS, iceAgentAddRemoteCandidate(&iceAgent, relayCandidateStr));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.remoteCandidates, &remoteCandidateCount));
    EXPECT_EQ(3, remoteCandidateCount);
    // candidate pair formed
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    EXPECT_EQ(3, iceCandidateCount);

    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.remoteCandidates, &pCurNode));
    // parsing candidate priority correctly
    EXPECT_EQ(41885439, ((PIceCandidate) pCurNode->data)->priority);

    MUTEX_FREE(iceAgent.lock);
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        CHK_LOG_ERR(freeIceCandidatePair(&pIceCandidatePair));
    }
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.remoteCandidates, TRUE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.remoteCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.localCandidates, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.localCandidates));
}

TEST_F(IceFunctionalityTest, IceAgentGatherCandidateTimerCallbackReportsLocalCandidatesInBatches)
{
    typedef struct {
        std::vector<std::string> list;
    } CandidateList;

    IceAgent iceAgent;
    IceCandidate localCandidates[KVS_ICE_MAX_NEW_LOCAL_CANDIDATES_TO_REPORT_AT_ONCE + 2];
    CandidateList candidateList;
    UINT32 i;

    MEMSET(&iceAgent, 0x00, SIZEOF(IceAgent));
    MEMSET(localCandidates, 0x00, SIZEOF(localCandidates));

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        CandidateList* candidateList1 = (CandidateList*) customData;
        candidateList1->list.push_back(candidateStr != NULL ? std::string(candidateStr) : std::string(""));
    };

    iceAgent.lock = MUTEX_CREATE(TRUE);
    iceAgent.iceAgentCallbacks.customData = (UINT64) &candidateList;
    iceAgent.iceAgentCallbacks.newLocalCandidateFn = onICECandidateHdlr;
    iceAgent.candidateGatheringStartTime = GETTIME();
    iceAgent.candidateGatheringEndTime = 0;
    iceAgent.iceCandidateGatheringTimerTask = 1;
    ATOMIC_STORE_BOOL(&iceAgent.addedRelayCandidate, TRUE);
    ATOMIC_STORE_BOOL(&iceAgent.candidateGatheringFinished, FALSE);
    ATOMIC_STORE_BOOL(&iceAgent.stopGathering, FALSE);
    ASSERT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.localCandidates));

    for (i = 0; i < ARRAY_SIZE(localCandidates); ++i) {
        localCandidates[i].iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
        localCandidates[i].state = ICE_CANDIDATE_STATE_VALID;
        localCandidates[i].foundation = i + 1;
        localCandidates[i].priority = ICE_PRIORITY_HOST_CANDIDATE_TYPE_PREFERENCE;
        localCandidates[i].remoteProtocol = KVS_SOCKET_PROTOCOL_UDP;
        localCandidates[i].ipAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
        localCandidates[i].ipAddress.address[0] = 127;
        localCandidates[i].ipAddress.address[3] = (BYTE) (i + 1);
        localCandidates[i].ipAddress.port = htons(10000 + i);
        SNPRINTF(localCandidates[i].id, ARRAY_SIZE(localCandidates[i].id), "cand%03u", i);
        ASSERT_EQ(STATUS_SUCCESS, doubleListInsertItemTail(iceAgent.localCandidates, (UINT64) &localCandidates[i]));
    }

    ASSERT_EQ(STATUS_SUCCESS, iceAgentGatherCandidateTimerCallback(0, 1, (UINT64) &iceAgent));
    ASSERT_EQ(KVS_ICE_MAX_NEW_LOCAL_CANDIDATES_TO_REPORT_AT_ONCE, candidateList.list.size());
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&iceAgent.candidateGatheringFinished));
    EXPECT_NE(MAX_UINT32, iceAgent.iceCandidateGatheringTimerTask);

    for (i = 0; i < KVS_ICE_MAX_NEW_LOCAL_CANDIDATES_TO_REPORT_AT_ONCE; ++i) {
        EXPECT_TRUE(localCandidates[i].reported);
    }
    for (; i < ARRAY_SIZE(localCandidates); ++i) {
        EXPECT_FALSE(localCandidates[i].reported);
    }

    ASSERT_EQ(STATUS_TIMER_QUEUE_STOP_SCHEDULING, iceAgentGatherCandidateTimerCallback(0, 2, (UINT64) &iceAgent));
    ASSERT_EQ(ARRAY_SIZE(localCandidates) + 1, candidateList.list.size());
    ASSERT_TRUE(candidateList.list.back().empty());
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&iceAgent.candidateGatheringFinished));
    EXPECT_EQ(MAX_UINT32, iceAgent.iceCandidateGatheringTimerTask);

    for (i = 0; i < ARRAY_SIZE(localCandidates); ++i) {
        EXPECT_TRUE(localCandidates[i].reported);
    }

    MUTEX_FREE(iceAgent.lock);
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.localCandidates, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.localCandidates));
}

// Helper for the gathering-completion tests below: every local candidate is already VALID and the gathering
// deadline is far in the future, so the only way the callback can finish is the early-completion path.
static VOID runGatherCompletionScenario(BOOL iceServersFinal, PBOOL pFinished, STATUS* pStatus)
{
    IceAgent* pIceAgent = (IceAgent*) MEMCALLOC(1, SIZEOF(IceAgent));
    IceCandidate localCandidates[2];
    UINT32 i;

    MEMSET(localCandidates, 0x00, SIZEOF(localCandidates));
    pIceAgent->lock = MUTEX_CREATE(TRUE);
    pIceAgent->candidateGatheringStartTime = GETTIME();
    pIceAgent->candidateGatheringEndTime = GETTIME() + 60 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    pIceAgent->iceCandidateGatheringTimerTask = 1;
    ATOMIC_STORE_BOOL(&pIceAgent->addedRelayCandidate, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->candidateGatheringFinished, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->stopGathering, FALSE);
    pIceAgent->kvsRtcConfiguration.iceServersFinal = iceServersFinal;
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&pIceAgent->localCandidates));

    for (i = 0; i < ARRAY_SIZE(localCandidates); ++i) {
        localCandidates[i].iceCandidateType = i == 0 ? ICE_CANDIDATE_TYPE_HOST : ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE;
        localCandidates[i].state = ICE_CANDIDATE_STATE_VALID;
        localCandidates[i].reported = TRUE;
        EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemTail(pIceAgent->localCandidates, (UINT64) &localCandidates[i]));
    }

    *pStatus = iceAgentGatherCandidateTimerCallback(0, GETTIME(), (UINT64) pIceAgent);
    *pFinished = ATOMIC_LOAD_BOOL(&pIceAgent->candidateGatheringFinished);

    MUTEX_FREE(pIceAgent->lock);
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(pIceAgent->localCandidates, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(pIceAgent->localCandidates));
    MEMFREE(pIceAgent);
}

TEST_F(IceFunctionalityTest, IceAgentGatherCandidateTimerCallbackCompletesEarlyWithoutTurnServer)
{
    BOOL finished = FALSE;
    STATUS status = STATUS_SUCCESS;
    runGatherCompletionScenario(TRUE, &finished, &status);
    EXPECT_EQ(STATUS_TIMER_QUEUE_STOP_SCHEDULING, status);
    EXPECT_TRUE(finished);
}

// With iceServersFinal set, a relay candidate whose allocation has not finished yet (still NEW) must keep gathering open.
TEST_F(IceFunctionalityTest, IceAgentGatherCandidateTimerCallbackWaitsForPendingRelayWhenIceServersFinal)
{
    IceAgent* pIceAgent = (IceAgent*) MEMCALLOC(1, SIZEOF(IceAgent));
    IceCandidate localCandidates[2];

    MEMSET(localCandidates, 0x00, SIZEOF(localCandidates));
    pIceAgent->lock = MUTEX_CREATE(TRUE);
    pIceAgent->candidateGatheringStartTime = GETTIME();
    pIceAgent->candidateGatheringEndTime = GETTIME() + 60 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    pIceAgent->iceCandidateGatheringTimerTask = 1;
    pIceAgent->kvsRtcConfiguration.iceServersFinal = TRUE;
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&pIceAgent->localCandidates));

    localCandidates[0].iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
    localCandidates[0].state = ICE_CANDIDATE_STATE_VALID;
    localCandidates[0].reported = TRUE;
    localCandidates[1].iceCandidateType = ICE_CANDIDATE_TYPE_RELAYED;
    localCandidates[1].state = ICE_CANDIDATE_STATE_NEW;
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemTail(pIceAgent->localCandidates, (UINT64) &localCandidates[0]));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemTail(pIceAgent->localCandidates, (UINT64) &localCandidates[1]));

    EXPECT_EQ(STATUS_SUCCESS, iceAgentGatherCandidateTimerCallback(0, GETTIME(), (UINT64) pIceAgent));
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pIceAgent->candidateGatheringFinished));

    // The allocation succeeds: the relay candidate is reported and gathering completes on that tick.
    localCandidates[1].state = ICE_CANDIDATE_STATE_VALID;
    EXPECT_EQ(STATUS_TIMER_QUEUE_STOP_SCHEDULING, iceAgentGatherCandidateTimerCallback(0, GETTIME(), (UINT64) pIceAgent));
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pIceAgent->candidateGatheringFinished));
    EXPECT_TRUE(localCandidates[1].reported);

    MUTEX_FREE(pIceAgent->lock);
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(pIceAgent->localCandidates, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(pIceAgent->localCandidates));
    MEMFREE(pIceAgent);
}

// Without iceServersFinal the application may still add TURN servers, so gathering stays open until the timeout
// (or a nomination) even though every current candidate has resolved.
TEST_F(IceFunctionalityTest, IceAgentGatherCandidateTimerCallbackWaitsWhenIceServersNotFinal)
{
    BOOL finished = TRUE;
    STATUS status = STATUS_SUCCESS;
    runGatherCompletionScenario(FALSE, &finished, &status);
    EXPECT_EQ(STATUS_SUCCESS, status);
    EXPECT_FALSE(finished);
}

TEST_F(IceFunctionalityTest, IceAgentFindCandidateWithIpUnitTest)
{
    DoubleList candidateList;
    KvsIpAddress ipAddress;
    PIceCandidate pIceCandidate = NULL;
    IceCandidate candidateInList;

    MEMSET(&candidateList, 0x00, SIZEOF(DoubleList));
    MEMSET(&ipAddress, 0x00, SIZEOF(KvsIpAddress));

    EXPECT_NE(STATUS_SUCCESS, findCandidateWithIp(NULL, NULL, NULL));
    EXPECT_NE(STATUS_SUCCESS, findCandidateWithIp(&ipAddress, NULL, NULL));
    EXPECT_NE(STATUS_SUCCESS, findCandidateWithIp(&ipAddress, &candidateList, NULL));

    EXPECT_EQ(1, inet_pton(AF_INET, (PCHAR) "127.0.0.1", &ipAddress.address));
    ipAddress.port = 123;
    ipAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
    EXPECT_EQ(STATUS_SUCCESS, findCandidateWithIp(&ipAddress, &candidateList, &pIceCandidate));
    // nothing is found when candidate list is empty
    EXPECT_EQ(NULL, pIceCandidate);

    candidateInList.ipAddress = ipAddress;
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(&candidateList, (UINT64) &candidateInList));

    ipAddress.family = KVS_IP_FAMILY_TYPE_IPV6;
    EXPECT_EQ(STATUS_SUCCESS, findCandidateWithIp(&ipAddress, &candidateList, &pIceCandidate));
    // family not match
    EXPECT_EQ(NULL, pIceCandidate);

    ipAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
    EXPECT_EQ(1, inet_pton(AF_INET, (PCHAR) "127.0.0.2", &ipAddress.address));
    EXPECT_EQ(STATUS_SUCCESS, findCandidateWithIp(&ipAddress, &candidateList, &pIceCandidate));
    // address not match
    EXPECT_EQ(NULL, pIceCandidate);

    EXPECT_EQ(1, inet_pton(AF_INET, (PCHAR) "127.0.0.1", &ipAddress.address));
    ipAddress.port = 124;
    EXPECT_EQ(STATUS_SUCCESS, findCandidateWithIp(&ipAddress, &candidateList, &pIceCandidate));
    // port not match
    EXPECT_EQ(NULL, pIceCandidate);

    ipAddress.port = 123;
    EXPECT_EQ(STATUS_SUCCESS, findCandidateWithIp(&ipAddress, &candidateList, &pIceCandidate));
    // everything match
    EXPECT_EQ(&candidateInList, pIceCandidate);

    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(&candidateList, FALSE));
}

TEST_F(IceFunctionalityTest, IceAgentFindCandidateWithConnectionHandleUnitTest)
{
    DoubleList candidateList;
    PIceCandidate pIceCandidate = NULL;
    IceCandidate candidateInList;
    SocketConnection socketConnection1, socketConnection2;

    MEMSET(&candidateList, 0x00, SIZEOF(DoubleList));
    MEMSET(&socketConnection1, 0x00, SIZEOF(SocketConnection));
    MEMSET(&socketConnection2, 0x00, SIZEOF(SocketConnection));

    EXPECT_NE(STATUS_SUCCESS, findCandidateWithSocketConnection(NULL, NULL, NULL));
    EXPECT_NE(STATUS_SUCCESS, findCandidateWithSocketConnection(&socketConnection1, NULL, NULL));
    EXPECT_NE(STATUS_SUCCESS, findCandidateWithSocketConnection(&socketConnection1, &candidateList, NULL));

    EXPECT_EQ(STATUS_SUCCESS, findCandidateWithSocketConnection(&socketConnection1, &candidateList, &pIceCandidate));
    // nothing is found when candidate list is empty
    EXPECT_EQ(NULL, pIceCandidate);

    candidateInList.pSocketConnection = &socketConnection1;
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(&candidateList, (UINT64) &candidateInList));

    EXPECT_EQ(STATUS_SUCCESS, findCandidateWithSocketConnection(&socketConnection2, &candidateList, &pIceCandidate));
    // no matching socket connection
    EXPECT_EQ(NULL, pIceCandidate);

    EXPECT_EQ(STATUS_SUCCESS, findCandidateWithSocketConnection(&socketConnection1, &candidateList, &pIceCandidate));
    // found matching socket connection
    EXPECT_EQ(&candidateInList, pIceCandidate);

    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(&candidateList, FALSE));
}

TEST_F(IceFunctionalityTest, IceAgentCreateIceCandidatePairsUnitTest)
{
    IceAgent iceAgent;
    IceCandidate localCandidate1, localCandidate2;
    IceCandidate remoteCandidate1, remoteCandidate2, remoteCandidate3;
    UINT32 iceCandidateCount = 0;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;

    MEMSET(&iceAgent, 0x00, SIZEOF(IceAgent));
    MEMSET(&localCandidate1, 0x00, SIZEOF(IceCandidate));
    MEMSET(&localCandidate2, 0x00, SIZEOF(IceCandidate));
    localCandidate1.state = ICE_CANDIDATE_STATE_VALID;
    localCandidate2.state = ICE_CANDIDATE_STATE_VALID;
    localCandidate1.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
    localCandidate2.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV6;
    MEMSET(&remoteCandidate1, 0x00, SIZEOF(IceCandidate));
    MEMSET(&remoteCandidate2, 0x00, SIZEOF(IceCandidate));
    MEMSET(&remoteCandidate3, 0x00, SIZEOF(IceCandidate));
    remoteCandidate1.state = ICE_CANDIDATE_STATE_VALID;
    remoteCandidate2.state = ICE_CANDIDATE_STATE_VALID;
    remoteCandidate3.state = ICE_CANDIDATE_STATE_VALID;
    remoteCandidate1.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV6;
    remoteCandidate2.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV6;
    remoteCandidate3.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV6;
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.localCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.remoteCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.iceCandidatePairs));

    EXPECT_NE(STATUS_SUCCESS, createIceCandidatePairs(NULL, NULL, FALSE));
    EXPECT_NE(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, NULL, FALSE));
    EXPECT_NE(STATUS_SUCCESS, createIceCandidatePairs(NULL, &localCandidate1, FALSE));

    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.localCandidates, (UINT64) &localCandidate1));
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &localCandidate1, FALSE));
    // no remote candidate to form pair with
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    EXPECT_EQ(0, iceCandidateCount);

    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.remoteCandidates, (UINT64) &remoteCandidate1));
    remoteCandidate1.state = ICE_CANDIDATE_STATE_NEW;
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &remoteCandidate1, TRUE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    // candidate has to be in ICE_CANDIDATE_STATE_VALID to form pair
    EXPECT_EQ(0, iceCandidateCount);

    remoteCandidate1.state = ICE_CANDIDATE_STATE_VALID;
    localCandidate1.state = ICE_CANDIDATE_STATE_NEW;
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &remoteCandidate1, TRUE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    // candidate has to be in ICE_CANDIDATE_STATE_VALID to form pair
    EXPECT_EQ(0, iceCandidateCount);

    remoteCandidate1.state = ICE_CANDIDATE_STATE_VALID;
    localCandidate1.state = ICE_CANDIDATE_STATE_VALID;
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &remoteCandidate1, TRUE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    // candidate has to be the same socket family type
    EXPECT_EQ(0, iceCandidateCount);

    remoteCandidate1.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &remoteCandidate1, TRUE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    // both candidate are valid now. Ice candidate pair should be created
    EXPECT_EQ(1, iceCandidateCount);
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.iceCandidatePairs, &pCurNode));
    pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
    EXPECT_EQ(&localCandidate1, pIceCandidatePair->local);
    EXPECT_EQ(&remoteCandidate1, pIceCandidatePair->remote);

    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.localCandidates, (UINT64) &localCandidate2));
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &localCandidate2, FALSE));
    // 1 local ip4 & 1 local ip6 vs 1 remote ip4, thus 1 pair
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    EXPECT_EQ(1, iceCandidateCount);

    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.remoteCandidates, (UINT64) &remoteCandidate2));
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &remoteCandidate2, TRUE));
    // 1 local ip4 & 1 local ip6 vs 1 remote ip4 & 1 remote ip6, thus 2 pairs
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    EXPECT_EQ(2, iceCandidateCount);

    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.remoteCandidates, (UINT64) &remoteCandidate3));
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &remoteCandidate3, TRUE));
    // 1 local ip4 & 1 local ip6 vs 1 remote ip4 & 2 remote ip6, thus 3 pairs
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    EXPECT_EQ(3, iceCandidateCount);

    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.localCandidates, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.remoteCandidates, FALSE));

    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.localCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.remoteCandidates));

    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        CHK_LOG_ERR(freeIceCandidatePair(&pIceCandidatePair));
    }
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.iceCandidatePairs));
}

TEST_F(IceFunctionalityTest, IceAgentPruneUnconnectedIceCandidatePairUnitTest)
{
    IceAgent iceAgent;
    UINT32 i, iceCandidateCount = 0;
    PIceCandidatePair iceCandidatePairs[5];
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;

    MEMSET(&iceAgent, 0x00, SIZEOF(IceAgent));
    doubleListCreate(&iceAgent.iceCandidatePairs);

    EXPECT_NE(STATUS_SUCCESS, pruneUnconnectedIceCandidatePair(NULL));
    // candidate pair count can be 0
    EXPECT_EQ(STATUS_SUCCESS, pruneUnconnectedIceCandidatePair(&iceAgent));

    for (i = 0; i < 5; ++i) {
        iceCandidatePairs[i] = (PIceCandidatePair) MEMCALLOC(1, SIZEOF(IceCandidatePair));
        iceCandidatePairs[i]->priority = i * 100;
        iceCandidatePairs[i]->state = (ICE_CANDIDATE_PAIR_STATE) i;
        EXPECT_EQ(STATUS_SUCCESS, createTransactionIdStore(DEFAULT_MAX_STORED_TRANSACTION_ID_COUNT, &iceCandidatePairs[i]->pTransactionIdStore));
        EXPECT_EQ(STATUS_SUCCESS, insertIceCandidatePair(iceAgent.iceCandidatePairs, iceCandidatePairs[i]));
    }

    EXPECT_EQ(STATUS_SUCCESS, pruneUnconnectedIceCandidatePair(&iceAgent));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetNodeCount(iceAgent.iceCandidatePairs, &iceCandidateCount));
    EXPECT_EQ(1, iceCandidateCount);
    // candidate pair at index 3 is in state ICE_CANDIDATE_PAIR_STATE_SUCCEEDED.
    // only candidate pair with state ICE_CANDIDATE_PAIR_STATE_SUCCEEDED wont get deleted
    doubleListGetHeadNode(iceAgent.iceCandidatePairs, &pCurNode);
    pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
    EXPECT_EQ(300, pIceCandidatePair->priority);

    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        CHK_LOG_ERR(freeIceCandidatePair(&pIceCandidatePair));
    }
    EXPECT_EQ(STATUS_SUCCESS, doubleListClear(iceAgent.iceCandidatePairs, FALSE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.iceCandidatePairs));
}

// A Binding success response on a candidate pair is discarded without MESSAGE-INTEGRITY (RFC 8489 section 9.1.4)
TEST_F(IceFunctionalityTest, bindingResponseWithoutMessageIntegrityIsDiscarded)
{
    IceAgent iceAgent;
    IceCandidate localCandidate, remoteCandidate;
    SocketConnection socketConnection;
    BYTE transactionId[STUN_TRANSACTION_ID_LEN] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    UINT32 size;
    PCHAR remotePassword = (PCHAR) "remotePassword";
    PStunPacket pResponse = NULL;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;
    PSocketConnection pSocketConnectionToShutdown = NULL;

    MEMSET(&iceAgent, 0x00, SIZEOF(IceAgent));
    MEMSET(&localCandidate, 0x00, SIZEOF(IceCandidate));
    MEMSET(&socketConnection, 0x00, SIZEOF(SocketConnection));
    STRCPY(iceAgent.remotePassword, remotePassword);
    localCandidate.state = ICE_CANDIDATE_STATE_VALID;
    localCandidate.iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
    localCandidate.ipAddress.family = KVS_IP_FAMILY_TYPE_IPV4;
    localCandidate.ipAddress.address[0] = 127;
    localCandidate.ipAddress.address[3] = 1;
    localCandidate.ipAddress.port = htons(10000);
    remoteCandidate = localCandidate;
    remoteCandidate.ipAddress.port = htons(10001);
    localCandidate.pSocketConnection = &socketConnection;
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.localCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.remoteCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.localCandidates, (UINT64) &localCandidate));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.remoteCandidates, (UINT64) &remoteCandidate));
    EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &remoteCandidate, TRUE));
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.iceCandidatePairs, &pCurNode));
    ASSERT_TRUE(pCurNode != NULL);
    pIceCandidatePair = (PIceCandidatePair) pCurNode->data;

    // Set up the check once: the discarded response must leave it pending for the second one
    pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS;
    transactionIdStoreInsert(pIceCandidatePair->pTransactionIdStore, transactionId);

    // Without MESSAGE-INTEGRITY first, then with it: only the second one makes the pair succeed
    for (BOOL withIntegrity : {FALSE, TRUE}) {
        EXPECT_EQ(STATUS_SUCCESS, createStunPacket(STUN_PACKET_TYPE_BINDING_RESPONSE_SUCCESS, transactionId, &pResponse));
        EXPECT_EQ(STATUS_SUCCESS, appendStunAddressAttribute(pResponse, STUN_ATTRIBUTE_TYPE_XOR_MAPPED_ADDRESS, &localCandidate.ipAddress));
        size = SIZEOF(buffer);
        EXPECT_EQ(STATUS_SUCCESS,
                  iceUtilsPackageStunPacket(pResponse, withIntegrity ? (PBYTE) remotePassword : NULL,
                                            withIntegrity ? (UINT32) STRLEN(remotePassword) : 0, buffer, &size));
        EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pResponse));

        handleStunPacket(&iceAgent, buffer, size, &socketConnection, &remoteCandidate.ipAddress, NULL, &pSocketConnectionToShutdown);
        EXPECT_EQ(withIntegrity ? ICE_CANDIDATE_PAIR_STATE_SUCCEEDED : ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS, pIceCandidatePair->state)
            << (withIntegrity ? "with" : "without") << " MESSAGE-INTEGRITY";
    }

    EXPECT_EQ(STATUS_SUCCESS, freeIceCandidatePair(&pIceCandidatePair));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.remoteCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.localCandidates));
}

// A STUN send that fails on a socket that stays open loses one packet, as the network can. The pair being checked stays in
// progress, so a check from the peer still finds it. The pair in use stays succeeded, so the media goes out. An error that is
// not a send error, or a send error that closes the socket, still fails the pair.
TEST_F(IceFunctionalityTest, sendErrorOnOpenSocketKeepsCandidatePair)
{
    if (!SendtoFailureInjection::isSupported()) {
        GTEST_SKIP() << "sendto() failures are injected on Linux only";
    }

    IceAgent iceAgent;
    IceCandidate localCandidate, remoteCandidates[2];
    KvsIpAddress localhost;
    PSocketConnection pSocketConnection = NULL;
    PStunPacket pBindingRequest = NULL, pBindingIndication = NULL;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL, pInUse = NULL, pChecked = NULL, pFound = NULL;
    PCHAR remotePassword = (PCHAR) "remotePassword";
    BYTE media[100] = {0};
    UINT32 i;

    MEMSET(&iceAgent, 0x00, SIZEOF(IceAgent));
    MEMSET(&localCandidate, 0x00, SIZEOF(IceCandidate));
    MEMSET(&localhost, 0x00, SIZEOF(KvsIpAddress));
    iceAgent.lock = MUTEX_CREATE(TRUE);
    localhost.family = KVS_IP_FAMILY_TYPE_IPV4;
    localhost.address[0] = 127;
    localhost.address[3] = 1;
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSocketConnection));

    localCandidate.state = ICE_CANDIDATE_STATE_VALID;
    localCandidate.iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
    localCandidate.ipAddress = pSocketConnection->hostIpAddr;
    localCandidate.pSocketConnection = pSocketConnection;
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.localCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.remoteCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.localCandidates, (UINT64) &localCandidate));
    for (i = 0; i < ARRAY_SIZE(remoteCandidates); i++) {
        remoteCandidates[i] = localCandidate;
        remoteCandidates[i].isRemote = TRUE;
        remoteCandidates[i].pSocketConnection = NULL;
        remoteCandidates[i].ipAddress.port = htons(9000 + i);
        EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(iceAgent.remoteCandidates, (UINT64) &remoteCandidates[i]));
        EXPECT_EQ(STATUS_SUCCESS, createIceCandidatePairs(&iceAgent, &remoteCandidates[i], TRUE));
    }
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;
        if (pIceCandidatePair->remote == &remoteCandidates[0]) {
            pInUse = pIceCandidatePair;
        } else {
            pChecked = pIceCandidatePair;
        }
    }
    ASSERT_TRUE(pInUse != NULL && pChecked != NULL);
    pInUse->state = ICE_CANDIDATE_PAIR_STATE_SUCCEEDED;
    iceAgent.pDataSendingIceCandidatePair = pInUse;
    pChecked->state = ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS;
    EXPECT_EQ(STATUS_SUCCESS, createStunPacket(STUN_PACKET_TYPE_BINDING_REQUEST, NULL, &pBindingRequest));
    EXPECT_EQ(STATUS_SUCCESS, createStunPacket(STUN_PACKET_TYPE_BINDING_INDICATION, NULL, &pBindingIndication));

    // A connectivity check fails to send, with the EPERM that a netfilter drop gives
    {
        SendtoFailureInjection injection(pSocketConnection->localSocket, EPERM, 1);
        EXPECT_EQ(STATUS_SUCCESS,
                  iceAgentSendStunPacket(pBindingRequest, (PBYTE) remotePassword, (UINT32) STRLEN(remotePassword), &iceAgent, &localCandidate,
                                         &pChecked->remote->ipAddress));
        EXPECT_EQ(1, injection.failedSends());
    }
    EXPECT_EQ(ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS, pChecked->state);
    // A check from the peer still finds the pair, to trigger a check back
    EXPECT_EQ(STATUS_SUCCESS,
              findIceCandidatePairWithLocalSocketConnectionAndRemoteAddr(&iceAgent, pSocketConnection, &pChecked->remote->ipAddress, TRUE, &pFound));
    EXPECT_EQ(pChecked, pFound);

    // A keep-alive on the pair in use fails to send, as with a sendto() ENETUNREACH while the route is gone
    {
        SendtoFailureInjection injection(pSocketConnection->localSocket, ENETUNREACH, 1);
        EXPECT_EQ(STATUS_SUCCESS, iceAgentSendStunPacket(pBindingIndication, NULL, 0, &iceAgent, &localCandidate, &pInUse->remote->ipAddress));
        EXPECT_EQ(1, injection.failedSends());
    }
    EXPECT_EQ(ICE_CANDIDATE_PAIR_STATE_SUCCEEDED, pInUse->state);
    // The next media packet goes out
    EXPECT_EQ(STATUS_SUCCESS, iceAgentSendPacket(&iceAgent, media, SIZEOF(media)));
    EXPECT_NE(0, pInUse->lastDataSentTime);

    // A check to an unreachable remote candidate fails with EHOSTUNREACH. The socket stays open, so the pair in use still sends.
    pInUse->lastDataSentTime = 0;
    {
        SendtoFailureInjection injection(pSocketConnection->localSocket, EHOSTUNREACH, 1);
        EXPECT_EQ(STATUS_SUCCESS,
                  iceAgentSendStunPacket(pBindingRequest, (PBYTE) remotePassword, (UINT32) STRLEN(remotePassword), &iceAgent, &localCandidate,
                                         &pChecked->remote->ipAddress));
        EXPECT_EQ(1, injection.failedSends());
    }
    EXPECT_FALSE(socketConnectionIsClosed(pSocketConnection));
    EXPECT_EQ(ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS, pChecked->state);
    EXPECT_EQ(STATUS_SUCCESS, iceAgentSendPacket(&iceAgent, media, SIZEOF(media)));
    EXPECT_NE(0, pInUse->lastDataSentTime);

    // An error that is not a send error still fails the pair. A relayed candidate with no TURN connection fails with
    // STATUS_INVALID_ARG before it sends.
    localCandidate.iceCandidateType = ICE_CANDIDATE_TYPE_RELAYED;
    EXPECT_EQ(STATUS_SUCCESS,
              iceAgentSendStunPacket(pBindingRequest, (PBYTE) remotePassword, (UINT32) STRLEN(remotePassword), &iceAgent, &localCandidate,
                                     &pChecked->remote->ipAddress));
    EXPECT_EQ(ICE_CANDIDATE_PAIR_STATE_FAILED, pChecked->state);
    localCandidate.iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
    pChecked->state = ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS;

    // An error that closes the socket still fails the pair
    {
        SendtoFailureInjection injection(pSocketConnection->localSocket, EBADF, 1);
        EXPECT_EQ(STATUS_SUCCESS,
                  iceAgentSendStunPacket(pBindingRequest, (PBYTE) remotePassword, (UINT32) STRLEN(remotePassword), &iceAgent, &localCandidate,
                                         &pChecked->remote->ipAddress));
        EXPECT_EQ(1, injection.failedSends());
    }
    EXPECT_TRUE(socketConnectionIsClosed(pSocketConnection));
    EXPECT_EQ(ICE_CANDIDATE_PAIR_STATE_FAILED, pChecked->state);

    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(iceAgent.iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;
        EXPECT_EQ(STATUS_SUCCESS, freeIceCandidatePair(&pIceCandidatePair));
    }
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.iceCandidatePairs));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.remoteCandidates));
    EXPECT_EQ(STATUS_SUCCESS, doubleListFree(iceAgent.localCandidates));
    EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pBindingRequest));
    EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pBindingIndication));
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pSocketConnection));
    MUTEX_FREE(iceAgent.lock);
}

TEST_F(IceFunctionalityTest, IceAgentCandidateGatheringTest)
{
    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    typedef struct {
        std::vector<std::string> list;
        std::mutex lock;
    } CandidateList;

    PIceAgent pIceAgent = NULL;
    CHAR localIceUfrag[LOCAL_ICE_UFRAG_LEN + 1];
    CHAR localIcePwd[LOCAL_ICE_PWD_LEN + 1];
    RtcConfiguration configuration;
    IceAgentCallbacks iceAgentCallbacks;
    PConnectionListener pConnectionListener = NULL;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    BOOL foundHostCandidate = FALSE, foundSrflxCandidate = FALSE, foundRelayCandidate = FALSE;
    CandidateList candidateList;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(localIceUfrag, 0x00, SIZEOF(localIceUfrag));
    MEMSET(localIcePwd, 0x00, SIZEOF(localIcePwd));
    MEMSET(&iceAgentCallbacks, 0x00, SIZEOF(IceAgentCallbacks));

    initializeSignalingClient();
    getIceServers(&configuration);

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        CandidateList* candidateList1 = (CandidateList*) customData;
        candidateList1->lock.lock();
        if (candidateStr != NULL) {
            candidateList1->list.push_back(std::string(candidateStr));
        } else {
            candidateList1->list.push_back("");
        }
        candidateList1->lock.unlock();
    };

    iceAgentCallbacks.customData = (UINT64) &candidateList;
    iceAgentCallbacks.newLocalCandidateFn = onICECandidateHdlr;

    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIceUfrag, LOCAL_ICE_UFRAG_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIcePwd, LOCAL_ICE_PWD_LEN));
    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS,
              createIceAgent(localIceUfrag, localIcePwd, &iceAgentCallbacks, &configuration, timerQueueHandle, pConnectionListener, &pIceAgent));

    EXPECT_EQ(STATUS_SUCCESS, iceAgentStartGathering(pIceAgent));

    THREAD_SLEEP(KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT + 2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    // newLocalCandidateFn should've returned null in its last invocation, which was converted to empty string
    candidateList.lock.lock();
    EXPECT_TRUE(candidateList.list[candidateList.list.size() - 1].empty());

    for (std::vector<std::string>::iterator it = candidateList.list.begin(); it != candidateList.list.end(); ++it) {
        std::string candidateStr = *it;
        if (candidateStr.find(std::string(SDP_CANDIDATE_TYPE_HOST)) != std::string::npos) {
            foundHostCandidate = TRUE;
        } else if (candidateStr.find(std::string(SDP_CANDIDATE_TYPE_SERFLX)) != std::string::npos) {
            foundSrflxCandidate = TRUE;
        } else if (candidateStr.find(std::string(SDP_CANDIDATE_TYPE_RELAY)) != std::string::npos) {
            foundRelayCandidate = TRUE;
        }
    }
    candidateList.lock.unlock();

    EXPECT_TRUE(foundHostCandidate && foundSrflxCandidate && foundRelayCandidate);
    EXPECT_EQ(STATUS_SUCCESS, iceAgentShutdown(pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueShutdown(timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, freeIceAgent(&pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueFree(&timerQueueHandle));

    deinitializeSignalingClient();
}

TEST_F(IceFunctionalityTest, IceAgentGovCloudStunsCandidateGatheringTest)
{
    typedef struct {
        std::vector<std::string> list;
        std::mutex lock;
    } CandidateList;

    PIceAgent pIceAgent = NULL;
    CHAR localIceUfrag[LOCAL_ICE_UFRAG_LEN + 1];
    CHAR localIcePwd[LOCAL_ICE_PWD_LEN + 1];
    RtcConfiguration configuration;
    IceAgentCallbacks iceAgentCallbacks;
    PConnectionListener pConnectionListener = NULL;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    BOOL foundHostCandidate = FALSE, foundSrflxCandidate = FALSE, foundRelayCandidate = FALSE;
    CandidateList candidateList;
    PCHAR pGovCloudRegion = (PCHAR) "us-gov-west-1";

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(localIceUfrag, 0x00, SIZEOF(localIceUfrag));
    MEMSET(localIcePwd, 0x00, SIZEOF(localIcePwd));
    MEMSET(&iceAgentCallbacks, 0x00, SIZEOF(IceAgentCallbacks));

    // This uses the public GovCloud STUNS endpoint directly and does not require signaling or AWS credentials.
    SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUNS_URL, pGovCloudRegion, KINESIS_VIDEO_STUN_URL_POSTFIX);

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        CandidateList* candidateList1 = (CandidateList*) customData;
        std::lock_guard<std::mutex> lock(candidateList1->lock);
        candidateList1->list.push_back(candidateStr != NULL ? std::string(candidateStr) : std::string(""));
    };

    iceAgentCallbacks.customData = (UINT64) &candidateList;
    iceAgentCallbacks.newLocalCandidateFn = onICECandidateHdlr;

    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIceUfrag, LOCAL_ICE_UFRAG_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIcePwd, LOCAL_ICE_PWD_LEN));
    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS,
              createIceAgent(localIceUfrag, localIcePwd, &iceAgentCallbacks, &configuration, timerQueueHandle, pConnectionListener, &pIceAgent));

    EXPECT_EQ(STATUS_SUCCESS, iceAgentStartGathering(pIceAgent));

    THREAD_SLEEP(KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT + 2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    {
        std::lock_guard<std::mutex> lock(candidateList.lock);
        EXPECT_FALSE(candidateList.list.empty());
        if (!candidateList.list.empty()) {
            // newLocalCandidateFn should return NULL in its last invocation, which we convert to an empty string.
            EXPECT_TRUE(candidateList.list.back().empty());

            for (std::vector<std::string>::iterator it = candidateList.list.begin(); it != candidateList.list.end(); ++it) {
                std::string candidateStr = *it;
                if (candidateStr.find(std::string(SDP_CANDIDATE_TYPE_HOST)) != std::string::npos) {
                    foundHostCandidate = TRUE;
                } else if (candidateStr.find(std::string(SDP_CANDIDATE_TYPE_SERFLX)) != std::string::npos) {
                    foundSrflxCandidate = TRUE;
                } else if (candidateStr.find(std::string(SDP_CANDIDATE_TYPE_RELAY)) != std::string::npos) {
                    foundRelayCandidate = TRUE;
                }
            }
        }
    }

    EXPECT_TRUE(foundHostCandidate);
    EXPECT_TRUE(foundSrflxCandidate);
    EXPECT_FALSE(foundRelayCandidate);
    EXPECT_EQ(STATUS_SUCCESS, iceAgentShutdown(pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueShutdown(timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, freeIceAgent(&pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueFree(&timerQueueHandle));
}

// Local STUN server that answers the first binding request from each source only after a delay.
typedef struct {
    KvsIpAddress srcAddr;
    BYTE firstTransactionId[STUN_TRANSACTION_ID_LEN];
    UINT32 requestCount;
    BOOL sameTransactionId;
    UINT64 firstRequestTime;
    BOOL replied;
} SlowStunSource;

typedef struct {
    std::mutex lock;
    std::map<std::string, SlowStunSource> sources;
} SlowStunServer;

static STATUS slowStunServerOnData(UINT64 customData, PSocketConnection pSocketConnection, PBYTE pBuffer, UINT32 bufferLen, PKvsIpAddress pSrc,
                                   PKvsIpAddress pDest)
{
    UNUSED_PARAM(pSocketConnection);
    UNUSED_PARAM(pDest);
    SlowStunServer* pServer = (SlowStunServer*) customData;
    CHAR ipAddrStr[KVS_IP_ADDRESS_STRING_BUFFER_LEN];

    if (pSrc == NULL || bufferLen < STUN_HEADER_LEN || getInt16(*(PINT16) pBuffer) != STUN_PACKET_TYPE_BINDING_REQUEST) {
        return STATUS_SUCCESS;
    }

    getIpAddrStr(pSrc, ipAddrStr, ARRAY_SIZE(ipAddrStr));
    std::string key = std::string(ipAddrStr) + ":" + std::to_string((UINT16) getInt16(pSrc->port));

    std::lock_guard<std::mutex> lock(pServer->lock);
    std::map<std::string, SlowStunSource>::iterator it = pServer->sources.find(key);
    if (it == pServer->sources.end()) {
        SlowStunSource source;
        MEMSET(&source, 0x00, SIZEOF(SlowStunSource));
        source.srcAddr = *pSrc;
        MEMCPY(source.firstTransactionId, pBuffer + STUN_PACKET_TRANSACTION_ID_OFFSET, STUN_TRANSACTION_ID_LEN);
        source.requestCount = 1;
        source.sameTransactionId = TRUE;
        source.firstRequestTime = GETTIME();
        pServer->sources[key] = source;
    } else {
        it->second.requestCount++;
        if (MEMCMP(it->second.firstTransactionId, pBuffer + STUN_PACKET_TRANSACTION_ID_OFFSET, STUN_TRANSACTION_ID_LEN) != 0) {
            it->second.sameTransactionId = FALSE;
        }
    }

    return STATUS_SUCCESS;
}

// A STUN reply that arrives after many re-sends of the binding request must still resolve the srflx candidate.
TEST_F(IceFunctionalityTest, srflxCandidateResolvedWhenStunReplyOutlastsRetransmits)
{
    typedef struct {
        std::vector<std::string> list;
        std::mutex lock;
    } CandidateList;

    // Longer than 20 re-sends at the 50 ms gathering interval
    const UINT64 replyDelay = 1500 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
    KvsIpAddress localAddresses[MAX_LOCAL_NETWORK_INTERFACE_COUNT];
    UINT32 localAddressCount = ARRAY_SIZE(localAddresses), i;
    KvsIpAddress serverAddr;
    CHAR serverIpStr[KVS_IP_ADDRESS_STRING_BUFFER_LEN];
    PSocketConnection pServerSocket = NULL;
    PConnectionListener pServerListener = NULL;
    SlowStunServer server;
    std::atomic<bool> stopReplier(false);
    PRtcIceServerDiagnostics pServerDiagnostics = NULL;
    UINT64 srflxCount = 0, resolvedCount = 0;
    PDoubleListNode pCurNode = NULL;
    PIceCandidate pCandidate = NULL;
    PIceAgent pIceAgent = NULL;
    CHAR localIceUfrag[LOCAL_ICE_UFRAG_LEN + 1];
    CHAR localIcePwd[LOCAL_ICE_PWD_LEN + 1];
    RtcConfiguration configuration;
    IceAgentCallbacks iceAgentCallbacks;
    PConnectionListener pConnectionListener = NULL;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    CandidateList candidateList;
    BOOL gatheringDone = FALSE, foundSrflxCandidate = FALSE;
    UINT64 deadline;

    // The server listens on a local non-loopback IPv4 address, so the host-candidate sockets can reach it.
    MEMSET(&serverAddr, 0x00, SIZEOF(KvsIpAddress));
    EXPECT_EQ(STATUS_SUCCESS, getLocalhostIpAddresses(localAddresses, &localAddressCount, NULL, 0));
    for (i = 0; i < localAddressCount; i++) {
        if (IS_IPV4_ADDR(&localAddresses[i])) {
            serverAddr = localAddresses[i];
            break;
        }
    }
    if (serverAddr.family != KVS_IP_FAMILY_TYPE_IPV4) {
        GTEST_SKIP() << "No local IPv4 interface";
    }
    serverAddr.port = 0;

    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pServerListener));
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerStart(pServerListener));
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &serverAddr, NULL, (UINT64) &server, slowStunServerOnData, 0,
                                     &pServerSocket));
    ATOMIC_STORE_BOOL(&pServerSocket->receiveData, TRUE);
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pServerListener, pServerSocket));

    std::thread replier([&]() {
        BYTE replyBuffer[STUN_PACKET_ALLOCATION_SIZE];
        UINT32 replyLen;
        PStunPacket pReply = NULL;

        while (!stopReplier.load()) {
            THREAD_SLEEP(20 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
            std::lock_guard<std::mutex> lock(server.lock);
            for (std::map<std::string, SlowStunSource>::iterator it = server.sources.begin(); it != server.sources.end(); ++it) {
                SlowStunSource& source = it->second;
                if (source.replied || GETTIME() < source.firstRequestTime + replyDelay) {
                    continue;
                }
                // Answer the first request: its transaction ID is the one the client must still recognize.
                replyLen = ARRAY_SIZE(replyBuffer);
                EXPECT_EQ(STATUS_SUCCESS, createStunPacket(STUN_PACKET_TYPE_BINDING_RESPONSE_SUCCESS, source.firstTransactionId, &pReply));
                EXPECT_EQ(STATUS_SUCCESS, appendStunAddressAttribute(pReply, STUN_ATTRIBUTE_TYPE_XOR_MAPPED_ADDRESS, &source.srcAddr));
                EXPECT_EQ(STATUS_SUCCESS, iceUtilsPackageStunPacket(pReply, NULL, 0, replyBuffer, &replyLen));
                EXPECT_EQ(STATUS_SUCCESS, socketConnectionSendData(pServerSocket, replyBuffer, replyLen, &source.srcAddr));
                EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pReply));
                source.replied = TRUE;
            }
        }
    });

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&iceAgentCallbacks, 0x00, SIZEOF(IceAgentCallbacks));
    MEMSET(localIceUfrag, 0x00, SIZEOF(localIceUfrag));
    MEMSET(localIcePwd, 0x00, SIZEOF(localIcePwd));

    getIpAddrStr(&serverAddr, serverIpStr, ARRAY_SIZE(serverIpStr));
    SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, "stun:%s:%u", serverIpStr, (UINT16) getInt16(pServerSocket->hostIpAddr.port));
    // Lets gathering end as soon as every srflx candidate is resolved
    configuration.kvsRtcConfiguration.iceServersFinal = TRUE;

    auto onICECandidateHdlr = [](UINT64 customData, PCHAR candidateStr) -> void {
        CandidateList* candidateList1 = (CandidateList*) customData;
        std::lock_guard<std::mutex> lock(candidateList1->lock);
        candidateList1->list.push_back(candidateStr != NULL ? std::string(candidateStr) : std::string(""));
    };
    iceAgentCallbacks.customData = (UINT64) &candidateList;
    iceAgentCallbacks.newLocalCandidateFn = onICECandidateHdlr;

    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIceUfrag, LOCAL_ICE_UFRAG_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIcePwd, LOCAL_ICE_PWD_LEN));
    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS,
              createIceAgent(localIceUfrag, localIcePwd, &iceAgentCallbacks, &configuration, timerQueueHandle, pConnectionListener, &pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, iceAgentStartGathering(pIceAgent));

    // Gathering ends early once every srflx candidate is resolved, and at the timeout otherwise.
    deadline = GETTIME() + KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT + 2 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!gatheringDone && GETTIME() < deadline) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        std::lock_guard<std::mutex> lock(candidateList.lock);
        gatheringDone = !candidateList.list.empty() && candidateList.list.back().empty();
    }
    EXPECT_TRUE(gatheringDone);

    {
        std::lock_guard<std::mutex> lock(candidateList.lock);
        for (std::vector<std::string>::iterator it = candidateList.list.begin(); it != candidateList.list.end(); ++it) {
            if (it->find(std::string(SDP_CANDIDATE_TYPE_SERFLX)) != std::string::npos) {
                foundSrflxCandidate = TRUE;
            }
        }
    }
    EXPECT_TRUE(foundSrflxCandidate);

    {
        std::lock_guard<std::mutex> lock(server.lock);
        EXPECT_FALSE(server.sources.empty());
        for (std::map<std::string, SlowStunSource>::iterator it = server.sources.begin(); it != server.sources.end(); ++it) {
            // The request was re-sent while waiting, and every re-send kept the first transaction ID.
            EXPECT_GT(it->second.requestCount, 1u) << it->first;
            EXPECT_TRUE(it->second.sameTransactionId) << it->first;
        }
    }

    // Each srflx candidate counts as one request. Each resolved one counts as one response, timed from its first send.
    // Not every local interface gets an answer from the test server, so count the candidates rather than the server's sources.
    MUTEX_LOCK(pIceAgent->lock);
    EXPECT_EQ(STATUS_SUCCESS, doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    for (; pCurNode != NULL; pCurNode = pCurNode->pNext) {
        pCandidate = (PIceCandidate) pCurNode->data;
        if (pCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE) {
            srflxCount++;
            if (pCandidate->state == ICE_CANDIDATE_STATE_VALID) {
                resolvedCount++;
            }
        }
    }
    pServerDiagnostics = pIceAgent->pRtcIceServerDiagnostics[0];
    EXPECT_TRUE(pServerDiagnostics != NULL);
    if (pServerDiagnostics != NULL) {
        EXPECT_EQ(srflxCount, pServerDiagnostics->totalRequestsSent);
        EXPECT_EQ(resolvedCount, pServerDiagnostics->totalResponsesReceived);
        EXPECT_LE(replyDelay * resolvedCount, pServerDiagnostics->totalRoundTripTime);
    }
    MUTEX_UNLOCK(pIceAgent->lock);

    EXPECT_EQ(STATUS_SUCCESS, iceAgentShutdown(pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueShutdown(timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, freeIceAgent(&pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueFree(&timerQueueHandle));

    stopReplier.store(true);
    replier.join();
    EXPECT_EQ(STATUS_SUCCESS, freeConnectionListener(&pServerListener));
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pServerSocket));
}

// A Binding request needs MESSAGE-INTEGRITY and a USERNAME for the local ufrag (RFC 8445 section 7.3), checked in the order
// of RFC 8489 section 9.1.3: a missing one is a 400 even with a wrong USERNAME or MESSAGE-INTEGRITY, a wrong USERNAME a 401
// even with a wrong MESSAGE-INTEGRITY
TEST_F(IceFunctionalityTest, IceAgentDeserializeBindingRequestUnitTest)
{
    struct {
        PCHAR userName; // NULL: no USERNAME
        PCHAR password; // NULL: no MESSAGE-INTEGRITY
        STATUS expected;
        UINT16 errorCode;
    } cases[] = {
        {(PCHAR) "local:remote", (PCHAR) "localPassword", STATUS_SUCCESS, 0},
        {(PCHAR) "local:remote", NULL, STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND, 400},
        {NULL, (PCHAR) "localPassword", STATUS_STUN_USERNAME_NOT_FOUND, 400},
        {NULL, (PCHAR) "otherPassword", STATUS_STUN_USERNAME_NOT_FOUND, 400},
        {NULL, NULL, STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND, 400},
        {(PCHAR) "other:remote", (PCHAR) "localPassword", STATUS_STUN_USERNAME_MISMATCH, 401},
        {(PCHAR) "localx:remote", (PCHAR) "localPassword", STATUS_STUN_USERNAME_MISMATCH, 401},
        {(PCHAR) "loc:remote", (PCHAR) "localPassword", STATUS_STUN_USERNAME_MISMATCH, 401},
        {(PCHAR) "local", (PCHAR) "localPassword", STATUS_STUN_USERNAME_MISMATCH, 401},
        {(PCHAR) "other:remote", (PCHAR) "otherPassword", STATUS_STUN_USERNAME_MISMATCH, 401},
        {(PCHAR) "local:remote", (PCHAR) "otherPassword", STATUS_STUN_MESSAGE_INTEGRITY_MISMATCH, 401},
    };
    BYTE transactionId[STUN_TRANSACTION_ID_LEN] = {0};
    PBYTE pBuffer = NULL;
    UINT32 size;
    PStunPacket pRequest = NULL, pParsed = NULL;
    STATUS status;

    for (auto& c : cases) {
        EXPECT_EQ(STATUS_SUCCESS, createStunPacket(STUN_PACKET_TYPE_BINDING_REQUEST, transactionId, &pRequest));
        if (c.userName != NULL) {
            EXPECT_EQ(STATUS_SUCCESS, appendStunUsernameAttribute(pRequest, c.userName));
        }
        EXPECT_EQ(
            STATUS_SUCCESS,
            serializeStunPacket(pRequest, (PBYTE) c.password, c.password == NULL ? 0 : STRLEN(c.password), c.password != NULL, TRUE, NULL, &size));
        ASSERT_TRUE(NULL != (pBuffer = (PBYTE) MEMALLOC(size)));
        EXPECT_EQ(
            STATUS_SUCCESS,
            serializeStunPacket(pRequest, (PBYTE) c.password, c.password == NULL ? 0 : STRLEN(c.password), c.password != NULL, TRUE, pBuffer, &size));

        status = iceAgentDeserializeBindingRequest(pBuffer, size, (PCHAR) "local", (PCHAR) "localPassword", &pParsed);
        EXPECT_EQ(c.expected, status) << (c.userName == NULL ? "no USERNAME" : c.userName) << ", "
                                      << (c.password == NULL ? "no MESSAGE-INTEGRITY" : c.password);
        EXPECT_EQ(c.errorCode, iceAgentGetBindingErrorCode(status));
        EXPECT_EQ(STATUS_SUCCEEDED(status), pParsed != NULL);

        // A malformed request gets no response
        if (c.expected == STATUS_SUCCESS) {
            EXPECT_EQ(0,
                      iceAgentGetBindingErrorCode(
                          iceAgentDeserializeBindingRequest(pBuffer, size - 1, (PCHAR) "local", (PCHAR) "localPassword", &pParsed)));
        }

        freeStunPacket(&pParsed);
        freeStunPacket(&pRequest);
        SAFE_MEMFREE(pBuffer);
    }
}

// The error response carries ERROR-CODE and the request's transaction ID, and no MESSAGE-INTEGRITY or USERNAME (RFC 8489
// section 9.1.3)
TEST_F(IceFunctionalityTest, IceAgentCreateBindingErrorResponseUnitTest)
{
    BYTE transactionId[STUN_TRANSACTION_ID_LEN] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    UINT32 size;
    UINT16 errorCodes[] = {STUN_ERROR_BAD_REQUEST, STUN_ERROR_UNAUTHORIZED};
    PStunPacket pResponse = NULL, pParsed = NULL;
    PStunAttributeHeader pAttribute = NULL;

    EXPECT_EQ(STATUS_INVALID_ARG, iceAgentCreateBindingErrorResponse(transactionId, 403, &pResponse));
    EXPECT_TRUE(pResponse == NULL);

    for (UINT16 errorCode : errorCodes) {
        EXPECT_EQ(STATUS_SUCCESS, iceAgentCreateBindingErrorResponse(transactionId, errorCode, &pResponse));
        // As iceAgentSendBindingErrorResponse() sends it: no password, so no MESSAGE-INTEGRITY, and FINGERPRINT
        size = SIZEOF(buffer);
        EXPECT_EQ(STATUS_SUCCESS, iceUtilsPackageStunPacket(pResponse, NULL, 0, buffer, &size));
        EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pResponse));

        EXPECT_EQ(STATUS_SUCCESS, deserializeStunPacket(buffer, size, NULL, 0, &pParsed));
        EXPECT_EQ(STUN_PACKET_TYPE_BINDING_RESPONSE_ERROR, pParsed->header.stunMessageType);
        EXPECT_EQ(0, MEMCMP(transactionId, pParsed->header.transactionId, STUN_TRANSACTION_ID_LEN));
        EXPECT_EQ(STATUS_SUCCESS, getStunAttribute(pParsed, STUN_ATTRIBUTE_TYPE_ERROR_CODE, &pAttribute));
        ASSERT_TRUE(pAttribute != NULL);
        EXPECT_EQ(errorCode, ((PStunAttributeErrorCode) pAttribute)->errorCode);
        EXPECT_EQ(STATUS_SUCCESS, getStunAttribute(pParsed, STUN_ATTRIBUTE_TYPE_FINGERPRINT, &pAttribute));
        EXPECT_TRUE(pAttribute != NULL);
        EXPECT_EQ(STATUS_SUCCESS, getStunAttribute(pParsed, STUN_ATTRIBUTE_TYPE_MESSAGE_INTEGRITY, &pAttribute));
        EXPECT_TRUE(pAttribute == NULL);
        EXPECT_EQ(STATUS_SUCCESS, getStunAttribute(pParsed, STUN_ATTRIBUTE_TYPE_USERNAME, &pAttribute));
        EXPECT_TRUE(pAttribute == NULL);
        EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pParsed));
    }
}

// createIceAgent() skips an ICE server it cannot parse. Here the last server is a TURN URL without credentials.
// The agent is still created, with the servers that did parse.
TEST_F(IceFunctionalityTest, IceAgentSkipsIceServerThatFailsToParse)
{
    PIceAgent pIceAgent = NULL;
    CHAR localIceUfrag[LOCAL_ICE_UFRAG_LEN + 1];
    CHAR localIcePwd[LOCAL_ICE_PWD_LEN + 1];
    RtcConfiguration configuration;
    IceAgentCallbacks iceAgentCallbacks;
    PConnectionListener pConnectionListener = NULL;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(localIceUfrag, 0x00, SIZEOF(localIceUfrag));
    MEMSET(localIcePwd, 0x00, SIZEOF(localIcePwd));
    MEMSET(&iceAgentCallbacks, 0x00, SIZEOF(IceAgentCallbacks));

    STRCPY(configuration.iceServers[0].urls, "stun:127.0.0.1:3478");
    STRCPY(configuration.iceServers[1].urls, "turn:127.0.0.1:3478");

    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIceUfrag, LOCAL_ICE_UFRAG_LEN));
    EXPECT_EQ(STATUS_SUCCESS, generateJSONSafeString(localIcePwd, LOCAL_ICE_PWD_LEN));
    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS,
              createIceAgent(localIceUfrag, localIcePwd, &iceAgentCallbacks, &configuration, timerQueueHandle, pConnectionListener, &pIceAgent));
    ASSERT_TRUE(pIceAgent != NULL);
    EXPECT_EQ(1, pIceAgent->iceServersCount);

    EXPECT_EQ(STATUS_SUCCESS, iceAgentShutdown(pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueShutdown(timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, freeIceAgent(&pIceAgent));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueFree(&timerQueueHandle));
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
