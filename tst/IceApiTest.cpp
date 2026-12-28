#include "WebRTCClientTestFixture.h"

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class IceApiTest : public WebRtcClientTestBase {
};

TEST_F(IceApiTest, ConnectionListenerApiTest)
{
    PConnectionListener pConnectionListener = NULL;
    PSocketConnection pDummySocketConnection = NULL;
    KvsIpAddress localhost;

    MEMSET(&localhost, 0x00, SIZEOF(KvsIpAddress));
    localhost.family = KVS_IP_FAMILY_TYPE_IPV4;
    localhost.isPointToPoint = FALSE;
    // 127.0.0.1
    localhost.address[0] = 0x7f;
    localhost.address[1] = 0x00;
    localhost.address[2] = 0x00;
    localhost.address[3] = 0x01;
    localhost.port = 0;

    EXPECT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pDummySocketConnection));

    EXPECT_NE(STATUS_SUCCESS, createConnectionListener(NULL));
    EXPECT_NE(STATUS_SUCCESS, freeConnectionListener(NULL));
    EXPECT_NE(STATUS_SUCCESS, connectionListenerRemoveConnection(NULL, NULL));
    EXPECT_NE(STATUS_SUCCESS, connectionListenerAddConnection(NULL, NULL));
    EXPECT_NE(STATUS_SUCCESS, connectionListenerStart(NULL));

    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_NE(STATUS_SUCCESS, connectionListenerRemoveConnection(pConnectionListener, NULL));
    EXPECT_NE(STATUS_SUCCESS, connectionListenerAddConnection(pConnectionListener, NULL));

    EXPECT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pConnectionListener, pDummySocketConnection));
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerRemoveConnection(pConnectionListener, pDummySocketConnection));

    // pDummySocketConnection is freed too
    EXPECT_EQ(STATUS_SUCCESS, freeConnectionListener(&pConnectionListener));
    // free is idempotent
    EXPECT_EQ(STATUS_SUCCESS, freeConnectionListener(&pConnectionListener));

    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pDummySocketConnection));
}

TEST_F(IceApiTest, IceUtilApiTest)
{
    PTransactionIdStore pTransactionIdStore;
    BYTE testTransactionId[STUN_TRANSACTION_ID_LEN] = {0};
    BYTE testBuffer[1000], testPassword[30];
    UINT32 testBufferLen = ARRAY_SIZE(testBuffer), testPasswordLen = ARRAY_SIZE(testPassword);
    PStunPacket pStunPacket;
    KvsIpAddress testIpAddr;
    SocketConnection testSocketConn;
    TurnConnection testTurnConn;

    MEMSET(&testIpAddr, 0x0, SIZEOF(KvsIpAddress));
    MEMSET(&testSocketConn, 0x0, SIZEOF(SocketConnection));
    MEMSET(&testTurnConn, 0x0, SIZEOF(TurnConnection));
    MEMSET(&testBuffer, 0x0, testBufferLen);
    MEMSET(&testPassword, 0x0, testPasswordLen);

    EXPECT_NE(STATUS_SUCCESS, createTransactionIdStore(20, NULL));
    EXPECT_NE(STATUS_SUCCESS, createTransactionIdStore(0, &pTransactionIdStore));
    EXPECT_NE(STATUS_SUCCESS, createTransactionIdStore(MAX_STORED_TRANSACTION_ID_COUNT, &pTransactionIdStore));
    EXPECT_NE(STATUS_SUCCESS, freeTransactionIdStore(NULL));
    EXPECT_DEATH(transactionIdStoreInsert(NULL, testTransactionId), "");
    EXPECT_DEATH(transactionIdStoreHasId(NULL, testTransactionId), "");
    EXPECT_DEATH(transactionIdStoreClear(NULL), "");
    EXPECT_NE(STATUS_SUCCESS, iceUtilsGenerateTransactionId(NULL, STUN_TRANSACTION_ID_LEN));
    EXPECT_NE(STATUS_SUCCESS, iceUtilsGenerateTransactionId(testTransactionId, 0));

    EXPECT_EQ(STATUS_SUCCESS, createStunPacket(STUN_PACKET_TYPE_SEND_INDICATION, NULL, &pStunPacket));
    EXPECT_NE(STATUS_SUCCESS, iceUtilsPackageStunPacket(NULL, testPassword, testPasswordLen, testBuffer, &testBufferLen));
    EXPECT_NE(STATUS_SUCCESS, iceUtilsPackageStunPacket(pStunPacket, NULL, testPasswordLen, testBuffer, &testBufferLen));
    EXPECT_NE(STATUS_SUCCESS, iceUtilsPackageStunPacket(pStunPacket, testPassword, 0, testBuffer, &testBufferLen));
    EXPECT_NE(STATUS_SUCCESS, iceUtilsPackageStunPacket(pStunPacket, testPassword, testPasswordLen, NULL, &testBufferLen));
    EXPECT_NE(STATUS_SUCCESS, iceUtilsPackageStunPacket(pStunPacket, testPassword, testPasswordLen, testBuffer, NULL));

    EXPECT_NE(STATUS_SUCCESS, iceUtilsSendStunPacket(pStunPacket, testPassword, testPasswordLen, &testIpAddr, &testSocketConn, NULL, TRUE));
    EXPECT_NE(STATUS_SUCCESS, iceUtilsSendStunPacket(pStunPacket, testPassword, testPasswordLen, &testIpAddr, NULL, &testTurnConn, FALSE));

    EXPECT_EQ(STATUS_SUCCESS, createTransactionIdStore(20, &pTransactionIdStore));
    transactionIdStoreInsert(pTransactionIdStore, testTransactionId);
    transactionIdStoreHasId(pTransactionIdStore, testTransactionId);
    transactionIdStoreClear(pTransactionIdStore);
    EXPECT_EQ(STATUS_SUCCESS, iceUtilsGenerateTransactionId(testTransactionId, STUN_TRANSACTION_ID_LEN));
    EXPECT_EQ(STATUS_SUCCESS, iceUtilsPackageStunPacket(pStunPacket, testPassword, testPasswordLen, testBuffer, &testBufferLen));
    EXPECT_EQ(STATUS_SUCCESS, iceUtilsPackageStunPacket(pStunPacket, NULL, 0, testBuffer, &testBufferLen));

    EXPECT_EQ(STATUS_SUCCESS, freeStunPacket(&pStunPacket));
    EXPECT_EQ(STATUS_SUCCESS, freeTransactionIdStore(&pTransactionIdStore));
}

