#include "WebRTCClientTestFixture.h"

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class TurnConnectionFunctionalityTest : public WebRtcClientTestBase {
    PIceConfigInfo pIceConfigInfo;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;

  public:
    PConnectionListener pConnectionListener = NULL;
    PTurnConnection pTurnConnection = NULL;
    TurnChannelData turnChannelData[DEFAULT_TURN_CHANNEL_DATA_BUFFER_SIZE];
    UINT32 turnChannelDataCount = ARRAY_SIZE(turnChannelData);
    IceServer offlineTurnServer;
    BYTE lastRequestIdByte = 0;

    static VOID setIpv4Address(PKvsIpAddress pAddress, BYTE a, BYTE b, BYTE c, BYTE d, UINT16 port)
    {
        MEMSET(pAddress, 0x00, SIZEOF(KvsIpAddress));
        pAddress->family = KVS_IP_FAMILY_TYPE_IPV4;
        pAddress->port = (UINT16) getInt16(port);
        pAddress->address[0] = a;
        pAddress->address[1] = b;
        pAddress->address[2] = c;
        pAddress->address[3] = d;
    }

    VOID initializeTestTurnConnection(KVS_SOCKET_PROTOCOL protocol = KVS_ICE_DEFAULT_TURN_PROTOCOL)
    {
        UINT32 i, j, iceConfigCount, uriCount;
        IceServer iceServers[MAX_ICE_SERVERS_COUNT];
        PIceServer pTurnServer = NULL;
        KvsIpAddress localIpInterfaces[MAX_LOCAL_NETWORK_INTERFACE_COUNT];
        UINT32 localIpInterfaceCount = ARRAY_SIZE(localIpInterfaces);
        PKvsIpAddress pTurnSocketAddr = NULL;
        PSocketConnection pTurnSocket = NULL;

        // If this failed we will not be in the Connected state, need to bail out
        ASSERT_EQ(STATUS_SUCCESS, initializeSignalingClient());

        EXPECT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfoCount(mSignalingClientHandle, &iceConfigCount));

        for (uriCount = 0, i = 0; i < iceConfigCount; i++) {
            EXPECT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfo(mSignalingClientHandle, i, &pIceConfigInfo));
            for (j = 0; j < pIceConfigInfo->uriCount; j++) {
                iceServers[uriCount].setIpFn = NULL;
                EXPECT_EQ(STATUS_SUCCESS,
                          parseIceServer(&iceServers[uriCount++], pIceConfigInfo->uris[j], pIceConfigInfo->userName, pIceConfigInfo->password));
            }
        }

        // Over UDP, use a TURN server that takes UDP
        for (i = 0; i < uriCount && pTurnServer == NULL; ++i) {
            if (iceServers[i].isTurn && (protocol != KVS_SOCKET_PROTOCOL_UDP || iceServers[i].transport == KVS_SOCKET_PROTOCOL_UDP)) {
                pTurnServer = &iceServers[i];
            }
        }

        ASSERT_TRUE(pTurnServer != NULL);
        EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
        EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));

        EXPECT_EQ(STATUS_SUCCESS, getLocalhostIpAddresses(localIpInterfaces, &localIpInterfaceCount, NULL, 0));
        for (i = 0; i < localIpInterfaceCount; ++i) {
            if (localIpInterfaces[i].family == pTurnServer->ipAddresses.ipv4Address.family && (pTurnSocketAddr == NULL || localIpInterfaces[i].isPointToPoint)) {
                pTurnSocketAddr = &localIpInterfaces[i];
            }
        }

        auto onDataHandler = [](UINT64 customData, PSocketConnection pSocketConnection, PBYTE pBuffer, UINT32 bufferLen, PKvsIpAddress pSrc,
                                PKvsIpAddress pDest) -> STATUS {
            UNUSED_PARAM(pSocketConnection);
            TurnConnectionFunctionalityTest* pTestBase = (TurnConnectionFunctionalityTest*) customData;
            pTestBase->turnChannelDataCount = ARRAY_SIZE(pTestBase->turnChannelData);
            EXPECT_EQ(STATUS_SUCCESS,
                      turnConnectionIncomingDataHandler(pTestBase->pTurnConnection, pBuffer, bufferLen, pSrc, pDest, pTestBase->turnChannelData,
                                                        &pTestBase->turnChannelDataCount));

            return STATUS_SUCCESS;
        };
        EXPECT_EQ(STATUS_SUCCESS,
                  createSocketConnection((KVS_IP_FAMILY_TYPE) pTurnServer->ipAddresses.ipv4Address.family, protocol, NULL,
                                         &pTurnServer->ipAddresses.ipv4Address, (UINT64) this, onDataHandler, 0, &pTurnSocket));
        EXPECT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pConnectionListener, pTurnSocket));
        ASSERT_EQ(STATUS_SUCCESS,
                  createTurnConnection(pTurnServer, timerQueueHandle, TURN_CONNECTION_DATA_TRANSFER_MODE_DATA_CHANNEL, protocol, NULL, pTurnSocket,
                                       pConnectionListener, KVS_IP_FAMILY_TYPE_IPV4, &pTurnConnection));
        EXPECT_EQ(STATUS_SUCCESS, connectionListenerStart(pConnectionListener));
    }

    // A TURN connection to a server at 127.0.0.1:3478 with two peers that wait on CreatePermission. It holds the
    // long-term key, as after the 401 challenge. It is never started: the tests feed it responses. The Refresh tests
    // send Refresh requests to that address, where no server listens
    VOID initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL protocol)
    {
        PSocketConnection pTurnSocket = NULL;
        KvsIpAddress peerAddress;

        MEMSET(&offlineTurnServer, 0x00, SIZEOF(IceServer));
        offlineTurnServer.isTurn = TRUE;
        offlineTurnServer.transport = protocol;
        STRCPY(offlineTurnServer.url, "turn:127.0.0.1:3478");
        STRCPY(offlineTurnServer.username, "username");
        STRCPY(offlineTurnServer.credential, "password");
        setIpv4Address(&offlineTurnServer.ipAddresses.ipv4Address, 127, 0, 0, 1, 3478);

        ASSERT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
        // A UDP socket for both protocols: creating a TCP one would connect to the server
        ASSERT_EQ(STATUS_SUCCESS,
                  createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, NULL, &offlineTurnServer.ipAddresses.ipv4Address, 0, NULL,
                                         0, &pTurnSocket));
        ASSERT_EQ(STATUS_SUCCESS,
                  createTurnConnection(&offlineTurnServer, timerQueueHandle, TURN_CONNECTION_DATA_TRANSFER_MODE_DATA_CHANNEL, protocol, NULL,
                                       pTurnSocket, NULL, KVS_IP_FAMILY_TYPE_IPV4, &pTurnConnection));

        setIpv4Address(&peerAddress, 77, 1, 1, 1, 8080);
        ASSERT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &peerAddress));
        setIpv4Address(&peerAddress, 77, 1, 1, 2, 8080);
        ASSERT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &peerAddress));
        ASSERT_EQ((UINT32) 2, pTurnConnection->turnPeerCount);

        ASSERT_EQ(STATUS_SUCCESS,
                  turnConnectionGetLongTermKey(offlineTurnServer.username, (PCHAR) "realm", offlineTurnServer.credential,
                                               pTurnConnection->longTermKey, SIZEOF(pTurnConnection->longTermKey)));
        pTurnConnection->credentialObtained = TRUE;
    }

    VOID freeOfflineTurnConnection()
    {
        // freeTurnConnection frees the TURN socket too
        EXPECT_EQ(STATUS_SUCCESS, freeTurnConnection(&pTurnConnection));
        EXPECT_EQ(STATUS_SUCCESS, timerQueueFree(&timerQueueHandle));
    }

    // Records a request to the peer as checkTurnPeerConnections does: its transaction id goes in the peer's store.
    // Each id is new and never all-zero
    VOID storeRequestId(UINT32 peerIndex, PBYTE transactionId)
    {
        MEMSET(transactionId, ++lastRequestIdByte, STUN_TRANSACTION_ID_LEN);
        transactionIdStoreInsert(pTurnConnection->turnPeerList[peerIndex].pTransactionIdStore, transactionId);
    }

    // Serializes a TURN response, with an ERROR-CODE attribute when errorCode is not 0. With sign, it carries
    // MESSAGE-INTEGRITY computed with the long-term key, as the TURN server sends it
    UINT32 packageTurnResponse(STUN_PACKET_TYPE type, PBYTE transactionId, UINT16 errorCode, BOOL sign, PBYTE pBuffer, UINT32 bufferLen)
    {
        PStunPacket pStunPacket = NULL;
        UINT32 size = bufferLen;

        EXPECT_EQ(STATUS_SUCCESS, createStunPacket(type, transactionId, &pStunPacket));
        if (errorCode != 0) {
            EXPECT_EQ(STATUS_SUCCESS, appendStunErrorCodeAttribute(pStunPacket, (PCHAR) "Error", errorCode));
        }
        EXPECT_EQ(
            STATUS_SUCCESS,
            iceUtilsPackageStunPacket(pStunPacket, sign ? pTurnConnection->longTermKey : NULL, sign ? KVS_MD5_DIGEST_LENGTH : 0, pBuffer, &size));
        EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pStunPacket));

        return size;
    }

    // Computes MESSAGE-INTEGRITY again for a serialized message that ends with it
    static STATUS resignTurnResponse(PBYTE key, PBYTE pBuffer, UINT32 size)
    {
        STATUS retStatus = STATUS_SUCCESS;
        UINT32 hmacLen = 0;

        CHK(size >= STUN_HEADER_LEN + STUN_ATTRIBUTE_HEADER_LEN + STUN_HMAC_VALUE_LEN, STATUS_INVALID_ARG);
        KVS_SHA1_HMAC(key, KVS_MD5_DIGEST_LENGTH, pBuffer, size - STUN_ATTRIBUTE_HEADER_LEN - STUN_HMAC_VALUE_LEN,
                      pBuffer + size - STUN_HMAC_VALUE_LEN, &hmacLen);

    CleanUp:
        return retStatus;
    }

    // Serializes an Allocate or Refresh success response with LIFETIME, and with XOR-RELAYED-ADDRESS when pRelayAddress
    // is not NULL. With sign, it carries MESSAGE-INTEGRITY computed with the long-term key, as the TURN server sends it
    UINT32 packageAllocationResponse(STUN_PACKET_TYPE type, PBYTE transactionId, UINT32 lifetime, PKvsIpAddress pRelayAddress, BOOL sign,
                                     PBYTE pBuffer, UINT32 bufferLen)
    {
        PStunPacket pStunPacket = NULL;
        PBYTE key = sign ? pTurnConnection->longTermKey : NULL;
        UINT32 size = 0, keyLen = sign ? KVS_MD5_DIGEST_LENGTH : 0;

        EXPECT_EQ(STATUS_SUCCESS, createStunPacket(type, transactionId, &pStunPacket));
        if (pRelayAddress != NULL) {
            // The serializer does not write XOR-RELAYED-ADDRESS, which only a TURN server sends. XOR-MAPPED-ADDRESS has the same
            // encoding (RFC 8656 section 18.5), so it is written first and gets the XOR-RELAYED-ADDRESS type below
            EXPECT_EQ(STATUS_SUCCESS, appendStunAddressAttribute(pStunPacket, STUN_ATTRIBUTE_TYPE_XOR_MAPPED_ADDRESS, pRelayAddress));
        }
        EXPECT_EQ(STATUS_SUCCESS, appendStunLifetimeAttribute(pStunPacket, lifetime));
        // Without FINGERPRINT, so MESSAGE-INTEGRITY is the last attribute. The first call gets the size
        EXPECT_EQ(STATUS_SUCCESS, serializeStunPacket(pStunPacket, key, keyLen, sign, FALSE, NULL, &size));
        if (size > bufferLen) {
            ADD_FAILURE() << "A response of " << size << " bytes does not fit in " << bufferLen << " bytes";
            EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pStunPacket));
            return 0;
        }
        EXPECT_EQ(STATUS_SUCCESS, serializeStunPacket(pStunPacket, key, keyLen, sign, FALSE, pBuffer, &size));
        EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pStunPacket));

        if (pRelayAddress != NULL) {
            // The address is the first attribute
            putInt16((PINT16) (pBuffer + STUN_HEADER_LEN), (INT16) STUN_ATTRIBUTE_TYPE_XOR_RELAYED_ADDRESS);
            if (sign) {
                EXPECT_EQ(STATUS_SUCCESS, resignTurnResponse(pTurnConnection->longTermKey, pBuffer, size));
            }
        }

        return size;
    }

    // Puts the offline connection in the state after the Allocate success: it holds an allocation that is due for a
    // Refresh, and the Refresh packet that executeCreatePermissionTurnState creates
    VOID giveOfflineTurnConnectionAnAllocation()
    {
        ASSERT_EQ(STATUS_SUCCESS, createStunPacket(STUN_PACKET_TYPE_REFRESH, NULL, &pTurnConnection->pTurnAllocationRefreshPacket));
        ASSERT_EQ(STATUS_SUCCESS,
                  appendStunLifetimeAttribute(pTurnConnection->pTurnAllocationRefreshPacket, DEFAULT_TURN_ALLOCATION_LIFETIME_SECONDS));
        ASSERT_EQ(STATUS_SUCCESS, appendStunUsernameAttribute(pTurnConnection->pTurnAllocationRefreshPacket, offlineTurnServer.username));
        ASSERT_EQ(STATUS_SUCCESS, appendStunRealmAttribute(pTurnConnection->pTurnAllocationRefreshPacket, (PCHAR) "realm"));
        ASSERT_EQ(STATUS_SUCCESS, appendStunNonceAttribute(pTurnConnection->pTurnAllocationRefreshPacket, (PBYTE) "nonce", 5));
        ATOMIC_STORE_BOOL(&pTurnConnection->hasAllocation, TRUE);
        pTurnConnection->allocationExpirationTime = GETTIME();
    }

    // The transaction id that the next Refresh request goes out with
    VOID getRefreshRequestId(PBYTE transactionId)
    {
        MEMCPY(transactionId, pTurnConnection->pTurnAllocationRefreshPacket->header.transactionId, STUN_TRANSACTION_ID_LEN);
    }

    // Passes one datagram from pSrc to the TURN connection, as the socket listener does
    STATUS feedTurnConnection(PBYTE pBuffer, UINT32 bufferLen, PKvsIpAddress pSrc)
    {
        turnChannelDataCount = ARRAY_SIZE(turnChannelData);
        return turnConnectionIncomingDataHandler(pTurnConnection, pBuffer, bufferLen, pSrc, NULL, turnChannelData, &turnChannelDataCount);
    }

    TURN_PEER_CONNECTION_STATE peerState(UINT32 peerIndex)
    {
        return pTurnConnection->turnPeerList[peerIndex].connectionState;
    }

    // Same as initializeTestTurnConnection, but corrupts the TURN credential before creating the
    // turn connection so the TURN server rejects the authenticated Allocate with 401 UNAUTHORIZED.
    VOID initializeTestTurnConnectionWithBadCredential()
    {
        UINT32 i, j, iceConfigCount, uriCount;
        IceServer iceServers[MAX_ICE_SERVERS_COUNT];
        PIceServer pTurnServer = NULL;
        KvsIpAddress localIpInterfaces[MAX_LOCAL_NETWORK_INTERFACE_COUNT];
        UINT32 localIpInterfaceCount = ARRAY_SIZE(localIpInterfaces);
        PKvsIpAddress pTurnSocketAddr = NULL;
        PSocketConnection pTurnSocket = NULL;

        ASSERT_EQ(STATUS_SUCCESS, initializeSignalingClient());

        EXPECT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfoCount(mSignalingClientHandle, &iceConfigCount));

        for (uriCount = 0, i = 0; i < iceConfigCount; i++) {
            EXPECT_EQ(STATUS_SUCCESS, signalingClientGetIceConfigInfo(mSignalingClientHandle, i, &pIceConfigInfo));
            for (j = 0; j < pIceConfigInfo->uriCount; j++) {
                iceServers[uriCount].setIpFn = NULL;
                EXPECT_EQ(STATUS_SUCCESS,
                          parseIceServer(&iceServers[uriCount++], pIceConfigInfo->uris[j], pIceConfigInfo->userName, pIceConfigInfo->password));
            }
        }

        for (i = 0; i < uriCount && pTurnServer == NULL; ++i) {
            if (iceServers[i].isTurn) {
                pTurnServer = &iceServers[i];
            }
        }

        EXPECT_TRUE(pTurnServer != NULL);

        // Corrupt the credential: keep a valid username so the server issues a nonce/realm challenge,
        // but make the password wrong so the authenticated Allocate is rejected with 401 UNAUTHORIZED.
        STRCPY(pTurnServer->credential, "this-is-an-invalid-turn-credential");

        EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
        EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));

        EXPECT_EQ(STATUS_SUCCESS, getLocalhostIpAddresses(localIpInterfaces, &localIpInterfaceCount, NULL, 0));
        for (i = 0; i < localIpInterfaceCount; ++i) {
            if (localIpInterfaces[i].family == pTurnServer->ipAddresses.ipv4Address.family && (pTurnSocketAddr == NULL || localIpInterfaces[i].isPointToPoint)) {
                pTurnSocketAddr = &localIpInterfaces[i];
            }
        }

        auto onDataHandler = [](UINT64 customData, PSocketConnection pSocketConnection, PBYTE pBuffer, UINT32 bufferLen, PKvsIpAddress pSrc,
                                PKvsIpAddress pDest) -> STATUS {
            UNUSED_PARAM(pSocketConnection);
            TurnConnectionFunctionalityTest* pTestBase = (TurnConnectionFunctionalityTest*) customData;
            pTestBase->turnChannelDataCount = ARRAY_SIZE(pTestBase->turnChannelData);
            EXPECT_EQ(STATUS_SUCCESS,
                      turnConnectionIncomingDataHandler(pTestBase->pTurnConnection, pBuffer, bufferLen, pSrc, pDest, pTestBase->turnChannelData,
                                                        &pTestBase->turnChannelDataCount));

            return STATUS_SUCCESS;
        };
        EXPECT_EQ(STATUS_SUCCESS,
                  createSocketConnection((KVS_IP_FAMILY_TYPE) pTurnServer->ipAddresses.ipv4Address.family, KVS_ICE_DEFAULT_TURN_PROTOCOL, NULL,
                                         &pTurnServer->ipAddresses.ipv4Address, (UINT64) this, onDataHandler, 0, &pTurnSocket));
        EXPECT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pConnectionListener, pTurnSocket));
        ASSERT_EQ(STATUS_SUCCESS,
                  createTurnConnection(pTurnServer, timerQueueHandle, TURN_CONNECTION_DATA_TRANSFER_MODE_DATA_CHANNEL, KVS_ICE_DEFAULT_TURN_PROTOCOL,
                                       NULL, pTurnSocket, pConnectionListener, KVS_IP_FAMILY_TYPE_IPV4, &pTurnConnection));
        EXPECT_EQ(STATUS_SUCCESS, connectionListenerStart(pConnectionListener));
    }

    VOID freeTestTurnConnection()
    {
        EXPECT_TRUE(pTurnConnection != NULL);
        EXPECT_EQ(STATUS_SUCCESS, freeConnectionListener(&pConnectionListener));
        pTurnConnection->pConnectionListener = NULL;
        EXPECT_EQ(STATUS_SUCCESS, freeTurnConnection(&pTurnConnection));
        timerQueueFree(&timerQueueHandle);
        deinitializeSignalingClient();
    }
};

