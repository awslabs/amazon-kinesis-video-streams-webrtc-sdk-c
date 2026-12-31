#include <atomic>
#include <vector>

#include "WebRTCClientTestFixture.h"
#include "SendtoFailureInjection.h"

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class SocketConnectionFunctionalityTest : public WebRtcClientTestBase {};

static VOID setLocalhost(PKvsIpAddress pAddress)
{
    MEMSET(pAddress, 0x00, SIZEOF(KvsIpAddress));
    pAddress->family = KVS_IP_FAMILY_TYPE_IPV4;
    pAddress->isPointToPoint = FALSE;
    // 127.0.0.1
    pAddress->address[0] = 0x7f;
    pAddress->address[3] = 0x01;
    pAddress->port = 0;
}

// A socket the connection listener holds past the free timeout is freed by the listener when it releases it.
TEST_F(SocketConnectionFunctionalityTest, freeHandsHeldSocketToListener)
{
    KvsIpAddress localhost;
    PSocketConnection pSocketConnection = NULL, pHeld = NULL;

    setLocalhost(&localhost);
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSocketConnection));
    pHeld = pSocketConnection;

    // What the listener does when it gathers the socket for a poll
    ATOMIC_STORE(&pHeld->inUse, SOCKET_CONNECTION_IN_USE);

    // The free waits for the listener, times out, and leaves the socket to the listener
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pSocketConnection));
    EXPECT_EQ(NULL, pSocketConnection);
    EXPECT_EQ(SOCKET_CONNECTION_ORPHANED, ATOMIC_LOAD(&pHeld->inUse));
    EXPECT_TRUE(socketConnectionIsClosed(pHeld));

    // The listener releases the socket and frees it. A sanitizer build reports a leak if it does not.
    socketConnectionRelease(pHeld);
}

// A socket the listener releases in time goes back to idle and the free closes it as before.
TEST_F(SocketConnectionFunctionalityTest, releaseBeforeFreeKeepsSocket)
{
    KvsIpAddress localhost;
    PSocketConnection pSocketConnection = NULL;

    setLocalhost(&localhost);
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSocketConnection));

    ATOMIC_STORE(&pSocketConnection->inUse, SOCKET_CONNECTION_IN_USE);
    socketConnectionRelease(pSocketConnection);
    EXPECT_EQ(SOCKET_CONNECTION_IDLE, ATOMIC_LOAD(&pSocketConnection->inUse));

    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pSocketConnection));
    EXPECT_EQ(NULL, pSocketConnection);
}

// A 64 KiB UDP datagram is too large to send, and sendto() fails with EMSGSIZE. The socket stays open for the next datagram.
TEST_F(SocketConnectionFunctionalityTest, oversizedDatagramKeepsUdpSocketOpen)
{
#ifdef _WIN32
    GTEST_SKIP() << "getErrorCode() does not map WSAEMSGSIZE to EMSGSIZE";
#endif
    KvsIpAddress localhost;
    PSocketConnection pSocketConnection = NULL, pPeer = NULL;
    std::vector<BYTE> datagram(64 * 1024);

    setLocalhost(&localhost);
    ASSERT_EQ(STATUS_SUCCESS, createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pPeer));
    setLocalhost(&localhost);
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSocketConnection));

    EXPECT_EQ(STATUS_SEND_DATA_FAILED, socketConnectionSendData(pSocketConnection, datagram.data(), (UINT32) datagram.size(), &pPeer->hostIpAddr));
    EXPECT_FALSE(socketConnectionIsClosed(pSocketConnection));
    EXPECT_EQ(STATUS_SUCCESS, socketConnectionSendData(pSocketConnection, datagram.data(), 100, &pPeer->hostIpAddr));

    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pSocketConnection));
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pPeer));
}

// An error about one datagram or its route drops the datagram. A UDP socket stays open for its other peers, and a TCP socket
// closes, because a TCP stream that lost part of a message cannot go on. Other errors close a UDP socket too.
TEST_F(SocketConnectionFunctionalityTest, datagramSendErrorsKeepOnlyUdpSocketOpen)
{
    if (!SendtoFailureInjection::isSupported()) {
        GTEST_SKIP() << "sendto() failures are injected on Linux only";
    }

    KvsIpAddress localhost;
    PSocketConnection pSocketConnection = NULL, pPeer = NULL;
    BYTE data[100] = {0};
    std::vector<INT32> errors = {EHOSTUNREACH, EADDRNOTAVAIL, EMSGSIZE};
#ifdef EHOSTDOWN
    errors.push_back(EHOSTDOWN);
#endif

    setLocalhost(&localhost);
    ASSERT_EQ(STATUS_SUCCESS, createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pPeer));
    setLocalhost(&localhost);
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSocketConnection));

    for (INT32 error : errors) {
        SendtoFailureInjection injection(pSocketConnection->localSocket, error, 1);
        EXPECT_EQ(STATUS_SEND_DATA_FAILED, socketConnectionSendData(pSocketConnection, data, SIZEOF(data), &pPeer->hostIpAddr)) << error;
        EXPECT_EQ(1, injection.failedSends()) << error;
        EXPECT_FALSE(socketConnectionIsClosed(pSocketConnection)) << error;
        EXPECT_EQ(STATUS_SUCCESS, socketConnectionSendData(pSocketConnection, data, SIZEOF(data), &pPeer->hostIpAddr)) << error;
    }

    // A TCP socket closes on the same errors. The test marks this socket as TCP, which is enough because the injected error
    // fails the send before it reaches the system.
    for (INT32 error : errors) {
        SendtoFailureInjection injection(pSocketConnection->localSocket, error, 1);
        pSocketConnection->protocol = KVS_SOCKET_PROTOCOL_TCP;
        EXPECT_EQ(STATUS_SEND_DATA_FAILED, socketSendDataWithRetry(pSocketConnection, data, SIZEOF(data), NULL, NULL)) << error;
        pSocketConnection->protocol = KVS_SOCKET_PROTOCOL_UDP;
        EXPECT_EQ(1, injection.failedSends()) << error;
        EXPECT_TRUE(socketConnectionIsClosed(pSocketConnection)) << error;
        ATOMIC_STORE_BOOL(&pSocketConnection->connectionClosed, FALSE);
    }

    {
        SendtoFailureInjection injection(pSocketConnection->localSocket, EBADF, 1);
        EXPECT_EQ(STATUS_SEND_DATA_FAILED, socketConnectionSendData(pSocketConnection, data, SIZEOF(data), &pPeer->hostIpAddr));
        EXPECT_EQ(1, injection.failedSends());
        EXPECT_TRUE(socketConnectionIsClosed(pSocketConnection));
        EXPECT_EQ(STATUS_SOCKET_CONNECTION_CLOSED_ALREADY, socketConnectionSendData(pSocketConnection, data, SIZEOF(data), &pPeer->hostIpAddr));
    }

    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pSocketConnection));
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pPeer));
}