// The store matches only the ids it holds. Its free slots are zero-filled, so an all-zero id must not match them
TEST_F(IceApiTest, transactionIdStoreMatchesOnlyStoredIds)
{
    PTransactionIdStore pTransactionIdStore = NULL;
    BYTE zeroId[STUN_TRANSACTION_ID_LEN] = {0};
    BYTE ids[3][STUN_TRANSACTION_ID_LEN];
    UINT32 i;

    EXPECT_EQ(STATUS_SUCCESS, createTransactionIdStore(DEFAULT_MAX_STORED_TRANSACTION_ID_COUNT, &pTransactionIdStore));
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, zeroId));

    for (i = 0; i < ARRAY_SIZE(ids); i++) {
        MEMSET(ids[i], (INT32) i + 1, STUN_TRANSACTION_ID_LEN);
        transactionIdStoreInsert(pTransactionIdStore, ids[i]);
    }
    for (i = 0; i < ARRAY_SIZE(ids); i++) {
        EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[i]));
    }
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, zeroId));

    // Cleared ids no longer match
    transactionIdStoreClear(pTransactionIdStore);
    for (i = 0; i < ARRAY_SIZE(ids); i++) {
        EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, ids[i]));
    }
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, zeroId));

    EXPECT_EQ(STATUS_SUCCESS, freeTransactionIdStore(&pTransactionIdStore));
}

// A full store keeps the latest maxTransactionIdsCount ids
TEST_F(IceApiTest, transactionIdStoreKeepsLatestIdsWhenFull)
{
    PTransactionIdStore pTransactionIdStore = NULL;
    const UINT32 maxCount = 4, insertCount = 10;
    BYTE ids[insertCount][STUN_TRANSACTION_ID_LEN];
    UINT32 i, j;

    EXPECT_EQ(STATUS_SUCCESS, createTransactionIdStore(maxCount, &pTransactionIdStore));
    for (i = 0; i < insertCount; i++) {
        MEMSET(ids[i], (INT32) i + 1, STUN_TRANSACTION_ID_LEN);
        transactionIdStoreInsert(pTransactionIdStore, ids[i]);
        for (j = 0; j <= i; j++) {
            EXPECT_EQ((BOOL) (j + maxCount > i), transactionIdStoreHasId(pTransactionIdStore, ids[j]))
                << "id " << j << " after " << i + 1 << " inserts";
        }
    }

    EXPECT_EQ(STATUS_SUCCESS, freeTransactionIdStore(&pTransactionIdStore));
}

// Removing an id keeps the other ids and frees a slot, and leaves nothing that an all-zero id matches
TEST_F(IceApiTest, transactionIdStoreRemoveKeepsOtherIds)
{
    PTransactionIdStore pTransactionIdStore = NULL;
    BYTE zeroId[STUN_TRANSACTION_ID_LEN] = {0};
    BYTE ids[5][STUN_TRANSACTION_ID_LEN];
    UINT32 i;

    for (i = 0; i < ARRAY_SIZE(ids); i++) {
        MEMSET(ids[i], (INT32) i + 1, STUN_TRANSACTION_ID_LEN);
    }

    // Fill a store of 4 with ids 0 to 3, then remove id 1 in the middle
    EXPECT_EQ(STATUS_SUCCESS, createTransactionIdStore(4, &pTransactionIdStore));
    for (i = 0; i < 4; i++) {
        transactionIdStoreInsert(pTransactionIdStore, ids[i]);
    }
    transactionIdStoreRemove(pTransactionIdStore, ids[1]);
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, ids[1]));
    EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[0]));
    EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[2]));
    EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[3]));
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, zeroId));

    // The freed slot takes id 4 without dropping id 0. The next id then drops id 0, the earliest
    transactionIdStoreInsert(pTransactionIdStore, ids[4]);
    EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[0]));
    EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[4]));
    transactionIdStoreInsert(pTransactionIdStore, ids[1]);
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, ids[0]));
    EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[1]));

    // Remove the earliest id (2) and the latest one (1)
    transactionIdStoreRemove(pTransactionIdStore, ids[2]);
    transactionIdStoreRemove(pTransactionIdStore, ids[1]);
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, ids[2]));
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, ids[1]));
    EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[3]));
    EXPECT_TRUE(transactionIdStoreHasId(pTransactionIdStore, ids[4]));
    EXPECT_FALSE(transactionIdStoreHasId(pTransactionIdStore, zeroId));

    EXPECT_EQ(STATUS_SUCCESS, freeTransactionIdStore(&pTransactionIdStore));
}

TEST_F(IceApiTest, createSocketConnectionNullArgument)
{
    EXPECT_EQ(STATUS_NULL_ARG,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, NULL, NULL, 0, NULL, 0, NULL));
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