TEST_F(TurnConnectionFunctionalityTest, turnConnectionReceiveRelayedAddress)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    UINT64 getRelayAddrTimeout;
    KvsIpAddress relayAddress;
    BOOL relayAddressReceived = FALSE;

    initializeTestTurnConnection();

    MEMSET(&relayAddress, 0x00, SIZEOF(KvsIpAddress));

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    getRelayAddrTimeout = GETTIME() + 3 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while ((relayAddressReceived = turnConnectionGetRelayAddress(pTurnConnection, &relayAddress)) == FALSE && GETTIME() < getRelayAddrTimeout) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_TRUE(relayAddressReceived);

    freeTestTurnConnection();
}

/*
 * turnConnectionAddPeer should skip non-routable peer addresses (which a public TURN server would
 * reject with 403 Forbidden IP): the peer is not added, turnPeerCount is unchanged, and the
 * diagnostic counter is bumped. Routable peers are added normally, and setting
 * disableNonRoutablePeersFilterForRelay turns the filter off so non-routable peers are added too.
 */
TEST_F(TurnConnectionFunctionalityTest, turnConnectionFiltersNonRoutablePeers)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    KvsIpAddress nonRoutablePeer; // 192.168.1.1 (RFC 1918 private)
    KvsIpAddress routablePeer;    // 77.1.1.1 (public)

    initializeTestTurnConnection();

    MEMSET(&nonRoutablePeer, 0x00, SIZEOF(KvsIpAddress));
    nonRoutablePeer.family = KVS_IP_FAMILY_TYPE_IPV4;
    nonRoutablePeer.port = (UINT16) getInt16(8080);
    nonRoutablePeer.address[0] = 192;
    nonRoutablePeer.address[1] = 168;
    nonRoutablePeer.address[2] = 1;
    nonRoutablePeer.address[3] = 1;

    MEMSET(&routablePeer, 0x00, SIZEOF(KvsIpAddress));
    routablePeer.family = KVS_IP_FAMILY_TYPE_IPV4;
    routablePeer.port = (UINT16) getInt16(8080);
    routablePeer.address[0] = 0x4d; // 77.1.1.1
    routablePeer.address[1] = 0x01;
    routablePeer.address[2] = 0x01;
    routablePeer.address[3] = 0x01;

    // Filter enabled by default: non-routable peer is skipped (successful no-op), not added,
    // and the diagnostic counter is incremented.
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &nonRoutablePeer));
    EXPECT_EQ((UINT32) 0, pTurnConnection->turnPeerCount);
    EXPECT_EQ((UINT32) 1, pTurnConnection->nonRoutablePeersFilteredCount);

    // A routable peer is added normally.
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &routablePeer));
    EXPECT_EQ((UINT32) 1, pTurnConnection->turnPeerCount);
    EXPECT_EQ((UINT32) 1, pTurnConnection->nonRoutablePeersFilteredCount);

    // With the filter disabled (e.g. an on-prem/LAN TURN that relays to private peers), the
    // non-routable peer is added and the counter does not change.
    pTurnConnection->disableNonRoutablePeersFilterForRelay = TRUE;
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &nonRoutablePeer));
    EXPECT_EQ((UINT32) 2, pTurnConnection->turnPeerCount);
    EXPECT_EQ((UINT32) 1, pTurnConnection->nonRoutablePeersFilteredCount);

    freeTestTurnConnection();
}

/*
 * Given a valid turn endpoint and credentials, turnConnection should successfully allocate,
 * create permission, and create channel. Then manually trigger permission refresh and allocation refresh
 */