typedef struct {
    std::atomic<bool> entered;
    std::atomic<bool> release;
    std::atomic<bool> returned;
    std::atomic<UINT32> calls;
    INT32 socketAfterBlock;
} BlockingReceiver;

static STATUS blockingOnData(UINT64 customData, PSocketConnection pSocketConnection, PBYTE pBuffer, UINT32 bufferLen, PKvsIpAddress pSrc,
                             PKvsIpAddress pDest)
{
    BlockingReceiver* pReceiver = (BlockingReceiver*) customData;
    UNUSED_PARAM(pBuffer);
    UNUSED_PARAM(bufferLen);
    UNUSED_PARAM(pSrc);
    UNUSED_PARAM(pDest);

    pReceiver->calls++;
    pReceiver->entered = true;
    while (!pReceiver->release) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    // The socket must still be valid while the listener runs its callback. A free that does not wait
    // for the listener makes this a heap-use-after-free, which AddressSanitizer reports.
    pReceiver->socketAfterBlock = pSocketConnection->localSocket;
    pReceiver->returned = true;
    return STATUS_SUCCESS;
}

// The listener is inside a receive callback for longer than the free timeout while the owner frees the socket.
// Before the hand-off, the free released the socket under the listener, which then used freed memory.
TEST_F(SocketConnectionFunctionalityTest, freeWhileListenerInReceiveCallback)
{
    KvsIpAddress localhost;
    PConnectionListener pConnectionListener = NULL;
    PSocketConnection pReceiverSocket = NULL, pSenderSocket = NULL;
    BlockingReceiver receiver;
    BYTE packet[16] = {0};
    UINT64 deadline;

    receiver.entered = false;
    receiver.release = false;
    receiver.returned = false;
    receiver.calls = 0;
    receiver.socketAfterBlock = -1;

    setLocalhost(&localhost);
    EXPECT_EQ(STATUS_SUCCESS, createConnectionListener(&pConnectionListener));
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerStart(pConnectionListener));
    ASSERT_EQ(STATUS_SUCCESS,
              createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, (UINT64) &receiver, blockingOnData, 0,
                                     &pReceiverSocket));
    ATOMIC_STORE_BOOL(&pReceiverSocket->receiveData, TRUE);
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerAddConnection(pConnectionListener, pReceiverSocket));
    ASSERT_EQ(STATUS_SUCCESS, createSocketConnection(KVS_IP_FAMILY_TYPE_IPV4, KVS_SOCKET_PROTOCOL_UDP, &localhost, NULL, 0, NULL, 0, &pSenderSocket));

    // Send until the listener picks a datagram up and blocks in the callback
    deadline = GETTIME() + 5 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!receiver.entered && GETTIME() < deadline) {
        socketConnectionSendData(pSenderSocket, packet, SIZEOF(packet), &pReceiverSocket->hostIpAddr);
        THREAD_SLEEP(50 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    ASSERT_TRUE(receiver.entered);
    // One more datagram queues on the socket while the callback blocks
    EXPECT_EQ(STATUS_SUCCESS, socketConnectionSendData(pSenderSocket, packet, SIZEOF(packet), &pReceiverSocket->hostIpAddr));

    // The owner removes and frees the socket. The free times out after one second and hands the socket to the listener.
    EXPECT_EQ(STATUS_SUCCESS, connectionListenerRemoveConnection(pConnectionListener, pReceiverSocket));
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pReceiverSocket));
    EXPECT_EQ(NULL, pReceiverSocket);

    // The callback returns and the listener releases, then frees, the socket
    receiver.release = true;
    deadline = GETTIME() + 5 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    while (!receiver.returned && GETTIME() < deadline) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_TRUE(receiver.returned);

    // freeConnectionListener joins the listener thread, so its release has run before the test ends
    EXPECT_EQ(STATUS_SUCCESS, freeConnectionListener(&pConnectionListener));
    // The listener delivers nothing more from a socket whose free has returned
    EXPECT_EQ(1, (UINT32) receiver.calls);
    EXPECT_EQ(STATUS_SUCCESS, freeSocketConnection(&pSenderSocket));
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