TEST_F(TurnConnectionFunctionalityTest, turnConnectionRefreshPermissionTest)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BOOL turnReady = FALSE;
    KvsIpAddress turnPeerAddr;
    UINT64 turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;

    initializeTestTurnConnection();

    turnPeerAddr.port = (UINT16) getInt16(8080);
    turnPeerAddr.family = KVS_IP_FAMILY_TYPE_IPV4;
    turnPeerAddr.isPointToPoint = FALSE;
    /* random peer 77.1.1.1, we are not actually sending anything to it. */
    turnPeerAddr.address[0] = 0x4d;
    turnPeerAddr.address[1] = 0x01;
    turnPeerAddr.address[2] = 0x01;
    turnPeerAddr.address[3] = 0x01;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &turnPeerAddr));
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until channel is created
    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_READY) {
            turnReady = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    DLOGI("Checking if TURN_STATE_READY is set");
    EXPECT_TRUE(turnReady == TRUE);

    // modify permission expiration time to trigger refresh permission
    MUTEX_LOCK(pTurnConnection->lock);
    pTurnConnection->turnPeerList[0].permissionExpirationTime = GETTIME();
    MUTEX_UNLOCK(pTurnConnection->lock);

    // verify we are no longer in ready state.
    turnReady = FALSE;
    turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(5 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state != TURN_STATE_READY) {
            turnReady = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    //here "TRUE" actually means not in the ready state
    EXPECT_TRUE(turnReady == TRUE);

    //and now let's make sure we get back to ready
    turnReady = FALSE;
    turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;

    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_READY) {
            turnReady = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    // should be back to ready after refresh is done
    EXPECT_TRUE(turnReady == TRUE);

    // modify allocation expiration time to trigger refresh allocation
    MUTEX_LOCK(pTurnConnection->lock);
    pTurnConnection->allocationExpirationTime = GETTIME();
    MUTEX_UNLOCK(pTurnConnection->lock);

    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    // allocation should be refreshed.
    MUTEX_LOCK(pTurnConnection->lock);
    EXPECT_GE(pTurnConnection->allocationExpirationTime, GETTIME());
    MUTEX_UNLOCK(pTurnConnection->lock);

    freeTestTurnConnection();
}

/*
 * Over UDP, the connection only takes datagrams from the TURN server, and only signed CreatePermission and ChannelBind
 * responses. The real TURN server meets both: the public peer becomes ready. The server rejects the private peer with a
 * signed 403 Forbidden IP, so that peer fails at once instead of holding the connection until the state timeouts.
 */
TEST_F(TurnConnectionFunctionalityTest, turnConnectionOverUdpReachesReadyAndFailsRejectedPeer)
{
    if (!mAccessKeyIdSet) {
        GTEST_SKIP() << "Skipping: AWS credentials not set";
    }

    BOOL turnReady = FALSE;
    KvsIpAddress publicPeer, privatePeer;
    UINT64 turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;

    ASSERT_NO_FATAL_FAILURE(initializeTestTurnConnection(KVS_SOCKET_PROTOCOL_UDP));

    // Keep the private peer, which the filter would skip, so that the server answers it with 403
    pTurnConnection->disableNonRoutablePeersFilterForRelay = TRUE;
    setIpv4Address(&publicPeer, 77, 1, 1, 1, 8080);
    setIpv4Address(&privatePeer, 192, 168, 1, 1, 8080);
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &publicPeer));
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &privatePeer));
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        turnReady = pTurnConnection->state == TURN_STATE_READY;
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    EXPECT_TRUE(turnReady);
    MUTEX_LOCK(pTurnConnection->lock);
    EXPECT_EQ(TURN_PEER_CONN_STATE_READY, peerState(0));
    EXPECT_EQ(TURN_PEER_CONN_STATE_FAILED, peerState(1));
    MUTEX_UNLOCK(pTurnConnection->lock);

    freeTestTurnConnection();
}

/*
 * Regression test for the TURN 401 handling. With a stale/invalid TURN credential the server rejects the
 * authenticated Allocate with 401 UNAUTHORIZED. The connection must never reach READY, and rather than
 * retransmitting until the 5s allocation timeout it must fail fast (correlating the 401 to our authenticated
 * request by transaction id) with the specific STATUS_TURN_CONNECTION_CREDENTIALS_REJECTED status.
 */
TEST_F(TurnConnectionFunctionalityTest, turnConnectionBadCredentialFailsFast)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BOOL turnReady = FALSE, turnFailed = FALSE;
    KvsIpAddress turnPeerAddr;
    UINT64 startTime, elapsed;
    // Bound well under the 5s allocation timeout: fail-fast should trip within a couple of timer ticks.
    UINT64 failFastBudget = 3 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    // Overall wait can exceed the allocation timeout so a regression (loop-until-timeout) is still observed.
    UINT64 timeout = GETTIME() + 20 * HUNDREDS_OF_NANOS_IN_A_SECOND;

    initializeTestTurnConnectionWithBadCredential();

    turnPeerAddr.port = (UINT16) getInt16(8080);
    turnPeerAddr.family = KVS_IP_FAMILY_TYPE_IPV4;
    turnPeerAddr.isPointToPoint = FALSE;
    /* random peer 77.1.1.1, we are not actually sending anything to it. */
    turnPeerAddr.address[0] = 0x4d;
    turnPeerAddr.address[1] = 0x01;
    turnPeerAddr.address[2] = 0x01;
    turnPeerAddr.address[3] = 0x01;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &turnPeerAddr));
    startTime = GETTIME();
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    while (!turnReady && !turnFailed && GETTIME() < timeout) {
        THREAD_SLEEP(50 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_READY) {
            turnReady = TRUE;
        } else if (pTurnConnection->state == TURN_STATE_FAILED) {
            turnFailed = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }
    elapsed = GETTIME() - startTime;

    // With a bad credential we must never become ready.
    EXPECT_FALSE(turnReady);
    // We must fail, and with the specific credential-rejection status (not a generic allocation timeout).
    EXPECT_TRUE(turnFailed);
    MUTEX_LOCK(pTurnConnection->lock);
    EXPECT_EQ(STATUS_TURN_CONNECTION_CREDENTIALS_REJECTED, pTurnConnection->errorStatus);
    MUTEX_UNLOCK(pTurnConnection->lock);
    // And it must happen fast, well before the allocation timeout would have expired.
    EXPECT_LT(elapsed, failFastBudget);

    freeTestTurnConnection();
}

TEST_F(TurnConnectionFunctionalityTest, turnConnectionShutdownCompleteBeforeTimeout)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BOOL turnReady = FALSE;
    KvsIpAddress turnPeerAddr;
    UINT64 turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;

    initializeTestTurnConnection();

    turnPeerAddr.port = (UINT16) getInt16(8080);
    turnPeerAddr.family = KVS_IP_FAMILY_TYPE_IPV4;
    turnPeerAddr.isPointToPoint = FALSE;
    /* random peer 77.1.1.1, we are not actually sending anything to it. */
    turnPeerAddr.address[0] = 0x4d;
    turnPeerAddr.address[1] = 0x01;
    turnPeerAddr.address[2] = 0x01;
    turnPeerAddr.address[3] = 0x01;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &turnPeerAddr));
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until channel is created
    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_READY) {
            turnReady = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    EXPECT_TRUE(turnReady == TRUE);
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionShutdown(pTurnConnection, KVS_ICE_TURN_CONNECTION_SHUTDOWN_TIMEOUT));

    EXPECT_TRUE(!ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation) || ATOMIC_LOAD_BOOL(&pTurnConnection->stopTurnConnection));

    freeTestTurnConnection();
}

TEST_F(TurnConnectionFunctionalityTest, turnConnectionShutdownAsync)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BOOL turnReady = FALSE;
    KvsIpAddress turnPeerAddr;
    UINT64 shutdownTimeout;
    UINT64 turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;

    initializeTestTurnConnection();

    turnPeerAddr.port = (UINT16) getInt16(8080);
    turnPeerAddr.family = KVS_IP_FAMILY_TYPE_IPV4;
    turnPeerAddr.isPointToPoint = FALSE;
    /* random peer 77.1.1.1, we are not actually sending anything to it. */
    turnPeerAddr.address[0] = 0x4d;
    turnPeerAddr.address[1] = 0x01;
    turnPeerAddr.address[2] = 0x01;
    turnPeerAddr.address[3] = 0x01;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &turnPeerAddr));
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until channel is created
    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_READY) {
            turnReady = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    EXPECT_TRUE(turnReady == TRUE);
    // return immediately
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionShutdown(pTurnConnection, 0));

    shutdownTimeout = GETTIME() + KVS_ICE_TURN_CONNECTION_SHUTDOWN_TIMEOUT;
    while (!turnConnectionIsShutdownComplete(pTurnConnection) && GETTIME() < shutdownTimeout) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_TRUE(!ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation) || ATOMIC_LOAD_BOOL(&pTurnConnection->stopTurnConnection));

    freeTestTurnConnection();
}

TEST_F(TurnConnectionFunctionalityTest, turnConnectionShutdownWithAllocationRemovesTurnSocketConnection)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BOOL doneAllocate = FALSE;
    UINT64 shutdownTimeout;
    UINT64 doneAllocateTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    PSocketConnection pTurnSocketConnection = NULL, pCurrSocketConnection = NULL;
    BOOL connectionRemovedFromListener = TRUE;
    UINT32 i;

    initializeTestTurnConnection();
    pTurnSocketConnection = pTurnConnection->pControlChannel;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until channel is created
    while (!doneAllocate && GETTIME() < doneAllocateTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_CREATE_PERMISSION) {
            doneAllocate = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    EXPECT_TRUE(doneAllocate == TRUE);
    // return immediately
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionShutdown(pTurnConnection, 0));

    shutdownTimeout = GETTIME() + 5 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!turnConnectionIsShutdownComplete(pTurnConnection) && GETTIME() < shutdownTimeout) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_TRUE(!ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation) || ATOMIC_LOAD_BOOL(&pTurnConnection->stopTurnConnection));

    MUTEX_LOCK(pTurnConnection->lock);
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnSocketConnection->connectionClosed));
    MUTEX_UNLOCK(pTurnConnection->lock);

    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    MUTEX_LOCK(pConnectionListener->lock);
    for (i = 0; connectionRemovedFromListener && i < CONNECTION_LISTENER_DEFAULT_MAX_LISTENING_CONNECTION; i++) {
        if (pConnectionListener->sockets[i] != NULL) {
            pCurrSocketConnection = pConnectionListener->sockets[i];
            connectionRemovedFromListener = (pCurrSocketConnection != pTurnSocketConnection);
        }
    }
    MUTEX_UNLOCK(pConnectionListener->lock);

    /* make sure that pTurnSocketConnection has been removed from connection listener's list */
    EXPECT_TRUE(connectionRemovedFromListener == TRUE);

    freeTestTurnConnection();
}

TEST_F(TurnConnectionFunctionalityTest, turnConnectionShutdownWithoutAllocationRemovesTurnSocketConnection)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BOOL atGetCredential = FALSE;
    UINT64 shutdownTimeout;
    UINT64 atGetCredentialTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    PSocketConnection pTurnSocketConnection = NULL, pCurrSocketConnection = NULL;
    BOOL connectionRemovedFromListener = TRUE;
    UINT32 i;

    initializeTestTurnConnection();
    pTurnSocketConnection = pTurnConnection->pControlChannel;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until get credential state
    while (!atGetCredential && GETTIME() < atGetCredentialTimeout) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_GET_CREDENTIALS) {
            atGetCredential = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    // return immediately
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionShutdown(pTurnConnection, 0));

    shutdownTimeout = GETTIME() + 5 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!turnConnectionIsShutdownComplete(pTurnConnection) && GETTIME() < shutdownTimeout) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_TRUE(!ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation) || ATOMIC_LOAD_BOOL(&pTurnConnection->stopTurnConnection));

    MUTEX_LOCK(pTurnConnection->lock);
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnSocketConnection->connectionClosed));
    MUTEX_UNLOCK(pTurnConnection->lock);

    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    MUTEX_LOCK(pConnectionListener->lock);
    for (i = 0; connectionRemovedFromListener && i < CONNECTION_LISTENER_DEFAULT_MAX_LISTENING_CONNECTION; i++) {
        if (pConnectionListener->sockets[i] != NULL) {
            pCurrSocketConnection = pConnectionListener->sockets[i];
            connectionRemovedFromListener = (pCurrSocketConnection != pTurnSocketConnection);
        }
    }
    MUTEX_UNLOCK(pConnectionListener->lock);

    /* make sure that pTurnSocketConnection has been removed from connection listener's list */
    EXPECT_TRUE(connectionRemovedFromListener == TRUE);

    freeTestTurnConnection();
}

TEST_F(TurnConnectionFunctionalityTest, turnConnectionShutdownAfterFailure)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BOOL atGetCredential = FALSE;
    UINT64 shutdownTimeout;
    UINT64 atGetCredentialTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    PSocketConnection pTurnSocketConnection = NULL, pCurrSocketConnection = NULL;
    UINT32 i;
    BOOL connectionRemovedFromListener = TRUE;

    initializeTestTurnConnection();
    pTurnSocketConnection = pTurnConnection->pControlChannel;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until get credential state
    while (!atGetCredential && GETTIME() < atGetCredentialTimeout) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_GET_CREDENTIALS) {
            atGetCredential = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    MUTEX_LOCK(pTurnConnection->lock);
    pTurnConnection->state = TURN_STATE_FAILED;
    pTurnConnection->errorStatus = STATUS_INVALID_OPERATION;
    MUTEX_UNLOCK(pTurnConnection->lock);

    shutdownTimeout = GETTIME() + 5 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!turnConnectionIsShutdownComplete(pTurnConnection) && GETTIME() < shutdownTimeout) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_TRUE(turnConnectionIsShutdownComplete(pTurnConnection));

    MUTEX_LOCK(pTurnConnection->lock);
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnSocketConnection->connectionClosed));
    MUTEX_UNLOCK(pTurnConnection->lock);

    /* select in connection timeout every 1s */
    THREAD_SLEEP(3 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    MUTEX_LOCK(pConnectionListener->lock);
    for (i = 0; connectionRemovedFromListener && i < CONNECTION_LISTENER_DEFAULT_MAX_LISTENING_CONNECTION; i++) {
        if (pConnectionListener->sockets[i] != NULL) {
            pCurrSocketConnection = pConnectionListener->sockets[i];
            connectionRemovedFromListener = (pCurrSocketConnection != pTurnSocketConnection);
        }
    }
    MUTEX_UNLOCK(pConnectionListener->lock);

    /* make sure that pTurnSocketConnection has been removed from connection listener's list */
    EXPECT_TRUE(connectionRemovedFromListener == TRUE);

    freeTestTurnConnection();
}

TEST_F(TurnConnectionFunctionalityTest, turnConnectionReceivePartialChannelMessageTest)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    // there are 3 channel messages for channel 0x4001
    BYTE channelMsg[] = {0x40, 0x01, 0x00, 0x64, 0x00, 0x01, 0x00, 0x50, 0x21, 0x12, 0xa4, 0x42, 0x42, 0x37, 0x73, 0x2f, 0x51, 0x48, 0x7a, 0x54, 0x69,
                         0x69, 0x32, 0x7a, 0x00, 0x06, 0x00, 0x09, 0x79, 0x45, 0x78, 0x55, 0x3a, 0x31, 0x63, 0x39, 0x64, 0x00, 0x00, 0x00, 0xc0, 0x57,
                         0x00, 0x04, 0x00, 0x02, 0x00, 0x00, 0x80, 0x2a, 0x00, 0x08, 0xe9, 0x60, 0x24, 0x7e, 0x0a, 0xd6, 0xc4, 0x79, 0x00, 0x25, 0x00,
                         0x00, 0x00, 0x24, 0x00, 0x04, 0x6e, 0x7f, 0x1e, 0xff, 0x00, 0x08, 0x00, 0x14, 0xe5, 0xf4, 0xfc, 0x35, 0xee, 0x7c, 0x13, 0x51,
                         0x14, 0x5d, 0xdb, 0xa7, 0xb0, 0xa7, 0xb1, 0xd4, 0x2b, 0xd3, 0x5f, 0x5b, 0x80, 0x28, 0x00, 0x04, 0x6a, 0x64, 0x06, 0x57, 0x40,
                         0x01, 0x00, 0x64, 0x00, 0x01, 0x00, 0x50, 0x21, 0x12, 0xa4, 0x42, 0x41, 0x48, 0x31, 0x46, 0x54, 0x55, 0x4b, 0x39, 0x2b, 0x61,
                         0x52, 0x32, 0x00, 0x06, 0x00, 0x09, 0x79, 0x45, 0x78, 0x55, 0x3a, 0x31, 0x63, 0x39, 0x64, 0x00, 0x00, 0x00, 0xc0, 0x57, 0x00,
                         0x04, 0x00, 0x02, 0x00, 0x00, 0x80, 0x2a, 0x00, 0x08, 0xe9, 0x60, 0x24, 0x7e, 0x0a, 0xd6, 0xc4, 0x79, 0x00, 0x25, 0x00, 0x00,
                         0x00, 0x24, 0x00, 0x04, 0x6e, 0x7f, 0x1e, 0xff, 0x00, 0x08, 0x00, 0x14, 0x9a, 0x02, 0x8e, 0x1a, 0x75, 0x41, 0x97, 0xdf, 0x3b,
                         0x7a, 0x50, 0xc7, 0x26, 0xda, 0x18, 0x85, 0x86, 0x28, 0x2c, 0xcb, 0x80, 0x28, 0x00, 0x04, 0xaf, 0xdc, 0xa8, 0x68, 0x40, 0x01,
                         0x00, 0x60, 0x00, 0x01, 0x00, 0x4c, 0x21, 0x12, 0xa4, 0x42, 0x2f, 0x77, 0x59, 0x57, 0x39, 0x4b, 0x69, 0x4a, 0x53, 0x75, 0x4b,
                         0x45, 0x00, 0x06, 0x00, 0x09, 0x79, 0x45, 0x78, 0x55, 0x3a, 0x31, 0x63, 0x39, 0x64, 0x00, 0x00, 0x00, 0xc0, 0x57, 0x00, 0x04,
                         0x00, 0x01, 0x00, 0x0a, 0x80, 0x2a, 0x00, 0x08, 0xe9, 0x60, 0x24, 0x7e, 0x0a, 0xd6, 0xc4, 0x79, 0x00, 0x24, 0x00, 0x04, 0x6e,
                         0x7e, 0x1e, 0xff, 0x00, 0x08, 0x00, 0x14, 0x3e, 0x39, 0x07, 0x98, 0xe5, 0x83, 0x14, 0x85, 0x23, 0xb3, 0x29, 0xc1, 0x92, 0x47,
                         0x45, 0x0c, 0xad, 0xdb, 0xa1, 0x6d, 0x80, 0x28, 0x00, 0x04, 0x94, 0x6c, 0x5d, 0x00};
    // breakdown of channel data in channelMsg
    BYTE channelData1[] = {
        0x40, 0x01, 0x00, 0x64, 0x00, 0x01, 0x00, 0x50, 0x21, 0x12, 0xa4, 0x42, 0x42, 0x37, 0x73, 0x2f, 0x51, 0x48, 0x7a, 0x54, 0x69,
        0x69, 0x32, 0x7a, 0x00, 0x06, 0x00, 0x09, 0x79, 0x45, 0x78, 0x55, 0x3a, 0x31, 0x63, 0x39, 0x64, 0x00, 0x00, 0x00, 0xc0, 0x57,
        0x00, 0x04, 0x00, 0x02, 0x00, 0x00, 0x80, 0x2a, 0x00, 0x08, 0xe9, 0x60, 0x24, 0x7e, 0x0a, 0xd6, 0xc4, 0x79, 0x00, 0x25, 0x00,
        0x00, 0x00, 0x24, 0x00, 0x04, 0x6e, 0x7f, 0x1e, 0xff, 0x00, 0x08, 0x00, 0x14, 0xe5, 0xf4, 0xfc, 0x35, 0xee, 0x7c, 0x13, 0x51,
        0x14, 0x5d, 0xdb, 0xa7, 0xb0, 0xa7, 0xb1, 0xd4, 0x2b, 0xd3, 0x5f, 0x5b, 0x80, 0x28, 0x00, 0x04, 0x6a, 0x64, 0x06, 0x57,
    };

    BYTE channelData2[] = {
        0x40, 0x01, 0x00, 0x64, 0x00, 0x01, 0x00, 0x50, 0x21, 0x12, 0xa4, 0x42, 0x41, 0x48, 0x31, 0x46, 0x54, 0x55, 0x4b, 0x39, 0x2b,
        0x61, 0x52, 0x32, 0x00, 0x06, 0x00, 0x09, 0x79, 0x45, 0x78, 0x55, 0x3a, 0x31, 0x63, 0x39, 0x64, 0x00, 0x00, 0x00, 0xc0, 0x57,
        0x00, 0x04, 0x00, 0x02, 0x00, 0x00, 0x80, 0x2a, 0x00, 0x08, 0xe9, 0x60, 0x24, 0x7e, 0x0a, 0xd6, 0xc4, 0x79, 0x00, 0x25, 0x00,
        0x00, 0x00, 0x24, 0x00, 0x04, 0x6e, 0x7f, 0x1e, 0xff, 0x00, 0x08, 0x00, 0x14, 0x9a, 0x02, 0x8e, 0x1a, 0x75, 0x41, 0x97, 0xdf,
        0x3b, 0x7a, 0x50, 0xc7, 0x26, 0xda, 0x18, 0x85, 0x86, 0x28, 0x2c, 0xcb, 0x80, 0x28, 0x00, 0x04, 0xaf, 0xdc, 0xa8, 0x68,
    };

    BYTE channelData3[] = {
        0x40, 0x01, 0x00, 0x60, 0x00, 0x01, 0x00, 0x4c, 0x21, 0x12, 0xa4, 0x42, 0x2f, 0x77, 0x59, 0x57, 0x39, 0x4b, 0x69, 0x4a,
        0x53, 0x75, 0x4b, 0x45, 0x00, 0x06, 0x00, 0x09, 0x79, 0x45, 0x78, 0x55, 0x3a, 0x31, 0x63, 0x39, 0x64, 0x00, 0x00, 0x00,
        0xc0, 0x57, 0x00, 0x04, 0x00, 0x01, 0x00, 0x0a, 0x80, 0x2a, 0x00, 0x08, 0xe9, 0x60, 0x24, 0x7e, 0x0a, 0xd6, 0xc4, 0x79,
        0x00, 0x24, 0x00, 0x04, 0x6e, 0x7e, 0x1e, 0xff, 0x00, 0x08, 0x00, 0x14, 0x3e, 0x39, 0x07, 0x98, 0xe5, 0x83, 0x14, 0x85,
        0x23, 0xb3, 0x29, 0xc1, 0x92, 0x47, 0x45, 0x0c, 0xad, 0xdb, 0xa1, 0x6d, 0x80, 0x28, 0x00, 0x04, 0x94, 0x6c, 0x5d, 0x00,
    };

    BOOL turnReady = FALSE;
    KvsIpAddress turnPeerAddr;
    TurnChannelData turnChannelData;
    UINT32 turnChannelDataCount = 0, dataLenProcessed = 0;
    UINT64 turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    PBYTE pCurrent = NULL;

    initializeTestTurnConnection();

    turnPeerAddr.port = (UINT16) getInt16(8080);
    turnPeerAddr.family = KVS_IP_FAMILY_TYPE_IPV4;
    turnPeerAddr.isPointToPoint = FALSE;
    /* random peer 77.1.1.1, we are not actually sending anything to it. */
    turnPeerAddr.address[0] = 0x4d;
    turnPeerAddr.address[1] = 0x01;
    turnPeerAddr.address[2] = 0x01;
    turnPeerAddr.address[3] = 0x01;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &turnPeerAddr));
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until channel is created
    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_READY) {
            turnReady = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    EXPECT_TRUE(turnReady == TRUE);

    pCurrent = channelMsg;

    EXPECT_EQ(STATUS_SUCCESS,
              turnConnectionHandleChannelDataTcpMode(pTurnConnection, pCurrent, ARRAY_SIZE(channelMsg), &turnChannelData, &turnChannelDataCount,
                                                     &dataLenProcessed));
    /* Only parse out single channel data message */
    EXPECT_EQ(turnChannelDataCount, 1);
    EXPECT_EQ(turnChannelData.size, ARRAY_SIZE(channelData1) - TURN_DATA_CHANNEL_SEND_OVERHEAD);
    EXPECT_EQ(0, MEMCMP(turnChannelData.data, channelData1 + TURN_DATA_CHANNEL_SEND_OVERHEAD, turnChannelData.size));
    pCurrent += dataLenProcessed;

    EXPECT_EQ(STATUS_SUCCESS,
              turnConnectionHandleChannelDataTcpMode(pTurnConnection, pCurrent, 20, &turnChannelData, &turnChannelDataCount, &dataLenProcessed));
    /* didnt parse out anything because not complete message was given */
    EXPECT_EQ(turnChannelDataCount, 0);
    pCurrent += dataLenProcessed;

    EXPECT_EQ(STATUS_SUCCESS,
              turnConnectionHandleChannelDataTcpMode(pTurnConnection, pCurrent, ARRAY_SIZE(channelMsg), &turnChannelData, &turnChannelDataCount,
                                                     &dataLenProcessed));
    EXPECT_EQ(turnChannelDataCount, 1);
    EXPECT_EQ(turnChannelData.size, ARRAY_SIZE(channelData2) - TURN_DATA_CHANNEL_SEND_OVERHEAD);
    EXPECT_EQ(0, MEMCMP(turnChannelData.data, channelData2 + TURN_DATA_CHANNEL_SEND_OVERHEAD, turnChannelData.size));
    pCurrent += dataLenProcessed;

    EXPECT_EQ(STATUS_SUCCESS,
              turnConnectionHandleChannelDataTcpMode(pTurnConnection, pCurrent, ARRAY_SIZE(channelMsg), &turnChannelData, &turnChannelDataCount,
                                                     &dataLenProcessed));
    EXPECT_EQ(turnChannelDataCount, 1);
    EXPECT_EQ(turnChannelData.size, ARRAY_SIZE(channelData3) - TURN_DATA_CHANNEL_SEND_OVERHEAD);
    EXPECT_EQ(0, MEMCMP(turnChannelData.data, channelData3 + TURN_DATA_CHANNEL_SEND_OVERHEAD, turnChannelData.size));

    freeTestTurnConnection();
}

TEST_F(TurnConnectionFunctionalityTest, turnConnectionReceiveChannelDataMixedWithStunMessage)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BYTE incomingData[] = {
        0x40,
        0x01,
        0x00,
        0x60,
        0x00,
        0x01,
        0x00,
        0x4c,
        0x21,
        0x12,
        0xa4,
        0x42,
        0x2f,
        0x77,
        0x59,
        0x57,
        0x39,
        0x4b,
        0x69,
        0x4a,
        0x53,
        0x75,
        0x4b,
        0x45,
        0x00,
        0x06,
        0x00,
        0x09,
        0x79,
        0x45,
        0x78,
        0x55,
        0x3a,
        0x31,
        0x63,
        0x39,
        0x64,
        0x00,
        0x00,
        0x00,
        0xc0,
        0x57,
        0x00,
        0x04,
        0x00,
        0x01,
        0x00,
        0x0a,
        0x80,
        0x2a,
        0x00,
        0x08,
        0xe9,
        0x60,
        0x24,
        0x7e,
        0x0a,
        0xd6,
        0xc4,
        0x79,
        0x00,
        0x24,
        0x00,
        0x04,
        0x6e,
        0x7e,
        0x1e,
        0xff,
        0x00,
        0x08,
        0x00,
        0x14,
        0x3e,
        0x39,
        0x07,
        0x98,
        0xe5,
        0x83,
        0x14,
        0x85,
        0x23,
        0xb3,
        0x29,
        0xc1,
        0x92,
        0x47,
        0x45,
        0x0c,
        0xad,
        0xdb,
        0xa1,
        0x6d,
        0x80,
        0x28,
        0x00,
        0x04,
        0x94,
        0x6c,
        0x5d,
        0x00,
        /* The second part is a STUN create permission success response */
        0x00,
        0x08,
        0x00,
        0x9c,
        0x21,
        0x12,
        0xa4,
        0x42,
        0x30,
        0x51,
        0x33,
        0x61,
        0x36,
        0x73,
        0x47,
        0x33,
        0x2f,
        0x39,
        0x69,
        0x55,
        0x00,
        0x12,
        0x00,
        0x08,
        0x00,
        0x01,
        0xa6,
        0x68,
        0xe1,
        0xba,
        0x82,
        0x84,
        0x00,
        0x06,
        0x00,
        0x58,
        0x31,
        0x35,
        0x37,
        0x30,
        0x36,
        0x36,
        0x39,
        0x34,
        0x37,
        0x31,
        0x3a,
        0x61,
        0x72,
        0x6e,
        0x3a,
        0x61,
        0x77,
        0x73,
        0x3a,
        0x6b,
        0x69,
        0x6e,
        0x65,
        0x73,
        0x69,
        0x73,
        0x76,
        0x69,
        0x64,
        0x65,
        0x6f,
        0x3a,
        0x75,
        0x73,
        0x2d,
        0x77,
        0x65,
        0x73,
        0x74,
        0x2d,
        0x32,
        0x3a,
        0x38,
        0x33,
        0x36,
        0x32,
        0x30,
        0x33,
        0x31,
        0x31,
        0x37,
        0x39,
        0x37,
        0x31,
        0x3a,
        0x63,
        0x68,
        0x61,
        0x6e,
        0x6e,
        0x65,
        0x6c,
        0x2f,
        0x66,
        0x6f,
        0x6f,
        0x34,
        0x2f,
        0x31,
        0x35,
        0x36,
        0x39,
        0x30,
        0x33,
        0x33,
        0x30,
        0x34,
        0x32,
        0x32,
        0x30,
        0x37,
        0x3a,
        0x56,
        0x49,
        0x45,
        0x57,
        0x45,
        0x52,
        0x00,
        0x14,
        0x00,
        0x03,
        0x6b,
        0x76,
        0x73,
        0x00,
        0x00,
        0x15,
        0x00,
        0x10,
        0x33,
        0x37,
        0x35,
        0x37,
        0x64,
        0x32,
        0x38,
        0x34,
        0x38,
        0x31,
        0x30,
        0x34,
        0x32,
        0x32,
        0x32,
        0x65,
        0x00,
        0x08,
        0x00,
        0x14,
        0x32,
        0x2f,
        0xac,
        0xaf,
        0x98,
        0x84,
        0x74,
        0x19,
        0xd1,
        0x4b,
        0xda,
        0x26,
        0x2c,
        0x89,
        0x1a,
        0x0d,
        0x24,
        0x39,
        0xbf,
        0xd6,
    };

    BYTE channelData[] = {
        0x40, 0x01, 0x00, 0x60, 0x00, 0x01, 0x00, 0x4c, 0x21, 0x12, 0xa4, 0x42, 0x2f, 0x77, 0x59, 0x57, 0x39, 0x4b, 0x69, 0x4a,
        0x53, 0x75, 0x4b, 0x45, 0x00, 0x06, 0x00, 0x09, 0x79, 0x45, 0x78, 0x55, 0x3a, 0x31, 0x63, 0x39, 0x64, 0x00, 0x00, 0x00,
        0xc0, 0x57, 0x00, 0x04, 0x00, 0x01, 0x00, 0x0a, 0x80, 0x2a, 0x00, 0x08, 0xe9, 0x60, 0x24, 0x7e, 0x0a, 0xd6, 0xc4, 0x79,
        0x00, 0x24, 0x00, 0x04, 0x6e, 0x7e, 0x1e, 0xff, 0x00, 0x08, 0x00, 0x14, 0x3e, 0x39, 0x07, 0x98, 0xe5, 0x83, 0x14, 0x85,
        0x23, 0xb3, 0x29, 0xc1, 0x92, 0x47, 0x45, 0x0c, 0xad, 0xdb, 0xa1, 0x6d, 0x80, 0x28, 0x00, 0x04, 0x94, 0x6c, 0x5d, 0x00,
    };

    BOOL turnReady = FALSE;
    KvsIpAddress turnPeerAddr;
    TurnChannelData turnChannelData[10];
    UINT32 turnChannelDataCount = ARRAY_SIZE(turnChannelData);
    UINT64 turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;

    initializeTestTurnConnection();

    turnPeerAddr.port = (UINT16) getInt16(8080);
    turnPeerAddr.family = KVS_IP_FAMILY_TYPE_IPV4;
    turnPeerAddr.isPointToPoint = FALSE;
    /* random peer 77.1.1.1, we are not actually sending anything to it. */
    turnPeerAddr.address[0] = 0x4d;
    turnPeerAddr.address[1] = 0x01;
    turnPeerAddr.address[2] = 0x01;
    turnPeerAddr.address[3] = 0x01;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &turnPeerAddr));
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until channel is created
    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_READY) {
            turnReady = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    EXPECT_TRUE(turnReady == TRUE);

    EXPECT_EQ(STATUS_SUCCESS,
              turnConnectionIncomingDataHandler(pTurnConnection, incomingData, ARRAY_SIZE(incomingData), NULL, NULL, turnChannelData,
                                                &turnChannelDataCount));
    /* parsed out item is what we expected */
    EXPECT_EQ(turnChannelDataCount, 1);
    EXPECT_EQ(turnChannelData[0].size, ARRAY_SIZE(channelData) - TURN_DATA_CHANNEL_SEND_OVERHEAD);
    EXPECT_EQ(0, MEMCMP(turnChannelData[0].data, channelData + TURN_DATA_CHANNEL_SEND_OVERHEAD, turnChannelData[0].size));

    freeTestTurnConnection();
}

TEST_F(TurnConnectionFunctionalityTest, turnConnectionCallMultipleTurnSendDataInThreads)
{
    if (!mAccessKeyIdSet) {
        return;
    }

    BOOL turnReady = FALSE;
    KvsIpAddress turnPeerAddr;
    const UINT32 bufLen = 5;
    const UINT32 reqCount = 5;
    BYTE buf[reqCount][bufLen];
    std::thread threads[reqCount];
    UINT32 i, j;
    UINT64 turnReadyTimeout = GETTIME() + 10 * HUNDREDS_OF_NANOS_IN_A_SECOND;

    initializeTestTurnConnection();

    turnPeerAddr.port = (UINT16) getInt16(8080);
    turnPeerAddr.family = KVS_IP_FAMILY_TYPE_IPV4;
    turnPeerAddr.isPointToPoint = FALSE;
    /* random peer 77.1.1.1, we are not actually sending anything to it. */
    turnPeerAddr.address[0] = 0x4d;
    turnPeerAddr.address[1] = 0x01;
    turnPeerAddr.address[2] = 0x01;
    turnPeerAddr.address[3] = 0x01;

    EXPECT_EQ(STATUS_SUCCESS, turnConnectionAddPeer(pTurnConnection, &turnPeerAddr));
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionStart(pTurnConnection));

    // wait until channel is created
    while (!turnReady && GETTIME() < turnReadyTimeout) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
        MUTEX_LOCK(pTurnConnection->lock);
        if (pTurnConnection->state == TURN_STATE_READY) {
            turnReady = TRUE;
        }
        MUTEX_UNLOCK(pTurnConnection->lock);
    }

    EXPECT_TRUE(turnReady == TRUE);

    for (i = 0; i < reqCount; i++) {
        for (j = 0; j < bufLen; j++) {
            buf[i][j] = i;
        }
        threads[i] = std::thread(
            [](PTurnConnection pTurnConnection, PBYTE pBuf, UINT32 bufLen, PKvsIpAddress pKvsIpAddress) -> void {
                EXPECT_EQ(STATUS_SUCCESS, turnConnectionSendData(pTurnConnection, pBuf, bufLen, pKvsIpAddress));
            },
            pTurnConnection, (PBYTE) buf[i], bufLen, &turnPeerAddr);
    }

    for (i = 0; i < reqCount; i++) {
        threads[i].join();
    }

    // allocation should be refreshed.
    MUTEX_LOCK(pTurnConnection->lock);
    EXPECT_GE(pTurnConnection->allocationExpirationTime, GETTIME());
    MUTEX_UNLOCK(pTurnConnection->lock);

    freeTestTurnConnection();
}

// ---------------------------------------------------------------------------
// Unit tests for the "FAILED peers are terminal" fix (issue #2386 / PR #2387).
//
// A TURN peer whose CreatePermission is rejected (e.g. 403 Forbidden IP) is
// marked TURN_PEER_CONN_STATE_FAILED but stays in turnPeerList. Before the fix,
// the CREATE_PERMISSION and BIND_CHANNEL advance conditions only fired when the
// ready-side count equalled turnPeerCount, so a single failed peer stalled the
// whole state machine until the ~5s per-state timeout. The fix counts FAILED
// peers alongside the ready ones so the machine advances as soon as every peer
// is accounted for, as long as at least one peer actually succeeded.
//
// These exercise the pure transition predicates directly, with no network or
// credentials, so they always run (no mAccessKeyIdSet gate). The per-state
// timeout is disabled (stateTimeoutTime = MAX_UINT64) so each assertion reflects
// peer-state counting, not a timeout fallthrough. Nothing here sleeps or waits:
// each test is a handful of synchronous predicate calls.

static PTurnConnection buildTurnConnectionWithPeers(UINT64 currentState, const TURN_PEER_CONNECTION_STATE* pStates, UINT32 peerCount)
{
    PTurnConnection pTurnConnection = (PTurnConnection) MEMCALLOC(1, SIZEOF(TurnConnection));
    EXPECT_TRUE(pTurnConnection != NULL);
    pTurnConnection->lock = MUTEX_CREATE(FALSE);
    pTurnConnection->state = currentState;
    // Disable the per-state timeout. The transition predicates only compare GETTIME() against
    // stateTimeoutTime with '>', so MAX_UINT64 guarantees the timeout branch is never taken.
    pTurnConnection->stateTimeoutTime = MAX_UINT64;
    pTurnConnection->turnPeerCount = peerCount;
    for (UINT32 i = 0; i < peerCount; ++i) {
        pTurnConnection->turnPeerList[i].connectionState = pStates[i];
    }
    return pTurnConnection;
}

static VOID freeUnitTestTurnConnection(PTurnConnection pTurnConnection)
{
    if (pTurnConnection != NULL) {
        MUTEX_FREE(pTurnConnection->lock);
        MEMFREE(pTurnConnection);
    }
}

// A peer with permission/bind plus a FAILED peer: every peer is accounted for and
// one succeeded, so CREATE_PERMISSION advances to BIND_CHANNEL instead of stalling.
TEST_F(TurnConnectionFunctionalityTest, fromCreatePermissionAdvancesPastFailedPeer)
{
    TURN_PEER_CONNECTION_STATE states[] = {TURN_PEER_CONN_STATE_READY, TURN_PEER_CONN_STATE_FAILED};
    PTurnConnection pTurnConnection = buildTurnConnectionWithPeers(TURN_STATE_CREATE_PERMISSION, states, ARRAY_SIZE(states));

    UINT64 nextState = TURN_STATE_NONE;
    EXPECT_EQ(STATUS_SUCCESS, fromCreatePermissionTurnState((UINT64) pTurnConnection, &nextState));
    EXPECT_EQ(TURN_STATE_BIND_CHANNEL, nextState)
        << "CREATE_PERMISSION did not advance with peers {READY, FAILED}. FAILED peers must count toward the "
           "advance condition (#2386 / #2387); otherwise the state machine stalls until the 5s timeout.";

    // A peer in BIND_CHANNEL already has its permission, so it also counts as "with permission".
    pTurnConnection->turnPeerList[0].connectionState = TURN_PEER_CONN_STATE_BIND_CHANNEL;
    nextState = TURN_STATE_NONE;
    EXPECT_EQ(STATUS_SUCCESS, fromCreatePermissionTurnState((UINT64) pTurnConnection, &nextState));
    EXPECT_EQ(TURN_STATE_BIND_CHANNEL, nextState)
        << "CREATE_PERMISSION did not advance with peers {BIND_CHANNEL, FAILED}. A peer already in BIND_CHANNEL "
           "has its permission and must count as succeeded.";

    freeUnitTestTurnConnection(pTurnConnection);
}

// While a peer is still pending (neither succeeded nor failed) and the timeout has
// not elapsed, CREATE_PERMISSION must not advance early.
TEST_F(TurnConnectionFunctionalityTest, fromCreatePermissionWaitsForPendingPeer)
{
    TURN_PEER_CONNECTION_STATE states[] = {TURN_PEER_CONN_STATE_READY, TURN_PEER_CONN_STATE_FAILED, TURN_PEER_CONN_STATE_CREATE_PERMISSION};
    PTurnConnection pTurnConnection = buildTurnConnectionWithPeers(TURN_STATE_CREATE_PERMISSION, states, ARRAY_SIZE(states));

    UINT64 nextState = TURN_STATE_NONE;
    EXPECT_EQ(STATUS_SUCCESS, fromCreatePermissionTurnState((UINT64) pTurnConnection, &nextState));
    EXPECT_EQ(TURN_STATE_CREATE_PERMISSION, nextState)
        << "CREATE_PERMISSION advanced while a peer was still pending (CREATE_PERMISSION) and the timeout "
           "had not elapsed. Counting FAILED peers must not cause a premature transition.";

    freeUnitTestTurnConnection(pTurnConnection);
}

// If every peer failed, CREATE_PERMISSION fails fast (no ready peer to relay to)
// rather than sitting idle until the timeout.
TEST_F(TurnConnectionFunctionalityTest, fromCreatePermissionFailsWhenAllPeersFailed)
{
    TURN_PEER_CONNECTION_STATE states[] = {TURN_PEER_CONN_STATE_FAILED, TURN_PEER_CONN_STATE_FAILED};
    PTurnConnection pTurnConnection = buildTurnConnectionWithPeers(TURN_STATE_CREATE_PERMISSION, states, ARRAY_SIZE(states));

    UINT64 nextState = TURN_STATE_NONE;
    EXPECT_EQ(STATUS_TURN_CONNECTION_FAILED_TO_CREATE_PERMISSION, fromCreatePermissionTurnState((UINT64) pTurnConnection, &nextState))
        << "CREATE_PERMISSION did not fail fast when every peer is FAILED; there is no peer left to relay to.";

    freeUnitTestTurnConnection(pTurnConnection);
}

// A READY peer plus a FAILED peer: every peer is accounted for and one is ready,
// so BIND_CHANNEL advances to READY instead of stalling.
TEST_F(TurnConnectionFunctionalityTest, fromBindChannelAdvancesPastFailedPeer)
{
    TURN_PEER_CONNECTION_STATE states[] = {TURN_PEER_CONN_STATE_READY, TURN_PEER_CONN_STATE_FAILED};
    PTurnConnection pTurnConnection = buildTurnConnectionWithPeers(TURN_STATE_BIND_CHANNEL, states, ARRAY_SIZE(states));

    UINT64 nextState = TURN_STATE_NONE;
    EXPECT_EQ(STATUS_SUCCESS, fromBindChannelTurnState((UINT64) pTurnConnection, &nextState));
    EXPECT_EQ(TURN_STATE_READY, nextState) << "BIND_CHANNEL did not advance with peers {READY, FAILED}. FAILED peers must count toward the "
                                              "advance condition (#2386 / #2387); otherwise the state machine stalls until the 5s timeout.";

    freeUnitTestTurnConnection(pTurnConnection);
}

// While a peer is still binding its channel and the timeout has not elapsed,
// BIND_CHANNEL must not advance early.
TEST_F(TurnConnectionFunctionalityTest, fromBindChannelWaitsForPendingPeer)
{
    TURN_PEER_CONNECTION_STATE states[] = {TURN_PEER_CONN_STATE_READY, TURN_PEER_CONN_STATE_FAILED, TURN_PEER_CONN_STATE_BIND_CHANNEL};
    PTurnConnection pTurnConnection = buildTurnConnectionWithPeers(TURN_STATE_BIND_CHANNEL, states, ARRAY_SIZE(states));

    UINT64 nextState = TURN_STATE_NONE;
    EXPECT_EQ(STATUS_SUCCESS, fromBindChannelTurnState((UINT64) pTurnConnection, &nextState));
    EXPECT_EQ(TURN_STATE_BIND_CHANNEL, nextState)
        << "BIND_CHANNEL advanced while a peer was still binding its channel and the timeout had not elapsed.";

    freeUnitTestTurnConnection(pTurnConnection);
}

// If every peer failed, BIND_CHANNEL fails fast rather than sitting idle until the timeout.
TEST_F(TurnConnectionFunctionalityTest, fromBindChannelFailsWhenAllPeersFailed)
{
    TURN_PEER_CONNECTION_STATE states[] = {TURN_PEER_CONN_STATE_FAILED};
    PTurnConnection pTurnConnection = buildTurnConnectionWithPeers(TURN_STATE_BIND_CHANNEL, states, ARRAY_SIZE(states));

    UINT64 nextState = TURN_STATE_NONE;
    EXPECT_EQ(STATUS_TURN_CONNECTION_FAILED_TO_BIND_CHANNEL, fromBindChannelTurnState((UINT64) pTurnConnection, &nextState))
        << "BIND_CHANNEL did not fail fast when every peer is FAILED; there is no peer left to relay to.";

    freeUnitTestTurnConnection(pTurnConnection);
}

// ---------------------------------------------------------------------------
// Checks on the TURN responses that a connection accepts. They need no network or credentials: the connection from
// initializeOfflineTurnConnection is never started, and each test feeds it responses.

// The connection never sends an all-zero transaction id, so an error response with one fails no peer, whether the
// peers' id stores are empty, partly filled or full
TEST_F(TurnConnectionFunctionalityTest, turnErrorWithAllZeroTransactionIdFailsNoPeer)
{
    BYTE zeroId[STUN_TRANSACTION_ID_LEN] = {0}, id[STUN_TRANSACTION_ID_LEN];
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    UINT32 size, i;

    ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL_UDP));
    size = packageTurnResponse(STUN_PACKET_TYPE_CREATE_PERMISSION_ERROR_RESPONSE, zeroId, 403, TRUE, buffer, SIZEOF(buffer));

    // Both stores empty
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(0));
    EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(1));

    // Peer 0 has sent a few requests, as early in a session
    for (i = 0; i < 3; i++) {
        storeRequestId(0, id);
    }
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(0));
    EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(1));

    // Peer 0's store is full and peer 1 has sent a few requests
    for (i = 0; i < DEFAULT_MAX_STORED_TRANSACTION_ID_COUNT; i++) {
        storeRequestId(0, id);
    }
    for (i = 0; i < 3; i++) {
        storeRequestId(1, id);
    }
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(0));
    EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(1));

    // The same error with the id of peer 1's last request fails peer 1
    size = packageTurnResponse(STUN_PACKET_TYPE_CREATE_PERMISSION_ERROR_RESPONSE, id, 403, TRUE, buffer, SIZEOF(buffer));
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(0));
    EXPECT_EQ(TURN_PEER_CONN_STATE_FAILED, peerState(1));

    freeOfflineTurnConnection();
}

// Over UDP, the TURN server sends from the address and port that the requests go to. A datagram from any other source
// is dropped, even a signed response with a matching transaction id, and so is relayed channel data. Over TCP, the
// socket listener passes no source address, and the connection to the server ensures it
TEST_F(TurnConnectionFunctionalityTest, turnDatagramNotFromTurnServerIsDropped)
{
    BYTE id[STUN_TRANSACTION_ID_LEN];
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    // ChannelData on peer 0's channel (0x4001) with 4 bytes of data
    BYTE channelData[] = {0x40, 0x01, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04};
    KvsIpAddress otherHost, otherPort;
    UINT32 size;

    ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL_UDP));
    setIpv4Address(&otherHost, 203, 0, 113, 1, 3478);
    setIpv4Address(&otherPort, 127, 0, 0, 1, 3479);
    storeRequestId(0, id);
    size = packageTurnResponse(STUN_PACKET_TYPE_CREATE_PERMISSION_ERROR_RESPONSE, id, 403, TRUE, buffer, SIZEOF(buffer));

    for (PKvsIpAddress pSrc : {&otherHost, &otherPort, (PKvsIpAddress) NULL}) {
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
        EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(0));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(channelData, SIZEOF(channelData), pSrc));
        EXPECT_EQ((UINT32) 0, turnChannelDataCount);
    }

    // From the TURN server, the channel data is delivered and the error fails the peer
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(channelData, SIZEOF(channelData), &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_EQ((UINT32) 1, turnChannelDataCount);
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_EQ(TURN_PEER_CONN_STATE_FAILED, peerState(0));
    freeOfflineTurnConnection();

    ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL_TCP));
    storeRequestId(0, id);
    size = packageTurnResponse(STUN_PACKET_TYPE_CREATE_PERMISSION_ERROR_RESPONSE, id, 403, TRUE, buffer, SIZEOF(buffer));
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, NULL));
    EXPECT_EQ(TURN_PEER_CONN_STATE_FAILED, peerState(0));
    freeOfflineTurnConnection();
}

// CreatePermission and ChannelBind requests are signed, so an error response to them is discarded without
// MESSAGE-INTEGRITY (RFC 8489 section 9.2.5), and the peer keeps waiting
TEST_F(TurnConnectionFunctionalityTest, turnErrorWithoutMessageIntegrityIsDiscarded)
{
    BYTE permissionId[STUN_TRANSACTION_ID_LEN], bindId[STUN_TRANSACTION_ID_LEN];
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    UINT32 size;

    ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL_UDP));
    // Peer 0 waits on a CreatePermission, peer 1 on a ChannelBind
    storeRequestId(0, permissionId);
    pTurnConnection->turnPeerList[1].connectionState = TURN_PEER_CONN_STATE_BIND_CHANNEL;
    storeRequestId(1, bindId);

    // Without MESSAGE-INTEGRITY first, then with it: only the second error fails the peer
    for (BOOL withIntegrity : {FALSE, TRUE}) {
        size = packageTurnResponse(STUN_PACKET_TYPE_CREATE_PERMISSION_ERROR_RESPONSE, permissionId, 403, withIntegrity, buffer, SIZEOF(buffer));
        EXPECT_EQ(withIntegrity ? STATUS_SUCCESS : STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND,
                  feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
        EXPECT_EQ(withIntegrity ? TURN_PEER_CONN_STATE_FAILED : TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(0))
            << (withIntegrity ? "with" : "without") << " MESSAGE-INTEGRITY";

        size = packageTurnResponse(STUN_PACKET_TYPE_CHANNEL_BIND_ERROR_RESPONSE, bindId, 403, withIntegrity, buffer, SIZEOF(buffer));
        EXPECT_EQ(withIntegrity ? STATUS_SUCCESS : STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND,
                  feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
        EXPECT_EQ(withIntegrity ? TURN_PEER_CONN_STATE_FAILED : TURN_PEER_CONN_STATE_BIND_CHANNEL, peerState(1))
            << (withIntegrity ? "with" : "without") << " MESSAGE-INTEGRITY";
    }

    freeOfflineTurnConnection();
}

// CreatePermission and ChannelBind success responses are discarded without MESSAGE-INTEGRITY (RFC 8489 section 9.2.5)
TEST_F(TurnConnectionFunctionalityTest, turnSuccessWithoutMessageIntegrityIsDiscarded)
{
    BYTE id[STUN_TRANSACTION_ID_LEN];
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    UINT32 size;

    ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL_UDP));

    // Without MESSAGE-INTEGRITY first, then with it: only the second response moves the peer on
    storeRequestId(0, id);
    for (BOOL withIntegrity : {FALSE, TRUE}) {
        size = packageTurnResponse(STUN_PACKET_TYPE_CREATE_PERMISSION_SUCCESS_RESPONSE, id, 0, withIntegrity, buffer, SIZEOF(buffer));
        EXPECT_EQ(withIntegrity ? STATUS_SUCCESS : STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND,
                  feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
        EXPECT_EQ(withIntegrity ? TURN_PEER_CONN_STATE_BIND_CHANNEL : TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(0))
            << (withIntegrity ? "with" : "without") << " MESSAGE-INTEGRITY";
    }

    storeRequestId(0, id);
    for (BOOL withIntegrity : {FALSE, TRUE}) {
        size = packageTurnResponse(STUN_PACKET_TYPE_CHANNEL_BIND_SUCCESS_RESPONSE, id, 0, withIntegrity, buffer, SIZEOF(buffer));
        EXPECT_EQ(withIntegrity ? STATUS_SUCCESS : STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND,
                  feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
        EXPECT_EQ(withIntegrity ? TURN_PEER_CONN_STATE_READY : TURN_PEER_CONN_STATE_BIND_CHANNEL, peerState(0))
            << (withIntegrity ? "with" : "without") << " MESSAGE-INTEGRITY";
        EXPECT_EQ(withIntegrity, pTurnConnection->turnPeerList[0].ready);
    }

    freeOfflineTurnConnection();
}

// An error fails only a peer that waits on the request it answers: a CreatePermission error a peer in
// CREATE_PERMISSION, and a ChannelBind error a peer in BIND_CHANNEL. Allocate and Refresh errors are not about a peer
TEST_F(TurnConnectionFunctionalityTest, turnErrorFailsOnlyPeerWaitingOnThatRequest)
{
    BYTE id[STUN_TRANSACTION_ID_LEN];
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    UINT32 size;

    ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL_UDP));
    storeRequestId(0, id);

    // Peer 0 waits on a CreatePermission: other errors with that id do not fail it
    for (STUN_PACKET_TYPE type :
         {STUN_PACKET_TYPE_CHANNEL_BIND_ERROR_RESPONSE, STUN_PACKET_TYPE_ALLOCATE_ERROR_RESPONSE, STUN_PACKET_TYPE_REFRESH_ERROR_RESPONSE}) {
        size = packageTurnResponse(type, id, 403, TRUE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
        EXPECT_EQ(TURN_PEER_CONN_STATE_CREATE_PERMISSION, peerState(0)) << "error response type 0x" << std::hex << type;
    }

    // Once the peer has its permission, a late error to an earlier CreatePermission does not fail it
    pTurnConnection->turnPeerList[0].connectionState = TURN_PEER_CONN_STATE_BIND_CHANNEL;
    size = packageTurnResponse(STUN_PACKET_TYPE_CREATE_PERMISSION_ERROR_RESPONSE, id, 403, TRUE, buffer, SIZEOF(buffer));
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_EQ(TURN_PEER_CONN_STATE_BIND_CHANNEL, peerState(0));

    // The same error fails the peer while it waits on the CreatePermission
    pTurnConnection->turnPeerList[0].connectionState = TURN_PEER_CONN_STATE_CREATE_PERMISSION;
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_EQ(TURN_PEER_CONN_STATE_FAILED, peerState(0));

    freeOfflineTurnConnection();
}

// An Allocate success response sets up the allocation only when it answers the signed Allocate request and carries
// MESSAGE-INTEGRITY (RFC 8489 sections 6.3 and 9.2.5). Before the signed Allocate is sent, no response matches, also not
// one with the all-zero id that the unset authTransactionId holds
TEST_F(TurnConnectionFunctionalityTest, turnAllocateSuccessMustAnswerSignedAllocate)
{
    BYTE zeroId[STUN_TRANSACTION_ID_LEN] = {0}, allocateId[STUN_TRANSACTION_ID_LEN], otherId[STUN_TRANSACTION_ID_LEN],
         nearId[STUN_TRANSACTION_ID_LEN];
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    KvsIpAddress relayAddress;
    CHAR ipAddrStr[KVS_IP_ADDRESS_STRING_BUFFER_LEN];
    UINT64 expirationTime;
    UINT32 size;

    setIpv4Address(&relayAddress, 198, 51, 100, 7, 4242);
    MEMSET(allocateId, 0x5a, SIZEOF(allocateId));
    MEMSET(otherId, 0xa5, SIZEOF(otherId));
    // Differs from the Allocate's id only in the last byte
    MEMCPY(nearId, allocateId, SIZEOF(nearId));
    nearId[STUN_TRANSACTION_ID_LEN - 1] ^= 0x01;

    for (KVS_SOCKET_PROTOCOL protocol : {KVS_SOCKET_PROTOCOL_UDP, KVS_SOCKET_PROTOCOL_TCP}) {
        SCOPED_TRACE(protocol == KVS_SOCKET_PROTOCOL_UDP ? "UDP" : "TCP");
        // Over TCP, the socket listener passes no source address
        PKvsIpAddress pSrc = protocol == KVS_SOCKET_PROTOCOL_UDP ? &offlineTurnServer.ipAddresses.ipv4Address : NULL;
        ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(protocol));

        // Before the signed Allocate
        size = packageAllocationResponse(STUN_PACKET_TYPE_ALLOCATE_SUCCESS_RESPONSE, zeroId, 600, &relayAddress, TRUE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
        EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));

        // executeAllocationTurnState keeps the id of the signed Allocate
        MEMCPY(pTurnConnection->authTransactionId, allocateId, STUN_TRANSACTION_ID_LEN);
        pTurnConnection->authTransactionIdSet = TRUE;

        // Signed responses with other ids
        for (PBYTE id : {otherId, nearId}) {
            size = packageAllocationResponse(STUN_PACKET_TYPE_ALLOCATE_SUCCESS_RESPONSE, id, 600, &relayAddress, TRUE, buffer, SIZEOF(buffer));
            EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
            EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));
        }

        // A response with the id but without MESSAGE-INTEGRITY
        size = packageAllocationResponse(STUN_PACKET_TYPE_ALLOCATE_SUCCESS_RESPONSE, allocateId, 600, &relayAddress, FALSE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND, feedTurnConnection(buffer, size, pSrc));
        EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));
        EXPECT_FALSE(IS_VALID_TIMESTAMP(pTurnConnection->allocationExpirationTime));
        EXPECT_EQ(0, pTurnConnection->relayAddress.family);

        // The signed response to the signed Allocate
        size = packageAllocationResponse(STUN_PACKET_TYPE_ALLOCATE_SUCCESS_RESPONSE, allocateId, 600, &relayAddress, TRUE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
        EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));
        EXPECT_TRUE(IS_VALID_TIMESTAMP(pTurnConnection->allocationExpirationTime));
        EXPECT_EQ(STATUS_SUCCESS, getIpAddrStr(&pTurnConnection->relayAddress, ipAddrStr, ARRAY_SIZE(ipAddrStr)));
        EXPECT_STREQ("198.51.100.7", ipAddrStr);
        EXPECT_EQ(4242, (UINT16) getInt16(pTurnConnection->relayAddress.port));

        // The Allocate is done, so the same response again answers no request in progress
        expirationTime = pTurnConnection->allocationExpirationTime - HUNDREDS_OF_NANOS_IN_A_SECOND;
        pTurnConnection->allocationExpirationTime = expirationTime;
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
        EXPECT_EQ(expirationTime, pTurnConnection->allocationExpirationTime);

        freeOfflineTurnConnection();
    }
}

// A Refresh success response changes the allocation only when it answers the Refresh request in progress and carries
// MESSAGE-INTEGRITY. Each Refresh gets a new id, so a response to an earlier Refresh, or the same response again, does not
// change it. Retransmissions of a Refresh keep its id
TEST_F(TurnConnectionFunctionalityTest, turnRefreshSuccessMustAnswerRefreshInProgress)
{
    BYTE refreshId[STUN_TRANSACTION_ID_LEN], nextRefreshId[STUN_TRANSACTION_ID_LEN], otherId[STUN_TRANSACTION_ID_LEN],
        nearId[STUN_TRANSACTION_ID_LEN];
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    UINT64 sentinelExpirationTime;
    UINT32 size;

    MEMSET(otherId, 0xa5, SIZEOF(otherId));

    for (KVS_SOCKET_PROTOCOL protocol : {KVS_SOCKET_PROTOCOL_UDP, KVS_SOCKET_PROTOCOL_TCP}) {
        SCOPED_TRACE(protocol == KVS_SOCKET_PROTOCOL_UDP ? "UDP" : "TCP");
        PKvsIpAddress pSrc = protocol == KVS_SOCKET_PROTOCOL_UDP ? &offlineTurnServer.ipAddresses.ipv4Address : NULL;
        ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(protocol));

        // Before the allocation, the Refresh request does not exist yet
        size = packageAllocationResponse(STUN_PACKET_TYPE_REFRESH_SUCCESS_RESPONSE, otherId, 600, NULL, TRUE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));

        ASSERT_NO_FATAL_FAILURE(giveOfflineTurnConnectionAnAllocation());

        // The Refresh is due, so it is sent, and sent again a second later with the same id
        getRefreshRequestId(refreshId);
        EXPECT_EQ(STATUS_SUCCESS, turnConnectionRefreshAllocation(pTurnConnection));
        EXPECT_NE(0u, pTurnConnection->nextAllocationRefreshTime);
        pTurnConnection->nextAllocationRefreshTime = 0;
        EXPECT_EQ(STATUS_SUCCESS, turnConnectionRefreshAllocation(pTurnConnection));
        EXPECT_NE(0u, pTurnConnection->nextAllocationRefreshTime);
        getRefreshRequestId(nextRefreshId);
        EXPECT_EQ(0, MEMCMP(refreshId, nextRefreshId, STUN_TRANSACTION_ID_LEN));
        sentinelExpirationTime = pTurnConnection->allocationExpirationTime;
        // Differs from the Refresh's id only in the last byte
        MEMCPY(nearId, refreshId, SIZEOF(nearId));
        nearId[STUN_TRANSACTION_ID_LEN - 1] ^= 0x01;

        // Signed responses with other ids, with a large LIFETIME and with LIFETIME 0
        for (PBYTE id : {otherId, nearId}) {
            for (UINT32 lifetime : {3600u, 0u}) {
                size = packageAllocationResponse(STUN_PACKET_TYPE_REFRESH_SUCCESS_RESPONSE, id, lifetime, NULL, TRUE, buffer, SIZEOF(buffer));
                EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
                EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation)) << "LIFETIME " << lifetime;
                EXPECT_EQ(sentinelExpirationTime, pTurnConnection->allocationExpirationTime) << "LIFETIME " << lifetime;
            }
        }

        // Responses with the id but without MESSAGE-INTEGRITY
        for (UINT32 lifetime : {3600u, 0u}) {
            size = packageAllocationResponse(STUN_PACKET_TYPE_REFRESH_SUCCESS_RESPONSE, refreshId, lifetime, NULL, FALSE, buffer, SIZEOF(buffer));
            EXPECT_EQ(STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND, feedTurnConnection(buffer, size, pSrc));
            EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation)) << "LIFETIME " << lifetime;
            EXPECT_EQ(sentinelExpirationTime, pTurnConnection->allocationExpirationTime) << "LIFETIME " << lifetime;
        }

        // The signed response to the Refresh extends the allocation, and the next Refresh gets a new id
        size = packageAllocationResponse(STUN_PACKET_TYPE_REFRESH_SUCCESS_RESPONSE, refreshId, 600, NULL, TRUE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
        EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));
        EXPECT_GT(pTurnConnection->allocationExpirationTime, sentinelExpirationTime);
        getRefreshRequestId(nextRefreshId);
        EXPECT_NE(0, MEMCMP(refreshId, nextRefreshId, STUN_TRANSACTION_ID_LEN));

        // The same response again does not change the allocation
        pTurnConnection->allocationExpirationTime = sentinelExpirationTime;
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
        EXPECT_EQ(sentinelExpirationTime, pTurnConnection->allocationExpirationTime);

        // The next Refresh goes out with its new id, and its signed response extends the allocation
        pTurnConnection->nextAllocationRefreshTime = 0;
        EXPECT_EQ(STATUS_SUCCESS, turnConnectionRefreshAllocation(pTurnConnection));
        EXPECT_NE(0u, pTurnConnection->nextAllocationRefreshTime);
        getRefreshRequestId(refreshId);
        EXPECT_EQ(0, MEMCMP(refreshId, nextRefreshId, STUN_TRANSACTION_ID_LEN));
        size = packageAllocationResponse(STUN_PACKET_TYPE_REFRESH_SUCCESS_RESPONSE, refreshId, 600, NULL, TRUE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, pSrc));
        EXPECT_GT(pTurnConnection->allocationExpirationTime, sentinelExpirationTime);

        freeOfflineTurnConnection();
    }
}

// The deallocation is a Refresh with LIFETIME 0 and a new id, kept by its retransmissions. Only a signed success response
// to it, or an error response to it, frees the allocation. A response to an earlier Refresh does not
TEST_F(TurnConnectionFunctionalityTest, turnDeallocationEndsOnlyOnResponseToIt)
{
    BYTE refreshId[STUN_TRANSACTION_ID_LEN], deallocateId[STUN_TRANSACTION_ID_LEN], retransmitId[STUN_TRANSACTION_ID_LEN],
        otherId[STUN_TRANSACTION_ID_LEN], nearId[STUN_TRANSACTION_ID_LEN];
    BYTE buffer[STUN_PACKET_ALLOCATION_SIZE];
    PStunAttributeLifetime pLifetime = NULL;
    UINT32 size;

    MEMSET(otherId, 0xa5, SIZEOF(otherId));

    // Ends with a signed success response
    ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL_UDP));
    ASSERT_NO_FATAL_FAILURE(giveOfflineTurnConnectionAnAllocation());
    getRefreshRequestId(refreshId);
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionRefreshAllocation(pTurnConnection));

    EXPECT_EQ(STATUS_SUCCESS, executeCleanUpTurnState((UINT64) pTurnConnection, 0));
    EXPECT_TRUE(pTurnConnection->deallocatePacketSent);
    EXPECT_EQ(STATUS_SUCCESS,
              getStunAttribute(pTurnConnection->pTurnAllocationRefreshPacket, STUN_ATTRIBUTE_TYPE_LIFETIME, (PStunAttributeHeader*) &pLifetime));
    ASSERT_TRUE(pLifetime != NULL);
    EXPECT_EQ(0u, pLifetime->lifetime);
    getRefreshRequestId(deallocateId);
    EXPECT_NE(0, MEMCMP(refreshId, deallocateId, STUN_TRANSACTION_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, executeCleanUpTurnState((UINT64) pTurnConnection, 0));
    getRefreshRequestId(retransmitId);
    EXPECT_EQ(0, MEMCMP(deallocateId, retransmitId, STUN_TRANSACTION_ID_LEN));

    // A signed response to the earlier Refresh, and one with another id
    for (PBYTE id : {refreshId, otherId}) {
        size = packageAllocationResponse(STUN_PACKET_TYPE_REFRESH_SUCCESS_RESPONSE, id, 0, NULL, TRUE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
        EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));
    }

    // Error responses with other ids. One differs from the deallocation's id only in the last byte
    MEMCPY(nearId, deallocateId, SIZEOF(nearId));
    nearId[STUN_TRANSACTION_ID_LEN - 1] ^= 0x01;
    for (PBYTE id : {otherId, nearId}) {
        size = packageTurnResponse(STUN_PACKET_TYPE_REFRESH_ERROR_RESPONSE, id, 437, FALSE, buffer, SIZEOF(buffer));
        EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
        EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));
    }

    // The response to the deallocation without MESSAGE-INTEGRITY, then with it
    size = packageAllocationResponse(STUN_PACKET_TYPE_REFRESH_SUCCESS_RESPONSE, deallocateId, 0, NULL, FALSE, buffer, SIZEOF(buffer));
    EXPECT_EQ(STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));
    size = packageAllocationResponse(STUN_PACKET_TYPE_REFRESH_SUCCESS_RESPONSE, deallocateId, 0, NULL, TRUE, buffer, SIZEOF(buffer));
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));
    freeOfflineTurnConnection();

    // Ends with a 437 Allocation Mismatch to the deallocation, which is not signed: the allocation is gone (RFC 8656 section 8.3)
    ASSERT_NO_FATAL_FAILURE(initializeOfflineTurnConnection(KVS_SOCKET_PROTOCOL_UDP));
    ASSERT_NO_FATAL_FAILURE(giveOfflineTurnConnectionAnAllocation());
    EXPECT_EQ(STATUS_SUCCESS, executeCleanUpTurnState((UINT64) pTurnConnection, 0));
    getRefreshRequestId(deallocateId);
    size = packageTurnResponse(STUN_PACKET_TYPE_REFRESH_ERROR_RESPONSE, deallocateId, 437, FALSE, buffer, SIZEOF(buffer));
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&pTurnConnection->hasAllocation));

    // The clean-up state frees the Refresh packet once the allocation is gone. A late error response is dropped
    EXPECT_EQ(STATUS_SUCCESS, turnConnectionFreePreAllocatedPackets(pTurnConnection));
    EXPECT_EQ(STATUS_SUCCESS, feedTurnConnection(buffer, size, &offlineTurnServer.ipAddresses.ipv4Address));
    freeOfflineTurnConnection();
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
