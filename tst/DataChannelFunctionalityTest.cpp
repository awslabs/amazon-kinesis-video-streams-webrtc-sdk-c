#include "WebRTCClientTestFixture.h"

#ifdef ENABLE_DATA_CHANNEL
namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class DataChannelFunctionalityTest : public WebRtcClientTestBase {
  protected:
    // Sends messages of several packets each, once per cipher suite, and checks that they arrive whole
    VOID sendLargeMessagesWithEveryCipherSuite(BOOL enableSctpSnap);
};

// The remote peer's copy of a local in-band channel, keyed by the same stream id
static PKvsDataChannel remoteDataChannel(PRtcPeerConnection pRemotePc, PRtcDataChannel pLocalDataChannel)
{
    UINT64 hashValue = 0;

    if (STATUS_FAILED(hashTableGet(((PKvsPeerConnection) pRemotePc)->pDataChannels, ((PKvsDataChannel) pLocalDataChannel)->channelId, &hashValue))) {
        return NULL;
    }
    return (PKvsDataChannel) hashValue;
}

// Macro so we don't have to deal with scope capture
#define TEST_DATA_CHANNEL_MESSAGE "This is my test message"

struct RemoteOpen {
    std::mutex lock{};
    std::map<std::string, uint64_t> channels{};
};

// Create two PeerConnections and ensure DataChannels that were declared
// before signaling go to connected
TEST_F(DataChannelFunctionalityTest, createDataChannel_Disconnected)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferDataChannel = nullptr, pAnswerDataChannel = nullptr;
    SIZE_T datachannelLocalOpenCount = 0, msgCount = 0;
    RemoteOpen remoteOpen{};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
        auto remoteOpen = reinterpret_cast<RemoteOpen*>(customData);
        DLOGD("onDataChannel '%s'", pRtcDataChannel->name);
        std::string name(pRtcDataChannel->name);
        {
            std::lock_guard<std::mutex> lock(remoteOpen->lock);
            if (remoteOpen->channels.count(name) == 0) {
                remoteOpen->channels.emplace(name, 1u);
            } else {
                auto count = remoteOpen->channels.at(name);
                remoteOpen->channels.erase(name);
                remoteOpen->channels.emplace(name, count + 1);
            }
        }
        dataChannelSend(pRtcDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    };

    auto dataChannelOnOpenCallback = [](UINT64 customData, PRtcDataChannel pDataChannel) {
        UNUSED_PARAM(pDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    auto dataChannelOnMessageCallback = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        if (STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
            ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);

    // Create two DataChannels
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", nullptr, &pOfferDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "Answer PeerConnection", nullptr, &pAnswerDataChannel), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnOpen(pOfferDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until DataChannels connect and send a message
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&datachannelLocalOpenCount) + ATOMIC_LOAD(&msgCount)) != 4; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    ASSERT_EQ(ATOMIC_LOAD(&datachannelLocalOpenCount), 2);
    ASSERT_EQ(ATOMIC_LOAD(&msgCount), 2);
    ASSERT_EQ(2, remoteOpen.channels.size());
    ASSERT_EQ(1, remoteOpen.channels.count("Offer PeerConnection"));
    ASSERT_EQ(1, remoteOpen.channels.count("Answer PeerConnection"));
    ASSERT_EQ(1u, remoteOpen.channels.at("Offer PeerConnection"));
    ASSERT_EQ(1u, remoteOpen.channels.at("Answer PeerConnection"));
}

// When a message drops from a data channel, the connection should retry it
TEST_F(DataChannelFunctionalityTest, createDataChannel_RecoverFromDroppedMessage)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    // "offer" creates a data channel, answer just listens on it
    PRtcDataChannel pOfferDataChannel = nullptr;
    SIZE_T datachannelRemoteOpenCount = 0, msgCount = 0;
    struct OnOpenHandle {
        PSIZE_T datachannelRemoteOpenCount;
        PSIZE_T msgCount;
    };
    OnOpenHandle onOpenHandle{&datachannelRemoteOpenCount, &msgCount};
    // These variables need to be static so the lambda that uses them does not need to capture since lambdas with captures cannot
    // be converted to function pointers
    static bool dropNextMessage{false};
    static std::mutex dropMessageMutex{};
    static IceInboundPacketFunc iceInboundPacketCallback = nullptr;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Override the ice agent inbound packet callback to allow us to drop messages and simulate a flaky connection
    iceInboundPacketCallback = ((PKvsPeerConnection) answerPc)->pIceAgent->iceAgentCallbacks.inboundPacketFn;
    dropNextMessage = false; // do not drop any messages yet
    // Override the ice agent inbound packet callback to drop the first message, simulating
    // a peer that has stopped communicating without closing the connection
    const auto dropFirstInboundMessage = [](UINT64 customData, PBYTE pBuffer, UINT32 bufferLen) {
        std::lock_guard<std::mutex> lock{dropMessageMutex};
        if (dropNextMessage) {
            dropNextMessage = false;
            return;
        }

        iceInboundPacketCallback(customData, pBuffer, bufferLen);
    };
    ((PKvsPeerConnection) answerPc)->pIceAgent->iceAgentCallbacks.inboundPacketFn = dropFirstInboundMessage;

    // Needs to be static so onDataChannel can use it without capture
    static auto dataChannelOnMessageCallback = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        DLOGD("onDataChannelMessage '%s'", pMsg);
        if (STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
            ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
        auto handle = reinterpret_cast<OnOpenHandle*>(customData);
        ATOMIC_INCREMENT(handle->datachannelRemoteOpenCount);
        DLOGD("onDataChannel '%s'", pRtcDataChannel->name);
        // attach listener
        EXPECT_EQ(dataChannelOnMessage(pRtcDataChannel, (UINT64) handle->msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);
        // send a message to ensure the channel is working
        dataChannelSend(pRtcDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    };

    // Answer peer listens for data channels becoming available on which to attach the listener
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &onOpenHandle, onDataChannel), STATUS_SUCCESS);
    // Create a DataChannel from the offer to the answer peer
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", nullptr, &pOfferDataChannel), STATUS_SUCCESS);
    // Register listener on this side to ensure the channel is working before we simulate the failure
    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until DataChannel connects
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&datachannelRemoteOpenCount) + ATOMIC_LOAD(&msgCount)) != 2; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    // Assert that channels are open and messages are received before testing the dropped message edge case
    ASSERT_EQ(ATOMIC_LOAD(&datachannelRemoteOpenCount), 1);
    ASSERT_EQ(ATOMIC_LOAD(&msgCount), 1);

    // set up the ice agent to drop the next message, simulating a flaky connection
    {
        std::lock_guard<std::mutex> lock{dropMessageMutex};
        dropNextMessage = true;
    }

    // send a message that will be dropped
    dataChannelSend(pOfferDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));

    // busy wait for the message to be resent after being dropped
    for (auto i = 0; i <= 100 && ATOMIC_LOAD(&msgCount) != 2; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&answerPc);

    ASSERT_EQ(ATOMIC_LOAD(&msgCount), 2); // message should eventually make it through
}

// Fill the SCTP send buffer (by dropping all inbound to the peer so nothing is SACKed), then
// verify the buffered data drains and is delivered once the "network" recovers. This reproduces
// the exact failure mode described in PR #2319: with the send buffer full and no inbound packets,
// only the periodic SCTP timer can advance retransmission and clear the stall.
TEST_F(DataChannelFunctionalityTest, createDataChannel_RecoverFromFullSendBuffer)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    // "offer" creates a data channel and sends on it, "answer" just listens
    PRtcDataChannel pOfferDataChannel = nullptr;
    SIZE_T datachannelRemoteOpenCount = 0, answerMsgCount = 0;
    struct OnOpenHandle {
        PSIZE_T datachannelRemoteOpenCount;
        PSIZE_T answerMsgCount;
    };
    OnOpenHandle onOpenHandle{&datachannelRemoteOpenCount, &answerMsgCount};

    // Static so the capture-less lambdas (which are converted to function pointers) can reach them
    static bool dropAllInbound{false};
    static std::mutex dropMessageMutex{};
    static IceInboundPacketFunc iceInboundPacketCallback = nullptr;
    // Sub-MTU payload (fits in a single SCTP data chunk, no fragmentation). Sent repeatedly with
    // no draining, this fills the send buffer after a few hundred sends.
    static const UINT32 BIG_MSG_LEN = 1000;
    static BYTE bigMsg[BIG_MSG_LEN];
    MEMSET(bigMsg, 'A', BIG_MSG_LEN);

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Override the answer's ICE inbound callback so we can drop ALL inbound packets on demand,
    // simulating a peer that has stopped acknowledging without tearing down the connection
    iceInboundPacketCallback = ((PKvsPeerConnection) answerPc)->pIceAgent->iceAgentCallbacks.inboundPacketFn;
    dropAllInbound = false;
    const auto maybeDropInbound = [](UINT64 customData, PBYTE pBuffer, UINT32 bufferLen) {
        {
            std::lock_guard<std::mutex> lock{dropMessageMutex};
            if (dropAllInbound) {
                return; // drop everything: the answer never SACKs, so the offer's send buffer fills
            }
        }
        iceInboundPacketCallback(customData, pBuffer, bufferLen);
    };
    ((PKvsPeerConnection) answerPc)->pIceAgent->iceAgentCallbacks.inboundPacketFn = maybeDropInbound;

    // Answer counts every message it receives
    static auto answerOnMessage = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        UNUSED_PARAM(pMsg);
        UNUSED_PARAM(pMsgLen);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
        auto handle = reinterpret_cast<OnOpenHandle*>(customData);
        ATOMIC_INCREMENT(handle->datachannelRemoteOpenCount);
        DLOGD("onDataChannel '%s'", pRtcDataChannel->name);
        // attach listener; the answer does not send anything back
        EXPECT_EQ(dataChannelOnMessage(pRtcDataChannel, (UINT64) handle->answerMsgCount, answerOnMessage), STATUS_SUCCESS);
    };

    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &onOpenHandle, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", nullptr, &pOfferDataChannel), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until the DataChannel is open on the answer side
    for (auto i = 0; i <= 100 && ATOMIC_LOAD(&datachannelRemoteOpenCount) != 1; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }
    ASSERT_EQ(ATOMIC_LOAD(&datachannelRemoteOpenCount), 1);

    // Confirm the channel works end to end before injecting the fault
    EXPECT_EQ(dataChannelSend(pOfferDataChannel, TRUE, bigMsg, BIG_MSG_LEN), STATUS_SUCCESS);
    for (auto i = 0; i <= 100 && ATOMIC_LOAD(&answerMsgCount) != 1; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }
    ASSERT_EQ(ATOMIC_LOAD(&answerMsgCount), 1);
    SIZE_T baselineMsgCount = ATOMIC_LOAD(&answerMsgCount);

    // Fault: drop ALL inbound to the answer so nothing the offer sends is ever acknowledged
    {
        std::lock_guard<std::mutex> lock{dropMessageMutex};
        dropAllInbound = true;
    }

    // Send until the SCTP send buffer is full. On a non-blocking socket usrsctp_sendv returns < 0
    // once the buffer fills, which surfaces as STATUS_SCTP_SENDV_FAILED. This is the concrete,
    // observable proof that the send buffer actually filled up.
    UINT32 enqueued = 0;
    BOOL sendBufferFull = FALSE;
    for (UINT32 i = 0; i < 5000; i++) {
        STATUS sendStatus = dataChannelSend(pOfferDataChannel, TRUE, bigMsg, BIG_MSG_LEN);
        if (sendStatus == STATUS_SUCCESS) {
            enqueued++;
        } else {
            DLOGI("Send buffer full after %u enqueued messages (status 0x%08x)", enqueued, sendStatus);
            sendBufferFull = TRUE;
            break;
        }
    }
    // VALIDATION: the send buffer must have actually filled up for this test to be meaningful
    ASSERT_TRUE(sendBufferFull) << "send buffer never filled; test precondition not met";
    ASSERT_GT(enqueued, 0u);

    // While the fault is active, none of the buffered data can reach the answer
    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);
    ASSERT_EQ(ATOMIC_LOAD(&answerMsgCount), baselineMsgCount) << "data should not flow while all inbound is dropped";

    // Network recovers: stop dropping. From here only the periodic SCTP timer can drive the
    // retransmission of the buffered data, since the answer sends nothing on its own.
    {
        std::lock_guard<std::mutex> lock{dropMessageMutex};
        dropAllInbound = false;
    }

    // Busy wait for all enqueued messages to drain through to the answer
    SIZE_T expected = baselineMsgCount + enqueued;
    for (auto i = 0; i <= 100 && ATOMIC_LOAD(&answerMsgCount) < expected; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&answerPc);

    // The stalled, buffered data should have fully recovered once the network came back
    ASSERT_EQ(ATOMIC_LOAD(&answerMsgCount), expected);
}

TEST_F(DataChannelFunctionalityTest, dataChannelSendRecvMessageAfterDtlsCompleted)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferDataChannel = nullptr, pAnswerDataChannel = nullptr;
    SIZE_T pOfferRemoteDataChannel = 0, pAnswerRemoteDataChannel = 0;
    SIZE_T datachannelLocalOpenCount = 0, msgCount = 0;
    BOOL dtlsCompleted = FALSE;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) { ATOMIC_STORE((PSIZE_T)customData, reinterpret_cast<UINT64>(pRtcDataChannel)); };

    auto dataChannelOnOpenCallback = [](UINT64 customData, PRtcDataChannel pDataChannel) {
        UNUSED_PARAM(pDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    auto dataChannelOnMessageCallback = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        if (STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
            ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &pOfferRemoteDataChannel, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &pAnswerRemoteDataChannel, onDataChannel), STATUS_SUCCESS);

    // Create two DataChannels
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", nullptr, &pOfferDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "Answer PeerConnection", nullptr, &pAnswerDataChannel), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnOpen(pOfferDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until remote channel open and dtls completed
    for (auto i = 0; i <= 100 &&
         (dtlsSessionIsInitFinished(((PKvsPeerConnection) offerPc)->pDtlsSession, &dtlsCompleted) || ATOMIC_LOAD(&pOfferRemoteDataChannel) == 0);
         i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    EXPECT_EQ(dtlsCompleted, TRUE);
    EXPECT_TRUE(ATOMIC_LOAD(&pOfferRemoteDataChannel) != 0);

    EXPECT_EQ(dataChannelSend((PRtcDataChannel) ATOMIC_LOAD(&pOfferRemoteDataChannel), FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE,
                              STRLEN(TEST_DATA_CHANNEL_MESSAGE)),
              STATUS_SUCCESS);

    /* wait until the channel message is received */
    for (auto i = 0; i <= 5 && ATOMIC_LOAD(&msgCount) == 0; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }
    EXPECT_EQ(ATOMIC_LOAD(&msgCount), 1);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(DataChannelFunctionalityTest, createDataChannel_PartialReliabilityUnorderedMaxPacketLifeTimeParameterSet)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferDataChannel = nullptr, pAnswerDataChannel = nullptr;
    SIZE_T datachannelLocalOpenCount = 0, msgCount = 0;
    RtcDataChannelInit rtcDataChannelInit;
    MEMSET(&rtcDataChannelInit, 0x00, SIZEOF(RtcDataChannelInit));
    struct sctp_sendv_spa spa;
    PKvsDataChannel pKvsDataChannel = NULL;
    RemoteOpen remoteOpen{};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Set partial reliability parameters
    NULLABLE_SET_VALUE(rtcDataChannelInit.maxPacketLifeTime, 1234);
    NULLABLE_SET_EMPTY(rtcDataChannelInit.maxRetransmits);
    rtcDataChannelInit.ordered = FALSE;

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
      auto remoteOpen = reinterpret_cast<RemoteOpen*>(customData);
      DLOGD("onDataChannel '%s'", pRtcDataChannel->name);
      std::string name(pRtcDataChannel->name);
      {
          std::lock_guard<std::mutex> lock(remoteOpen->lock);
          if (remoteOpen->channels.count(name) == 0) {
              remoteOpen->channels.emplace(name, 1u);
          } else {
              auto count = remoteOpen->channels.at(name);
              remoteOpen->channels.erase(name);
              remoteOpen->channels.emplace(name, count + 1);
          }
      }
      dataChannelSend(pRtcDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    };

    auto dataChannelOnOpenCallback = [](UINT64 customData, PRtcDataChannel pDataChannel) {
        UNUSED_PARAM(pDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    auto dataChannelOnMessageCallback = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        if (STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
          ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);

    // Create two DataChannels
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", &rtcDataChannelInit, &pOfferDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "Answer PeerConnection", NULL, &pAnswerDataChannel), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnOpen(pOfferDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until DataChannels connect and send a message
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&datachannelLocalOpenCount) + ATOMIC_LOAD(&msgCount)) != 4 ; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }
    // Close the connection to avoid data race while accessing SctpSession
    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    // The offerer sends with its own settings; the answerer's copy of the channel learned them from the DCEP
    pKvsDataChannel = (PKvsDataChannel) pOfferDataChannel;
    sctpSessionSetSendInfo(&spa, pKvsDataChannel->channelId, FALSE, &pKvsDataChannel->rtcDataChannelInit, FALSE);
    ASSERT_EQ(spa.sendv_sndinfo.snd_flags, SCTP_UNORDERED);
    ASSERT_EQ(spa.sendv_flags & SCTP_SEND_PRINFO_VALID, (UINT32) SCTP_SEND_PRINFO_VALID);
    ASSERT_EQ(spa.sendv_prinfo.pr_policy, SCTP_PR_SCTP_TTL);
    ASSERT_EQ(spa.sendv_prinfo.pr_value, rtcDataChannelInit.maxPacketLifeTime.value);

    pKvsDataChannel = remoteDataChannel(answerPc, pOfferDataChannel);
    ASSERT_TRUE(pKvsDataChannel != NULL);
    ASSERT_EQ(pKvsDataChannel->rtcDataChannelInit.ordered, rtcDataChannelInit.ordered);
    ASSERT_FALSE(NULLABLE_CHECK_EMPTY(pKvsDataChannel->rtcDataChannelInit.maxPacketLifeTime));
    ASSERT_EQ(pKvsDataChannel->rtcDataChannelInit.maxPacketLifeTime.value, rtcDataChannelInit.maxPacketLifeTime.value);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(DataChannelFunctionalityTest, createDataChannel_PartialReliabilityUnOrderedMaxRetransmitsParameterSet)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferDataChannel = nullptr, pAnswerDataChannel = nullptr;
    SIZE_T datachannelLocalOpenCount = 0, msgCount = 0;
    RtcDataChannelInit rtcDataChannelInit;
    MEMSET(&rtcDataChannelInit, 0x00, SIZEOF(RtcDataChannelInit));
    struct sctp_sendv_spa spa;
    PKvsDataChannel pKvsDataChannel = NULL;
    RemoteOpen remoteOpen{};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Set partial reliability parameters
    NULLABLE_SET_VALUE(rtcDataChannelInit.maxRetransmits, 5);
    NULLABLE_SET_EMPTY(rtcDataChannelInit.maxPacketLifeTime);
    rtcDataChannelInit.ordered = FALSE;

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
      auto remoteOpen = reinterpret_cast<RemoteOpen*>(customData);
      DLOGD("onDataChannel '%s'", pRtcDataChannel->name);
      std::string name(pRtcDataChannel->name);
      {
          std::lock_guard<std::mutex> lock(remoteOpen->lock);
          if (remoteOpen->channels.count(name) == 0) {
              remoteOpen->channels.emplace(name, 1u);
          } else {
              auto count = remoteOpen->channels.at(name);
              remoteOpen->channels.erase(name);
              remoteOpen->channels.emplace(name, count + 1);
          }
      }
      dataChannelSend(pRtcDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    };

    auto dataChannelOnOpenCallback = [](UINT64 customData, PRtcDataChannel pDataChannel) {
        UNUSED_PARAM(pDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    auto dataChannelOnMessageCallback = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        if (STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
          ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);

    // Create two DataChannels
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", &rtcDataChannelInit, &pOfferDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "Answer PeerConnection", NULL, &pAnswerDataChannel), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnOpen(pOfferDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until DataChannels connect and send a message
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&datachannelLocalOpenCount) + ATOMIC_LOAD(&msgCount)) != 4 ; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    // Close the connection to avoid data race while accessing SctpSession
    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    // The offerer sends with its own settings; the answerer's copy of the channel learned them from the DCEP
    pKvsDataChannel = (PKvsDataChannel) pOfferDataChannel;
    sctpSessionSetSendInfo(&spa, pKvsDataChannel->channelId, FALSE, &pKvsDataChannel->rtcDataChannelInit, FALSE);
    ASSERT_EQ(spa.sendv_sndinfo.snd_flags, SCTP_UNORDERED);
    ASSERT_EQ(spa.sendv_flags & SCTP_SEND_PRINFO_VALID, (UINT32) SCTP_SEND_PRINFO_VALID);
    ASSERT_EQ(spa.sendv_prinfo.pr_policy, SCTP_PR_SCTP_RTX);
    ASSERT_EQ(spa.sendv_prinfo.pr_value, rtcDataChannelInit.maxRetransmits.value);

    pKvsDataChannel = remoteDataChannel(answerPc, pOfferDataChannel);
    ASSERT_TRUE(pKvsDataChannel != NULL);
    ASSERT_EQ(pKvsDataChannel->rtcDataChannelInit.ordered, rtcDataChannelInit.ordered);
    ASSERT_FALSE(NULLABLE_CHECK_EMPTY(pKvsDataChannel->rtcDataChannelInit.maxRetransmits));
    ASSERT_EQ(pKvsDataChannel->rtcDataChannelInit.maxRetransmits.value, rtcDataChannelInit.maxRetransmits.value);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(DataChannelFunctionalityTest, createDataChannel_PartialReliabilityOrderedMaxPacketLifeTimeParameterSet)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferDataChannel = nullptr, pAnswerDataChannel = nullptr;
    SIZE_T datachannelLocalOpenCount = 0, msgCount = 0;
    RtcDataChannelInit rtcDataChannelInit;
    MEMSET(&rtcDataChannelInit, 0x00, SIZEOF(RtcDataChannelInit));
    struct sctp_sendv_spa spa;
    PKvsDataChannel pKvsDataChannel = NULL;
    RemoteOpen remoteOpen{};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Set partial reliability parameters
    NULLABLE_SET_VALUE(rtcDataChannelInit.maxPacketLifeTime, 1234);
    NULLABLE_SET_EMPTY(rtcDataChannelInit.maxRetransmits);
    rtcDataChannelInit.ordered = TRUE;

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
      auto remoteOpen = reinterpret_cast<RemoteOpen*>(customData);
      DLOGD("onDataChannel '%s'", pRtcDataChannel->name);
      std::string name(pRtcDataChannel->name);
      {
          std::lock_guard<std::mutex> lock(remoteOpen->lock);
          if (remoteOpen->channels.count(name) == 0) {
              remoteOpen->channels.emplace(name, 1u);
          } else {
              auto count = remoteOpen->channels.at(name);
              remoteOpen->channels.erase(name);
              remoteOpen->channels.emplace(name, count + 1);
          }
      }
      dataChannelSend(pRtcDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    };

    auto dataChannelOnOpenCallback = [](UINT64 customData, PRtcDataChannel pDataChannel) {
        UNUSED_PARAM(pDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    auto dataChannelOnMessageCallback = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        if (STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
          ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);

    // Create two DataChannels
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", &rtcDataChannelInit, &pOfferDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "Answer PeerConnection", NULL, &pAnswerDataChannel), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnOpen(pOfferDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until DataChannels connect and send a message
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&datachannelLocalOpenCount) + ATOMIC_LOAD(&msgCount)) != 4 ; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    // Close the connection to avoid data race while accessing SctpSession
    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    // The offerer sends with its own settings; the answerer's copy of the channel learned them from the DCEP
    pKvsDataChannel = (PKvsDataChannel) pOfferDataChannel;
    sctpSessionSetSendInfo(&spa, pKvsDataChannel->channelId, FALSE, &pKvsDataChannel->rtcDataChannelInit, FALSE);
    ASSERT_NE(spa.sendv_sndinfo.snd_flags, SCTP_UNORDERED);
    ASSERT_EQ(spa.sendv_flags & SCTP_SEND_PRINFO_VALID, (UINT32) SCTP_SEND_PRINFO_VALID);
    ASSERT_EQ(spa.sendv_prinfo.pr_policy, SCTP_PR_SCTP_TTL);
    ASSERT_EQ(spa.sendv_prinfo.pr_value, rtcDataChannelInit.maxPacketLifeTime.value);

    pKvsDataChannel = remoteDataChannel(answerPc, pOfferDataChannel);
    ASSERT_TRUE(pKvsDataChannel != NULL);
    ASSERT_EQ(pKvsDataChannel->rtcDataChannelInit.ordered, rtcDataChannelInit.ordered);
    ASSERT_FALSE(NULLABLE_CHECK_EMPTY(pKvsDataChannel->rtcDataChannelInit.maxPacketLifeTime));
    ASSERT_EQ(pKvsDataChannel->rtcDataChannelInit.maxPacketLifeTime.value, rtcDataChannelInit.maxPacketLifeTime.value);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(DataChannelFunctionalityTest, createDataChannel_PartialReliabilityOrderedMaxRetransmitsParameterSet)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferDataChannel = nullptr, pAnswerDataChannel = nullptr;
    SIZE_T datachannelLocalOpenCount = 0, msgCount = 0;
    RtcDataChannelInit rtcDataChannelInit;
    MEMSET(&rtcDataChannelInit, 0x00, SIZEOF(RtcDataChannelInit));
    struct sctp_sendv_spa spa;
    PKvsDataChannel pKvsDataChannel = NULL;
    RemoteOpen remoteOpen{};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Set partial reliability parameters
    NULLABLE_SET_VALUE(rtcDataChannelInit.maxRetransmits, 5);
    NULLABLE_SET_EMPTY(rtcDataChannelInit.maxPacketLifeTime);
    rtcDataChannelInit.ordered = TRUE;

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
      auto remoteOpen = reinterpret_cast<RemoteOpen*>(customData);
      DLOGD("onDataChannel '%s'", pRtcDataChannel->name);
      std::string name(pRtcDataChannel->name);
      {
          std::lock_guard<std::mutex> lock(remoteOpen->lock);
          if (remoteOpen->channels.count(name) == 0) {
              remoteOpen->channels.emplace(name, 1u);
          } else {
              auto count = remoteOpen->channels.at(name);
              remoteOpen->channels.erase(name);
              remoteOpen->channels.emplace(name, count + 1);
          }
      }
      dataChannelSend(pRtcDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    };

    auto dataChannelOnOpenCallback = [](UINT64 customData, PRtcDataChannel pDataChannel) {
        UNUSED_PARAM(pDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    auto dataChannelOnMessageCallback = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        if (STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
          ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);

    // Create two DataChannels
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", &rtcDataChannelInit, &pOfferDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "Answer PeerConnection", NULL, &pAnswerDataChannel), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnOpen(pOfferDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until DataChannels connect and send a message
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&datachannelLocalOpenCount) + ATOMIC_LOAD(&msgCount)) != 4 ; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    // Close the connection to avoid data race while accessing SctpSession
    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    // The offerer sends with its own settings; the answerer's copy of the channel learned them from the DCEP
    pKvsDataChannel = (PKvsDataChannel) pOfferDataChannel;
    sctpSessionSetSendInfo(&spa, pKvsDataChannel->channelId, FALSE, &pKvsDataChannel->rtcDataChannelInit, FALSE);
    ASSERT_NE(spa.sendv_sndinfo.snd_flags, SCTP_UNORDERED);
    ASSERT_EQ(spa.sendv_flags & SCTP_SEND_PRINFO_VALID, (UINT32) SCTP_SEND_PRINFO_VALID);
    ASSERT_EQ(spa.sendv_prinfo.pr_policy, SCTP_PR_SCTP_RTX);
    ASSERT_EQ(spa.sendv_prinfo.pr_value, rtcDataChannelInit.maxRetransmits.value);

    pKvsDataChannel = remoteDataChannel(answerPc, pOfferDataChannel);
    ASSERT_TRUE(pKvsDataChannel != NULL);
    ASSERT_EQ(pKvsDataChannel->rtcDataChannelInit.ordered, rtcDataChannelInit.ordered);
    ASSERT_FALSE(NULLABLE_CHECK_EMPTY(pKvsDataChannel->rtcDataChannelInit.maxRetransmits));
    ASSERT_EQ(pKvsDataChannel->rtcDataChannelInit.maxRetransmits.value, rtcDataChannelInit.maxRetransmits.value);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(DataChannelFunctionalityTest, createDataChannel_DataChannelMetricsTest)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferDataChannel = nullptr, pAnswerDataChannel = nullptr;
    volatile SIZE_T datachannelLocalOpenCount = 0, msgCount = 0;
    RemoteOpen remoteOpen{};
    RtcStats rtcMetrics;
    rtcMetrics.requestedTypeOfStats = RTC_STATS_TYPE_DATA_CHANNEL;

    EXPECT_EQ(rtcPeerConnectionGetMetrics(NULL, NULL, NULL), STATUS_NULL_ARG);

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
        auto remoteOpen = reinterpret_cast<RemoteOpen*>(customData);
        DLOGD("onDataChannel '%s'", pRtcDataChannel->name);
        std::string name(pRtcDataChannel->name);
        {
            std::lock_guard<std::mutex> lock(remoteOpen->lock);
            if (remoteOpen->channels.count(name) == 0) {
                remoteOpen->channels.emplace(name, 1u);
            } else {
                auto count = remoteOpen->channels.at(name);
                remoteOpen->channels.erase(name);
                remoteOpen->channels.emplace(name, count + 1);
            }
        }
        dataChannelSend(pRtcDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    };

    auto dataChannelOnOpenCallback = [](UINT64 customData, PRtcDataChannel pDataChannel) {
        UNUSED_PARAM(pDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    auto dataChannelOnMessageCallback = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        if (STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
            ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &remoteOpen, onDataChannel), STATUS_SUCCESS);

    // Create two DataChannels
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "Offer PeerConnection", nullptr, &pOfferDataChannel), STATUS_SUCCESS);
    rtcMetrics.rtcStatsObject.rtcDataChannelStats.dataChannelIdentifier = pOfferDataChannel->id;
    EXPECT_EQ(rtcPeerConnectionGetMetrics(offerPc, NULL, &rtcMetrics), STATUS_SUCCESS);
    EXPECT_EQ(rtcMetrics.rtcStatsObject.rtcDataChannelStats.state, RTC_DATA_CHANNEL_STATE_CONNECTING);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "Answer PeerConnection", nullptr, &pAnswerDataChannel), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnOpen(pOfferDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerDataChannel, (UINT64) &datachannelLocalOpenCount, dataChannelOnOpenCallback), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerDataChannel, (UINT64) &msgCount, dataChannelOnMessageCallback), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    // Busy wait until DataChannels connect and send a message
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&datachannelLocalOpenCount) + ATOMIC_LOAD(&msgCount)) != 4; i++) {
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);
    }
    EXPECT_EQ(rtcPeerConnectionGetMetrics(offerPc, NULL, &rtcMetrics), STATUS_SUCCESS);
    EXPECT_EQ(rtcMetrics.rtcStatsObject.rtcDataChannelStats.bytesReceived, 0);
    EXPECT_EQ(rtcMetrics.rtcStatsObject.rtcDataChannelStats.messagesReceived, 0);
    EXPECT_EQ(rtcMetrics.rtcStatsObject.rtcDataChannelStats.bytesSent, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    EXPECT_EQ(rtcMetrics.rtcStatsObject.rtcDataChannelStats.messagesSent, 1);
    EXPECT_EQ(rtcMetrics.rtcStatsObject.rtcDataChannelStats.state, RTC_DATA_CHANNEL_STATE_OPEN);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(DataChannelFunctionalityTest, dataChannelOpen_OversizedNameIsRejected)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    UINT32 oversizedLen = MAX_DATA_CHANNEL_NAME_LEN + 100;
    BYTE oversizedName[MAX_DATA_CHANNEL_NAME_LEN + 100];
    volatile SIZE_T onDataChannelCount = 0;
    RtcDataChannelInit remoteInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(oversizedName, 'A', oversizedLen);

    EXPECT_EQ(createPeerConnection(&configuration, &pPeerConnection), STATUS_SUCCESS);
    pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    auto onDataChannelCb = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
        UNUSED_PARAM(pRtcDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    EXPECT_EQ(peerConnectionOnDataChannel(pPeerConnection, (UINT64) &onDataChannelCount, onDataChannelCb), STATUS_SUCCESS);

    MEMSET(&remoteInit, 0x00, SIZEOF(remoteInit));
    onSctpSessionDataChannelOpen((UINT64) pKvsPeerConnection, 0, oversizedName, oversizedLen, &remoteInit);

    EXPECT_EQ(ATOMIC_LOAD(&onDataChannelCount), 0);

    UINT64 hashValue = 0;
    EXPECT_NE(hashTableGet(pKvsPeerConnection->pDataChannels, 0, &hashValue), STATUS_SUCCESS);

    freePeerConnection(&pPeerConnection);
}

TEST_F(DataChannelFunctionalityTest, dataChannelOpen_NormalNameIsPreserved)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    const CHAR normalName[] = "my-data-channel";
    UINT32 nameLen = STRLEN(normalName);
    volatile SIZE_T onDataChannelCount = 0;
    RtcDataChannelInit remoteInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &pPeerConnection), STATUS_SUCCESS);
    pKvsPeerConnection = (PKvsPeerConnection) pPeerConnection;

    auto onDataChannelCb = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
        UNUSED_PARAM(pRtcDataChannel);
        ATOMIC_INCREMENT((PSIZE_T) customData);
    };

    EXPECT_EQ(peerConnectionOnDataChannel(pPeerConnection, (UINT64) &onDataChannelCount, onDataChannelCb), STATUS_SUCCESS);

    MEMSET(&remoteInit, 0x00, SIZEOF(remoteInit));
    onSctpSessionDataChannelOpen((UINT64) pKvsPeerConnection, 0, (PBYTE) normalName, nameLen, &remoteInit);

    EXPECT_EQ(ATOMIC_LOAD(&onDataChannelCount), 1);

    UINT64 hashValue = 0;
    EXPECT_EQ(hashTableGet(pKvsPeerConnection->pDataChannels, 0, &hashValue), STATUS_SUCCESS);
    PKvsDataChannel pKvsDataChannel = (PKvsDataChannel) hashValue;

    EXPECT_EQ(STRLEN(pKvsDataChannel->dataChannel.name), nameLen);
    EXPECT_EQ(STRNCMP(pKvsDataChannel->dataChannel.name, normalName, nameLen), 0);
    EXPECT_EQ(STRNCMP(pKvsDataChannel->rtcDataChannelDiagnostics.label, normalName, nameLen), 0);

    freePeerConnection(&pPeerConnection);
}

struct NegotiatedCounters {
    volatile SIZE_T open = 0;
    volatile SIZE_T msg = 0;
    volatile SIZE_T remoteOpen = 0;
};

static VOID negotiatedOnOpen(UINT64 customData, PRtcDataChannel pDataChannel)
{
    UNUSED_PARAM(pDataChannel);
    ATOMIC_INCREMENT((PSIZE_T) & ((NegotiatedCounters*) customData)->open);
}

static VOID negotiatedOnMessage(UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen)
{
    UNUSED_PARAM(pDataChannel);
    UNUSED_PARAM(isBinary);
    if (pMsgLen == STRLEN(TEST_DATA_CHANNEL_MESSAGE) && STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
        ATOMIC_INCREMENT((PSIZE_T) & ((NegotiatedCounters*) customData)->msg);
    }
}

static VOID negotiatedOnRemoteDataChannel(UINT64 customData, PRtcDataChannel pRtcDataChannel)
{
    UNUSED_PARAM(pRtcDataChannel);
    ATOMIC_INCREMENT((PSIZE_T) & ((NegotiatedCounters*) customData)->remoteOpen);
}

static VOID initNegotiated(PRtcDataChannelInit pInit, UINT16 id)
{
    MEMSET(pInit, 0x00, SIZEOF(RtcDataChannelInit));
    pInit->ordered = TRUE;
    NULLABLE_SET_EMPTY(pInit->maxPacketLifeTime);
    NULLABLE_SET_EMPTY(pInit->maxRetransmits);
    pInit->negotiated = TRUE;
    NULLABLE_SET_VALUE(pInit->id, id);
}

TEST_F(DataChannelFunctionalityTest, createDataChannel_NegotiatedRequiresId)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    PRtcDataChannel pDc = NULL;
    RtcDataChannelInit init;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &pc), STATUS_SUCCESS);
    initNegotiated(&init, 3);
    NULLABLE_SET_EMPTY(init.id);
    EXPECT_EQ(STATUS_INVALID_ARG, createDataChannel(pc, (PCHAR) "negotiated", &init, &pDc));
    freePeerConnection(&pc);
}

TEST_F(DataChannelFunctionalityTest, createDataChannel_NegotiatedIdChecks)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    PRtcDataChannel pDc = NULL, pDc2 = NULL;
    RtcDataChannelInit init;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &pc), STATUS_SUCCESS);
    // Outside the streams the association negotiates
    initNegotiated(&init, SCTP_MAX_STREAMS);
    EXPECT_EQ(STATUS_INVALID_ARG, createDataChannel(pc, (PCHAR) "too-high", &init, &pDc));
    // The same negotiated id twice before the association exists
    initNegotiated(&init, 7);
    EXPECT_EQ(STATUS_SUCCESS, createDataChannel(pc, (PCHAR) "first", &init, &pDc));
    EXPECT_EQ(STATUS_SCTP_STREAM_ID_IN_USE, createDataChannel(pc, (PCHAR) "duplicate", &init, &pDc2));
    freePeerConnection(&pc);
}

// Negotiated channels (RFC 8832 section 5) created before signaling open on both sides without DCEP, keep their id,
// and coexist with an in-band channel.
TEST_F(DataChannelFunctionalityTest, createDataChannel_NegotiatedBeforeConnect)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferNeg = NULL, pAnswerNeg = NULL, pOfferInband = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters offer, answer, inband;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &offer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &answer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);

    // id 0 would also be the first in-band id of the DTLS client; the in-band channel must be moved out of its way
    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "negotiated", &init, &pOfferNeg), STATUS_SUCCESS);
    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "negotiated", &init, &pAnswerNeg), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "inband", NULL, &pOfferInband), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelOnOpen(pOfferNeg, (UINT64) &offer, negotiatedOnOpen), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerNeg, (UINT64) &answer, negotiatedOnOpen), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pOfferInband, (UINT64) &inband, negotiatedOnOpen), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pOfferNeg, (UINT64) &offer, negotiatedOnMessage), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerNeg, (UINT64) &answer, negotiatedOnMessage), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&offer.open) + ATOMIC_LOAD(&answer.open) + ATOMIC_LOAD(&inband.open) != 3 || ATOMIC_LOAD(&answer.remoteOpen) != 1); i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(1, ATOMIC_LOAD(&offer.open));
    EXPECT_EQ(1, ATOMIC_LOAD(&answer.open));
    EXPECT_EQ(1, ATOMIC_LOAD(&inband.open));
    EXPECT_EQ(0, pOfferNeg->id);
    EXPECT_EQ(0, pAnswerNeg->id);
    EXPECT_NE(0, pOfferInband->id);

    EXPECT_EQ(dataChannelSend(pOfferNeg, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE)), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelSend(pAnswerNeg, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE)), STATUS_SUCCESS);
    for (auto i = 0; i <= 50 && ATOMIC_LOAD(&offer.msg) + ATOMIC_LOAD(&answer.msg) != 2; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    EXPECT_EQ(1, ATOMIC_LOAD(&offer.msg));
    EXPECT_EQ(1, ATOMIC_LOAD(&answer.msg));
    // Only the in-band channel is announced to the remote; the negotiated one sends no DATA_CHANNEL_OPEN
    EXPECT_EQ(1, ATOMIC_LOAD(&answer.remoteOpen));
    EXPECT_EQ(0, ATOMIC_LOAD(&offer.remoteOpen));
}

// Context for an onOpen callback that creates a second negotiated channel on the same peer connection.
struct ReentrantOpen {
    PRtcPeerConnection pc;
    PRtcDataChannel pSecond;
    STATUS createStatus;
    volatile SIZE_T firstOpen;
    volatile SIZE_T secondOpen;
};

static VOID reentrantSecondOnOpen(UINT64 customData, PRtcDataChannel pDataChannel)
{
    UNUSED_PARAM(pDataChannel);
    ATOMIC_INCREMENT(&((ReentrantOpen*) customData)->secondOpen);
}

static VOID reentrantFirstOnOpen(UINT64 customData, PRtcDataChannel pDataChannel)
{
    ReentrantOpen* ctx = (ReentrantOpen*) customData;
    RtcDataChannelInit init;

    UNUSED_PARAM(pDataChannel);
    ATOMIC_INCREMENT(&ctx->firstOpen);
    // Runs while the association is being set up; the channel table must not be locked or iterated here
    initNegotiated(&init, 4);
    ctx->createStatus = createDataChannel(ctx->pc, (PCHAR) "second", &init, &ctx->pSecond);
    if (STATUS_SUCCEEDED(ctx->createStatus)) {
        dataChannelOnOpen(ctx->pSecond, customData, reentrantSecondOnOpen);
    }
}

// onOpen is called outside the peer connection's data channel lock: a callback that creates another channel
// neither deadlocks nor modifies the table while it is being walked.
TEST_F(DataChannelFunctionalityTest, createDataChannel_FromOnOpenCallback)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferNeg = NULL, pAnswerNeg = NULL;
    RtcDataChannelInit init;
    ReentrantOpen ctx{};

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    ctx.pc = offerPc;
    ctx.createStatus = STATUS_INTERNAL_ERROR;

    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "first", &init, &pOfferNeg), STATUS_SUCCESS);
    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "first", &init, &pAnswerNeg), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pOfferNeg, (UINT64) &ctx, reentrantFirstOnOpen), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&ctx.firstOpen) != 1 || ATOMIC_LOAD(&ctx.secondOpen) != 1); i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(1, ATOMIC_LOAD(&ctx.firstOpen));
    EXPECT_EQ(STATUS_SUCCESS, ctx.createStatus);
    EXPECT_EQ(1, ATOMIC_LOAD(&ctx.secondOpen));
    ASSERT_NE(nullptr, ctx.pSecond);
    EXPECT_EQ(4, ctx.pSecond->id);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// A negotiated channel can be added once the SCTP association is up (e.g. an SFU handing out the stream id later);
// dataChannelOnOpen fires right away. In-band channels are still rejected at that point.
TEST_F(DataChannelFunctionalityTest, createDataChannel_NegotiatedAfterConnect)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferNeg = NULL, pAnswerNeg = NULL, pOfferInband = NULL, pDc = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters offer, answer, inband;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &offer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &answer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "inband", NULL, &pOfferInband), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pOfferInband, (UINT64) &inband, negotiatedOnOpen), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    for (auto i = 0; i <= 100 && (ATOMIC_LOAD(&inband.open) != 1 || ATOMIC_LOAD(&answer.remoteOpen) != 1); i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    ASSERT_EQ(1, ATOMIC_LOAD(&answer.remoteOpen));

    initNegotiated(&init, 20);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "late", &init, &pOfferNeg), STATUS_SUCCESS);
    initNegotiated(&init, 20);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "late", &init, &pAnswerNeg), STATUS_SUCCESS);
    EXPECT_EQ(20, pOfferNeg->id);

    // duplicate stream id and late in-band channel are refused
    initNegotiated(&init, 20);
    EXPECT_EQ(STATUS_SCTP_STREAM_ID_IN_USE, createDataChannel(offerPc, (PCHAR) "dup", &init, &pDc));
    EXPECT_EQ(STATUS_INVALID_OPERATION, createDataChannel(offerPc, (PCHAR) "late-inband", NULL, &pDc));

    EXPECT_EQ(dataChannelOnOpen(pOfferNeg, (UINT64) &offer, negotiatedOnOpen), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pAnswerNeg, (UINT64) &answer, negotiatedOnOpen), STATUS_SUCCESS);
    EXPECT_EQ(1, ATOMIC_LOAD(&offer.open));
    EXPECT_EQ(1, ATOMIC_LOAD(&answer.open));
    EXPECT_EQ(dataChannelOnMessage(pOfferNeg, (UINT64) &offer, negotiatedOnMessage), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerNeg, (UINT64) &answer, negotiatedOnMessage), STATUS_SUCCESS);

    EXPECT_EQ(dataChannelSend(pOfferNeg, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE)), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelSend(pAnswerNeg, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE)), STATUS_SUCCESS);
    for (auto i = 0; i <= 50 && ATOMIC_LOAD(&offer.msg) + ATOMIC_LOAD(&answer.msg) != 2; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    EXPECT_EQ(1, ATOMIC_LOAD(&offer.msg));
    EXPECT_EQ(1, ATOMIC_LOAD(&answer.msg));
    EXPECT_EQ(0, ATOMIC_LOAD(&offer.remoteOpen));
    EXPECT_EQ(1, ATOMIC_LOAD(&answer.remoteOpen));
}

struct ReceivedMessages {
    std::mutex lock;
    std::vector<std::string> messages;
};

static VOID recordMessage(UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen)
{
    ReceivedMessages* pReceived = (ReceivedMessages*) customData;
    UNUSED_PARAM(pDataChannel);
    UNUSED_PARAM(isBinary);
    std::lock_guard<std::mutex> guard(pReceived->lock);
    pReceived->messages.emplace_back((PCHAR) pMsg, pMsgLen);
}

static SIZE_T receivedCount(ReceivedMessages* pReceived)
{
    std::lock_guard<std::mutex> guard(pReceived->lock);
    return pReceived->messages.size();
}

// Both callbacks of a channel created with createDataChannelWithCallbacks share one customData
struct CallbackReceiver {
    ReceivedMessages received;
    volatile SIZE_T open = 0;
};

static VOID receiverOnOpen(UINT64 customData, PRtcDataChannel pDataChannel)
{
    UNUSED_PARAM(pDataChannel);
    ATOMIC_INCREMENT(&((CallbackReceiver*) customData)->open);
}

static VOID receiverOnMessage(UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen)
{
    recordMessage((UINT64) & ((CallbackReceiver*) customData)->received, pDataChannel, isBinary, pMsg, pMsgLen);
}

// messagesReceived as the SCTP thread writes it, under the data channel lock
static UINT32 messagesReceived(PRtcPeerConnection pPc, PRtcDataChannel pDataChannel)
{
    PKvsPeerConnection pKvsPeerConnection = (PKvsPeerConnection) pPc;
    UINT32 received;

    MUTEX_LOCK(pKvsPeerConnection->dataChannelsLock);
    received = ((PKvsDataChannel) pDataChannel)->rtcDataChannelDiagnostics.messagesReceived;
    MUTEX_UNLOCK(pKvsPeerConnection->dataChannelsLock);
    return received;
}

// Connect two peers and wait for the SCTP association, set up by one in-band channel (the peer may have others)
static BOOL connectWithAssociation(WebRtcClientTestBase* pTest, PRtcPeerConnection offerPc, PRtcPeerConnection answerPc, NegotiatedCounters* pOffer,
                                   NegotiatedCounters* pAnswer, NegotiatedCounters* pInband)
{
    PRtcDataChannel pOfferInband = NULL;
    UINT32 i;

    if (peerConnectionOnDataChannel(offerPc, (UINT64) pOffer, negotiatedOnRemoteDataChannel) != STATUS_SUCCESS ||
        peerConnectionOnDataChannel(answerPc, (UINT64) pAnswer, negotiatedOnRemoteDataChannel) != STATUS_SUCCESS ||
        createDataChannel(offerPc, (PCHAR) "inband", NULL, &pOfferInband) != STATUS_SUCCESS ||
        dataChannelOnOpen(pOfferInband, (UINT64) pInband, negotiatedOnOpen) != STATUS_SUCCESS || !pTest->connectTwoPeers(offerPc, answerPc)) {
        return FALSE;
    }
    for (i = 0; i <= 100 && (ATOMIC_LOAD(&pInband->open) != 1 || ATOMIC_LOAD(&pAnswer->remoteOpen) < 1); i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    return ATOMIC_LOAD(&pAnswer->remoteOpen) >= 1;
}

// A negotiated channel created on a live association with its callbacks receives every message, in order,
// from the first one, and its onOpen runs before the create returns
TEST_F(DataChannelFunctionalityTest, createDataChannelWithCallbacks_NegotiatedAfterConnectReceivesFirstMessages)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferNeg = NULL, pAnswerNeg = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters offer, answer, inband;
    CallbackReceiver receiver;
    const UINT32 count = 80; // more than a receive queue of 64 would hold
    UINT32 i;
    CHAR message[32];

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    ASSERT_TRUE(connectWithAssociation(this, offerPc, answerPc, &offer, &answer, &inband));

    initNegotiated(&init, 30);
    EXPECT_EQ(createDataChannelWithCallbacks(offerPc, (PCHAR) "late", &init, (UINT64) &receiver, receiverOnMessage, receiverOnOpen, &pOfferNeg),
              STATUS_SUCCESS);
    EXPECT_EQ(1, ATOMIC_LOAD(&receiver.open));
    EXPECT_EQ(30, pOfferNeg->id);

    // The peer sends as soon as its side exists
    initNegotiated(&init, 30);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "late", &init, &pAnswerNeg), STATUS_SUCCESS);
    for (i = 0; i < count; i++) {
        SNPRINTF(message, SIZEOF(message), "msg-%u", i);
        EXPECT_EQ(dataChannelSend(pAnswerNeg, FALSE, (PBYTE) message, (UINT32) STRLEN(message)), STATUS_SUCCESS);
    }
    for (i = 0; i <= 50 && receivedCount(&receiver.received) != count; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    EXPECT_EQ(1, ATOMIC_LOAD(&receiver.open));
    ASSERT_EQ(count, receiver.received.messages.size());
    for (i = 0; i < count; i++) {
        SNPRINTF(message, SIZEOF(message), "msg-%u", i);
        EXPECT_EQ(std::string(message), receiver.received.messages[i]);
    }
}

// A cipher suite that two peers of this library can negotiate, and the certificate type it needs
struct NegotiableCipherSuite {
    std::string name;
    BOOL rsaCertificate;
#ifdef KVS_USE_MBEDTLS
    int ids[2]; // zero-terminated, for DtlsSession.pCipherSuites
#endif
};

#ifdef KVS_USE_MBEDTLS
#if MBEDTLS_BEFORE_V3
#define CIPHER_SUITE_FIELD(pInfo, field) ((pInfo)->field)
#define CIPHER_SUITE_HAS_TLS1_2(pInfo)                                                                                                               \
    ((pInfo)->min_minor_ver <= MBEDTLS_SSL_MINOR_VERSION_3 && (pInfo)->max_minor_ver >= MBEDTLS_SSL_MINOR_VERSION_3)
#else
#define CIPHER_SUITE_FIELD(pInfo, field) ((pInfo)->MBEDTLS_PRIVATE(field))
#define CIPHER_SUITE_HAS_TLS1_2(pInfo)                                                                                                               \
    (CIPHER_SUITE_FIELD(pInfo, min_tls_version) <= MBEDTLS_SSL_VERSION_TLS1_2 &&                                                                     \
     CIPHER_SUITE_FIELD(pInfo, max_tls_version) >= MBEDTLS_SSL_VERSION_TLS1_2)
#endif
#endif

// Every cipher suite that the DTLS backend offers by default and that two peers of this library can negotiate. DTLS 1.2
// uses the TLS 1.2 cipher suites. The library configures no pre-shared key, so suites that need one are left out.
static std::vector<NegotiableCipherSuite> negotiableCipherSuites()
{
    std::vector<NegotiableCipherSuite> suites;
#ifdef KVS_USE_MBEDTLS
    const int* pId;
    const mbedtls_ssl_ciphersuite_t* pInfo;

    for (pId = mbedtls_ssl_list_ciphersuites(); *pId != 0; pId++) {
        pInfo = mbedtls_ssl_ciphersuite_from_id(*pId);
        if (pInfo == NULL || !CIPHER_SUITE_HAS_TLS1_2(pInfo) || (CIPHER_SUITE_FIELD(pInfo, flags) & MBEDTLS_CIPHERSUITE_NODTLS) != 0) {
            continue;
        }
        switch (CIPHER_SUITE_FIELD(pInfo, key_exchange)) {
            case MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA:
#if !MBEDTLS_V4_OR_LATER
            case MBEDTLS_KEY_EXCHANGE_ECDH_ECDSA:
#endif
                suites.push_back({CIPHER_SUITE_FIELD(pInfo, name), FALSE, {*pId, 0}});
                break;
            case MBEDTLS_KEY_EXCHANGE_ECDHE_RSA:
#if !MBEDTLS_V4_OR_LATER
            case MBEDTLS_KEY_EXCHANGE_DHE_RSA:
            case MBEDTLS_KEY_EXCHANGE_RSA:
#endif
                suites.push_back({CIPHER_SUITE_FIELD(pInfo, name), TRUE, {*pId, 0}});
                break;
            default:
                // Pre-shared key and EC J-PAKE suites, and ECDH_RSA, which needs an EC certificate signed with RSA
                break;
        }
    }
#elif KVS_USE_OPENSSL
    RtcConfiguration configuration;
    PRtcPeerConnection pc = NULL;
    STACK_OF(SSL_CIPHER) * pCiphers;
    const SSL_CIPHER* pCipher;
    INT32 i, keyExchange, authentication;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &pc), STATUS_SUCCESS);
    pCiphers = SSL_get_ciphers(((PKvsPeerConnection) pc)->pDtlsSession->pSsl);
    for (i = 0; i < sk_SSL_CIPHER_num(pCiphers); i++) {
        pCipher = sk_SSL_CIPHER_value(pCiphers, i);
        keyExchange = SSL_CIPHER_get_kx_nid(pCipher);
        authentication = SSL_CIPHER_get_auth_nid(pCipher);
        // TLS 1.3 suites (NID_kx_any) don't apply to DTLS 1.2, and DHE needs Diffie-Hellman parameters the library doesn't set
        if (keyExchange != NID_kx_ecdhe && keyExchange != NID_kx_rsa) {
            continue;
        }
        if (authentication == NID_auth_ecdsa || authentication == NID_auth_rsa) {
            suites.push_back({SSL_CIPHER_get_name(pCipher), authentication == NID_auth_rsa});
        }
    }
    freePeerConnection(&pc);
#endif
    return suites;
}

static VOID forceCipherSuite(PRtcPeerConnection pPc, NegotiableCipherSuite* pSuite)
{
    PDtlsSession pDtlsSession = ((PKvsPeerConnection) pPc)->pDtlsSession;
#ifdef KVS_USE_MBEDTLS
    pDtlsSession->pCipherSuites = pSuite->ids;
#elif KVS_USE_OPENSSL
    EXPECT_EQ(1, SSL_set_cipher_list(pDtlsSession->pSsl, pSuite->name.c_str()));
#endif
}

static std::string negotiatedCipherSuite(PRtcPeerConnection pPc)
{
    PDtlsSession pDtlsSession = ((PKvsPeerConnection) pPc)->pDtlsSession;
#ifdef KVS_USE_MBEDTLS
    return mbedtls_ssl_get_ciphersuite(&pDtlsSession->sslCtx);
#elif KVS_USE_OPENSSL
    return SSL_get_cipher_name(pDtlsSession->pSsl);
#endif
}

// A receiver of this library delivers a message of up to this size in one callback. usrsctp hands a larger message over in
// pieces once this much of it has arrived: half of its default receive buffer.
#define TEST_MAX_WHOLE_RECEIVED_MESSAGE_SIZE (64 * 1024)

// Messages larger than one SCTP packet arrive whole, in one callback, with every cipher suite. Each cipher suite has its
// own record overhead, so the largest SCTP packet that fits in one DTLS record differs between suites.
VOID DataChannelFunctionalityTest::sendLargeMessagesWithEveryCipherSuite(BOOL enableSctpSnap)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferNeg = NULL, pAnswerNeg = NULL;
    RtcDataChannelInit init;
    const UINT32 sizes[] = {DEFAULT_MTU_SIZE_BYTES, MIN(4 * DEFAULT_MTU_SIZE_BYTES, MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES),
                            MIN(MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES, TEST_MAX_WHOLE_RECEIVED_MESSAGE_SIZE)};
    std::vector<std::string> messages;
    std::vector<NegotiableCipherSuite> suites = negotiableCipherSuites();
    UINT32 i, j;

    for (i = 0; i < ARRAY_SIZE(sizes); i++) {
        std::string message(sizes[i], '\0');
        for (j = 0; j < sizes[i]; j++) {
            message[j] = (CHAR) ('a' + (i + j) % 26);
        }
        messages.push_back(message);
    }
    ASSERT_FALSE(suites.empty());

    for (auto& suite : suites) {
        SCOPED_TRACE(suite.name);
        NegotiatedCounters offer, answer, inband;
        CallbackReceiver receiver;

        DLOGI("Testing cipher suite %s", suite.name.c_str());
        MEMSET(stateChangeCount, 0x00, SIZEOF(stateChangeCount));
        MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
        configuration.kvsRtcConfiguration.generateRSACertificate = suite.rsaCertificate;
        configuration.kvsRtcConfiguration.enableSctpSnap = enableSctpSnap;
        EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
        EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
        forceCipherSuite(offerPc, &suite);
        forceCipherSuite(answerPc, &suite);

        if (connectWithAssociation(this, offerPc, answerPc, &offer, &answer, &inband)) {
            EXPECT_EQ(suite.name, negotiatedCipherSuite(offerPc));
            EXPECT_EQ(enableSctpSnap, ((PKvsPeerConnection) answerPc)->pSctpSession->snapPrepared);
            initNegotiated(&init, 32);
            EXPECT_EQ(createDataChannelWithCallbacks(offerPc, (PCHAR) "large", &init, (UINT64) &receiver, receiverOnMessage, NULL, &pOfferNeg),
                      STATUS_SUCCESS);
            initNegotiated(&init, 32);
            EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "large", &init, &pAnswerNeg), STATUS_SUCCESS);
            for (i = 0; i < ARRAY_SIZE(sizes); i++) {
                EXPECT_EQ(dataChannelSend(pAnswerNeg, TRUE, (PBYTE) messages[i].data(), (UINT32) messages[i].size()), STATUS_SUCCESS);
            }
            for (i = 0; i <= 50 && receivedCount(&receiver.received) != ARRAY_SIZE(sizes); i++) {
                THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
            }
        } else {
            ADD_FAILURE() << "The peers did not connect";
        }

        closePeerConnection(offerPc);
        closePeerConnection(answerPc);
        freePeerConnection(&offerPc);
        freePeerConnection(&answerPc);

        EXPECT_EQ(ARRAY_SIZE(sizes), receiver.received.messages.size());
        for (i = 0; i < ARRAY_SIZE(sizes) && i < receiver.received.messages.size(); i++) {
            EXPECT_EQ(messages[i].size(), receiver.received.messages[i].size());
            EXPECT_TRUE(messages[i] == receiver.received.messages[i]) << "message " << i << " arrived changed";
        }
    }
}

TEST_F(DataChannelFunctionalityTest, dataChannelSend_LargeMessagesArriveWholeWithEveryCipherSuite)
{
    sendLargeMessagesWithEveryCipherSuite(FALSE);
}

// The SNAP session exists before the cipher suite is known
TEST_F(DataChannelFunctionalityTest, dataChannelSend_LargeMessagesArriveWholeWithEveryCipherSuite_Snap)
{
    if (!sctpSnapSupported()) {
        GTEST_SKIP() << "usrsctp without SNAP";
    }
    sendLargeMessagesWithEveryCipherSuite(TRUE);
}

// A channel without onMessage keeps nothing: what arrives before the callback is set is counted and dropped,
// and setting the callback later delivers only what arrives after it
TEST_F(DataChannelFunctionalityTest, createDataChannel_NoOnMessageHoldsNothing)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferNeg = NULL, pAnswerNeg = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters offer, answer, inband;
    ReceivedMessages received;
    const UINT32 count = 80;
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    ASSERT_TRUE(connectWithAssociation(this, offerPc, answerPc, &offer, &answer, &inband));

    initNegotiated(&init, 31);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "plain", &init, &pOfferNeg), STATUS_SUCCESS);
    initNegotiated(&init, 31);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "plain", &init, &pAnswerNeg), STATUS_SUCCESS);
    for (i = 0; i < count; i++) {
        EXPECT_EQ(dataChannelSend(pAnswerNeg, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE)), STATUS_SUCCESS);
    }
    for (i = 0; i <= 50 && messagesReceived(offerPc, pOfferNeg) != count; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(count, messagesReceived(offerPc, pOfferNeg));

    EXPECT_EQ(dataChannelOnMessage(pOfferNeg, (UINT64) &received, recordMessage), STATUS_SUCCESS);
    EXPECT_EQ(0, receivedCount(&received));
    EXPECT_EQ(dataChannelSend(pAnswerNeg, FALSE, (PBYTE) "later", 5), STATUS_SUCCESS);
    for (i = 0; i <= 50 && receivedCount(&received) == 0; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    THREAD_SLEEP(200 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    ASSERT_EQ(1, received.messages.size());
    EXPECT_EQ(std::string("later"), received.messages[0]);
}

// Stats read a channel while the SCTP thread and dataChannelSend update it and the application adds channels to the table.
// The race this guards against is reported by ThreadSanitizer; here the counts must simply add up.
TEST_F(DataChannelFunctionalityTest, getDataChannelStats_WhileReceivingAndCreating)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferNeg = NULL, pAnswerNeg = NULL, pDc = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters offer, answer, inband;
    CallbackReceiver receiver;
    const UINT32 count = 200;
    std::atomic<bool> stop(false);
    std::atomic<UINT32> polls(0), lastReceived(0), lastSent(0);
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    ASSERT_TRUE(connectWithAssociation(this, offerPc, answerPc, &offer, &answer, &inband));

    initNegotiated(&init, 40);
    EXPECT_EQ(createDataChannelWithCallbacks(offerPc, (PCHAR) "stats", &init, (UINT64) &receiver, receiverOnMessage, NULL, &pOfferNeg),
              STATUS_SUCCESS);
    initNegotiated(&init, 40);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "stats", &init, &pAnswerNeg), STATUS_SUCCESS);

    std::thread poller([&]() {
        RtcStats stats;
        while (!stop.load()) {
            MEMSET(&stats, 0x00, SIZEOF(stats));
            stats.requestedTypeOfStats = RTC_STATS_TYPE_DATA_CHANNEL;
            stats.rtcStatsObject.rtcDataChannelStats.dataChannelIdentifier = 40;
            if (rtcPeerConnectionGetMetrics(offerPc, NULL, &stats) == STATUS_SUCCESS) {
                lastReceived.store(stats.rtcStatsObject.rtcDataChannelStats.messagesReceived);
            }
            // and the sending side, whose counters dataChannelSend updates on this test's main thread
            MEMSET(&stats, 0x00, SIZEOF(stats));
            stats.requestedTypeOfStats = RTC_STATS_TYPE_DATA_CHANNEL;
            stats.rtcStatsObject.rtcDataChannelStats.dataChannelIdentifier = 40;
            if (rtcPeerConnectionGetMetrics(answerPc, NULL, &stats) == STATUS_SUCCESS) {
                lastSent.store(stats.rtcStatsObject.rtcDataChannelStats.messagesSent);
            }
            polls++;
            // Still thousands of reads while the messages are in flight, without flooding a verbose retry's log
            THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MICROSECOND);
        }
    });

    for (i = 0; i < count; i++) {
        EXPECT_EQ(dataChannelSend(pAnswerNeg, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE)), STATUS_SUCCESS);
        if (i % 20 == 0) {
            initNegotiated(&init, (UINT16) (100 + i / 20));
            EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "extra", &init, &pDc), STATUS_SUCCESS);
        }
    }
    for (i = 0; i <= 50 && (receivedCount(&receiver.received) != count || lastReceived.load() != count || lastSent.load() != count); i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    stop.store(true);
    poller.join();

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    EXPECT_GT(polls.load(), 0u);
    EXPECT_EQ(count, receiver.received.messages.size());
    EXPECT_EQ(count, lastReceived.load());
    EXPECT_EQ(count, lastSent.load());
}

// An in-band channel sends ordered from its DATA_CHANNEL_OPEN until the peer's DATA_CHANNEL_ACK, which arrives
// once the peer has the channel; a negotiated channel and the peer's copy never wait
TEST_F(DataChannelFunctionalityTest, inbandDataChannel_OrderedUntilDataChannelAck)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pUnordered = NULL, pOfferNeg = NULL;
    PKvsDataChannel pRemote = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters offer, answer, inband;
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    MEMSET(&init, 0x00, SIZEOF(init));
    init.ordered = FALSE;
    NULLABLE_SET_EMPTY(init.maxRetransmits);
    NULLABLE_SET_EMPTY(init.maxPacketLifeTime);
    NULLABLE_SET_EMPTY(init.id);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "unordered", &init, &pUnordered), STATUS_SUCCESS);
    initNegotiated(&init, 50);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "negotiated", &init, &pOfferNeg), STATUS_SUCCESS);
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pUnordered)->awaitingDcepAck));

    // connectWithAssociation adds one more in-band channel and waits for the peer to have it
    ASSERT_TRUE(connectWithAssociation(this, offerPc, answerPc, &offer, &answer, &inband));
    for (i = 0; i <= 50 && ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pUnordered)->awaitingDcepAck); i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pUnordered)->awaitingDcepAck));
    EXPECT_FALSE(ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pOfferNeg)->awaitingDcepAck));
    MUTEX_LOCK(((PKvsPeerConnection) answerPc)->dataChannelsLock);
    pRemote = remoteDataChannel(answerPc, pUnordered);
    EXPECT_TRUE(pRemote != NULL && !ATOMIC_LOAD_BOOL(&pRemote->awaitingDcepAck));
    MUTEX_UNLOCK(((PKvsPeerConnection) answerPc)->dataChannelsLock);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// A peer's in-band channel on a stream id that a local negotiated channel already uses is not taken, and it is
// not acknowledged (RFC 8832 section 6). The answerer takes both possible ids, whichever DTLS role it gets.
TEST_F(DataChannelFunctionalityTest, inbandDataChannel_OnTakenStreamIdIsNotAcknowledged)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pInband = NULL, pDc = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters offer, answer, inband;
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &offer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &answer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "taken-0", &init, &pDc), STATUS_SUCCESS);
    initNegotiated(&init, 1);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "taken-1", &init, &pDc), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "inband", NULL, &pInband), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pInband, (UINT64) &inband, negotiatedOnOpen), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    for (i = 0; i <= 100 && ATOMIC_LOAD(&inband.open) != 1; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(1, ATOMIC_LOAD(&inband.open));
    EXPECT_TRUE(pInband->id == 0 || pInband->id == 1);
    // Long enough for the OPEN to arrive and an ACK, had one been sent, to come back
    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);

    EXPECT_EQ(0, ATOMIC_LOAD(&answer.remoteOpen));
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pInband)->awaitingDcepAck));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// A peer's in-band channel on a stream id that a local negotiated channel uses is not acknowledged, also when the
// application has no onDataChannel (RFC 8832 section 6)
TEST_F(DataChannelFunctionalityTest, inbandDataChannel_OnTakenStreamIdWithoutOnDataChannelIsNotAcknowledged)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pInband = NULL, pDc = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters inband;
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "taken-0", &init, &pDc), STATUS_SUCCESS);
    initNegotiated(&init, 1);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "taken-1", &init, &pDc), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "inband", NULL, &pInband), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pInband, (UINT64) &inband, negotiatedOnOpen), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    for (i = 0; i <= 100 && ATOMIC_LOAD(&inband.open) != 1; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(1, ATOMIC_LOAD(&inband.open));
    // Long enough for the OPEN to arrive and an ACK, had one been sent, to come back
    THREAD_SLEEP(2 * HUNDREDS_OF_NANOS_IN_A_SECOND);
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pInband)->awaitingDcepAck));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// dataChannelSend() sends an unordered in-band channel's messages ordered until the peer's DATA_CHANNEL_ACK
// (RFC 8832 section 6). The answerer takes both possible stream ids with negotiated channels and has no
// onDataChannel, so the offerer's OPEN is never acknowledged. The packets with two messages reach the answerer in
// reverse order: sent ordered, the second message waits for the first. An unordered negotiated channel on the same
// connection, which never waits for an ACK, shows that the swap does reorder unordered messages.
TEST_F(DataChannelFunctionalityTest, inbandDataChannel_UnorderedSendsOrderedUntilDataChannelAck)
{
    // More than half of the largest SCTP packet, which is at most DEFAULT_MTU_SIZE_BYTES, so the two messages never share one packet
    static const UINT32 MESSAGE_LEN = DEFAULT_MTU_SIZE_BYTES / 2 + 1;
    // DTLS record content type application_data (RFC 6347 section 4.1), which carries SCTP
    static const BYTE DTLS_CONTENT_TYPE_APPLICATION_DATA = 23;
    // Static so the capture-less lambda (converted to a function pointer) can reach them
    static std::mutex swapLock{};
    static BOOL swapNextMessages = FALSE;
    static UINT32 swappedCount = 0;
    static std::vector<BYTE> heldRecord;
    static IceInboundPacketFunc iceInboundPacketCallback = nullptr;
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pInband = NULL, pOfferUnordered = NULL, pDc = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters inband;
    ReceivedMessages inbandReceived, unorderedReceived;
    const std::string first(MESSAGE_LEN, '1'), second(MESSAGE_LEN, '2');
    UINT32 i;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    // Hold back the next inbound DTLS record that is large enough to hold a test message, and pass it on right after
    // the following one. Nothing is lost, so the test does not depend on an SCTP retransmission.
    swapNextMessages = FALSE;
    swappedCount = 0;
    heldRecord.clear();
    iceInboundPacketCallback = ((PKvsPeerConnection) answerPc)->pIceAgent->iceAgentCallbacks.inboundPacketFn;
    const auto swapNextTestMessages = [](UINT64 customData, PBYTE pBuffer, UINT32 bufferLen) {
        std::vector<BYTE> released;
        {
            std::lock_guard<std::mutex> lock{swapLock};
            if (swapNextMessages && bufferLen > MESSAGE_LEN && pBuffer[0] == DTLS_CONTENT_TYPE_APPLICATION_DATA) {
                if (heldRecord.empty()) {
                    heldRecord.assign(pBuffer, pBuffer + bufferLen);
                    return;
                }
                released.swap(heldRecord);
                swapNextMessages = FALSE;
                swappedCount++;
            }
        }
        iceInboundPacketCallback(customData, pBuffer, bufferLen);
        if (!released.empty()) {
            iceInboundPacketCallback(customData, released.data(), (UINT32) released.size());
        }
    };
    ((PKvsPeerConnection) answerPc)->pIceAgent->iceAgentCallbacks.inboundPacketFn = swapNextTestMessages;

    // The offerer's in-band channel gets stream id 0 or 1, whichever DTLS role it has
    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "taken-0", &init, &pDc), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pDc, (UINT64) &inbandReceived, recordMessage), STATUS_SUCCESS);
    initNegotiated(&init, 1);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "taken-1", &init, &pDc), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pDc, (UINT64) &inbandReceived, recordMessage), STATUS_SUCCESS);

    initNegotiated(&init, 50);
    init.ordered = FALSE;
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "unordered", &init, &pOfferUnordered), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "unordered", &init, &pDc), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pDc, (UINT64) &unorderedReceived, recordMessage), STATUS_SUCCESS);

    MEMSET(&init, 0x00, SIZEOF(init));
    init.ordered = FALSE;
    NULLABLE_SET_EMPTY(init.maxRetransmits);
    NULLABLE_SET_EMPTY(init.maxPacketLifeTime);
    NULLABLE_SET_EMPTY(init.id);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "inband", &init, &pInband), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pInband, (UINT64) &inband, negotiatedOnOpen), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    for (i = 0; i <= 100 && ATOMIC_LOAD(&inband.open) != 1; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(1, ATOMIC_LOAD(&inband.open));
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pInband)->awaitingDcepAck));

    // Unordered: the second message arrives first
    {
        std::lock_guard<std::mutex> lock{swapLock};
        swapNextMessages = TRUE;
    }
    EXPECT_EQ(dataChannelSend(pOfferUnordered, FALSE, (PBYTE) first.c_str(), MESSAGE_LEN), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelSend(pOfferUnordered, FALSE, (PBYTE) second.c_str(), MESSAGE_LEN), STATUS_SUCCESS);
    for (i = 0; i <= 100 && receivedCount(&unorderedReceived) != 2; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    // In-band before its DATA_CHANNEL_ACK: the messages arrive in order
    {
        std::lock_guard<std::mutex> lock{swapLock};
        EXPECT_EQ(1, swappedCount);
        swapNextMessages = TRUE;
    }
    EXPECT_EQ(dataChannelSend(pInband, FALSE, (PBYTE) first.c_str(), MESSAGE_LEN), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelSend(pInband, FALSE, (PBYTE) second.c_str(), MESSAGE_LEN), STATUS_SUCCESS);
    for (i = 0; i <= 100 && receivedCount(&inbandReceived) != 2; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pInband)->awaitingDcepAck));

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    EXPECT_EQ(2, swappedCount);
    EXPECT_EQ((std::vector<std::string>{second, first}), unorderedReceived.messages);
    EXPECT_EQ((std::vector<std::string>{first, second}), inbandReceived.messages);
}

// An in-band channel whose DATA_CHANNEL_OPEN cannot be sent is closed, and onOpen never fires for it; the other
// channels open. One parity of the SCTP_MAX_STREAMS stream ids holds SCTP_MAX_STREAMS / 2 in-band channels, so
// the ones past it get an id the association does not have, and their OPEN fails.
TEST_F(DataChannelFunctionalityTest, inbandDataChannel_FailedOpenIsClosed)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pDataChannels[SCTP_MAX_STREAMS / 2 + 2];
    NegotiatedCounters offer, answer, opened;
    RtcStats stats;
    UINT32 i, openCount = 0, closedCount = 0;
    const UINT32 total = ARRAY_SIZE(pDataChannels);

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &offer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &answer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    for (i = 0; i < total; i++) {
        EXPECT_EQ(createDataChannelWithCallbacks(offerPc, (PCHAR) "many", NULL, (UINT64) &opened, NULL, negotiatedOnOpen, &pDataChannels[i]),
                  STATUS_SUCCESS);
    }

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    for (i = 0; i <= 100 && ATOMIC_LOAD(&opened.open) < SCTP_MAX_STREAMS / 2; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    THREAD_SLEEP(500 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);

    for (i = 0; i < total; i++) {
        MEMSET(&stats, 0x00, SIZEOF(stats));
        stats.requestedTypeOfStats = RTC_STATS_TYPE_DATA_CHANNEL;
        stats.rtcStatsObject.rtcDataChannelStats.dataChannelIdentifier = pDataChannels[i]->id;
        EXPECT_EQ(STATUS_SUCCESS, rtcPeerConnectionGetMetrics(offerPc, NULL, &stats));
        if (pDataChannels[i]->id < SCTP_MAX_STREAMS) {
            EXPECT_EQ(RTC_DATA_CHANNEL_STATE_OPEN, stats.rtcStatsObject.rtcDataChannelStats.state);
            openCount++;
        } else {
            EXPECT_EQ(RTC_DATA_CHANNEL_STATE_CLOSED, stats.rtcStatsObject.rtcDataChannelStats.state);
            EXPECT_FALSE(ATOMIC_LOAD_BOOL(&((PKvsDataChannel) pDataChannels[i])->awaitingDcepAck));
            closedCount++;
        }
    }

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    EXPECT_EQ(SCTP_MAX_STREAMS / 2, openCount);
    EXPECT_EQ(2, closedCount);
    EXPECT_EQ(SCTP_MAX_STREAMS / 2, ATOMIC_LOAD(&opened.open));
}

// The offerer opens a channel and sends a message the answerer echoes back. Returns how many echoes arrived.
static SIZE_T echoOverDataChannel(WebRtcClientTestBase* pTest, PRtcConfiguration pOfferConfiguration, PRtcConfiguration pAnswerConfiguration,
                                  PRtcPeerConnection* pOfferPc, PRtcPeerConnection* pAnswerPc)
{
    PRtcDataChannel pOfferDataChannel = nullptr;
    SIZE_T msgCount = 0;

    EXPECT_EQ(createPeerConnection(pOfferConfiguration, pOfferPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(pAnswerConfiguration, pAnswerPc), STATUS_SUCCESS);

    auto onDataChannel = [](UINT64 customData, PRtcDataChannel pRtcDataChannel) {
        UNUSED_PARAM(customData);
        auto onMessage = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
            UNUSED_PARAM(customData);
            dataChannelSend(pDataChannel, isBinary, pMsg, pMsgLen);
        };
        dataChannelOnMessage(pRtcDataChannel, 0, onMessage);
    };
    auto onOpen = [](UINT64 customData, PRtcDataChannel pDataChannel) {
        UNUSED_PARAM(customData);
        dataChannelSend(pDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
    };
    auto onMessage = [](UINT64 customData, PRtcDataChannel pDataChannel, BOOL isBinary, PBYTE pMsg, UINT32 pMsgLen) {
        UNUSED_PARAM(pDataChannel);
        UNUSED_PARAM(isBinary);
        if (pMsgLen == STRLEN(TEST_DATA_CHANNEL_MESSAGE) && STRNCMP((PCHAR) pMsg, TEST_DATA_CHANNEL_MESSAGE, pMsgLen) == 0) {
            ATOMIC_INCREMENT((PSIZE_T) customData);
        }
    };

    EXPECT_EQ(peerConnectionOnDataChannel(*pAnswerPc, 0, onDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(createDataChannel(*pOfferPc, (PCHAR) "echo", nullptr, &pOfferDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnOpen(pOfferDataChannel, 0, onOpen), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pOfferDataChannel, (UINT64) &msgCount, onMessage), STATUS_SUCCESS);

    EXPECT_EQ(pTest->connectTwoPeers(*pOfferPc, *pAnswerPc), TRUE);
    for (auto i = 0; i <= 100 && ATOMIC_LOAD(&msgCount) != 1; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    return ATOMIC_LOAD(&msgCount);
}

static VOID closeAndFree(PRtcPeerConnection* pOfferPc, PRtcPeerConnection* pAnswerPc)
{
    closePeerConnection(*pOfferPc);
    closePeerConnection(*pAnswerPc);
    freePeerConnection(pOfferPc);
    freePeerConnection(pAnswerPc);
}

// The DATA chunks of the first SCTP packet with any the offerer sends, and its handshake chunks, counted on their way out
static SctpSessionOutboundPacketFunc gSnapOutboundPacketFunc = NULL;
static volatile SIZE_T gSnapFirstDataChunks = 0;
static volatile SIZE_T gSnapHandshakeChunks = 0;

static VOID countSnapFirstDataChunks(UINT64 customData, PBYTE pPacket, UINT32 packetLen)
{
    UINT32 offset = SCTP_COMMON_HEADER_LENGTH, chunkLen;
    SIZE_T chunks = 0;

    while (offset + 4 <= packetLen) {
        chunkLen = getUnalignedInt16BigEndian(pPacket + offset + 2);
        chunks += pPacket[offset] == SCTP_DATA ? 1 : 0;
        if (pPacket[offset] == SCTP_INITIATION || pPacket[offset] == SCTP_INITIATION_ACK || pPacket[offset] == SCTP_COOKIE_ECHO ||
            pPacket[offset] == SCTP_COOKIE_ACK) {
            ATOMIC_INCREMENT(&gSnapHandshakeChunks);
        }
        if (chunkLen < 4) {
            break;
        }
        offset += ROUND_UP(chunkLen, 4);
    }
    if (chunks > 0 && ATOMIC_LOAD(&gSnapFirstDataChunks) == 0) {
        ATOMIC_STORE(&gSnapFirstDataChunks, chunks);
    }
    gSnapOutboundPacketFunc(customData, pPacket, packetLen);
}

// SNAP: the INIT chunks travel in the SDP and both associations open without the SCTP handshake
TEST_F(DataChannelFunctionalityTest, createDataChannel_Snap)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    if (!sctpSnapSupported()) {
        GTEST_SKIP() << "usrsctp without SNAP";
    }
    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.kvsRtcConfiguration.enableSctpSnap = TRUE;
    ATOMIC_STORE(&gSnapFirstDataChunks, 0);
    ATOMIC_STORE(&gSnapHandshakeChunks, 0);
    afterOfferSet = [](PRtcPeerConnection offerPc) {
        PSctpSession pSctpSession = ((PKvsPeerConnection) offerPc)->pSctpSession;
        ASSERT_NE(nullptr, pSctpSession);
        gSnapOutboundPacketFunc = pSctpSession->sctpSessionCallbacks.outboundPacketFunc;
        pSctpSession->sctpSessionCallbacks.outboundPacketFunc = countSnapFirstDataChunks;
    };

    EXPECT_EQ(1, echoOverDataChannel(this, &configuration, &configuration, &offerPc, &answerPc));
    // The channel opens before the association, so its DCEP OPEN and the message onOpen sent share the first packet
    EXPECT_EQ(2, ATOMIC_LOAD(&gSnapFirstDataChunks));
    // Without the handshake the offerer sends no INIT, INIT ACK, COOKIE ECHO or COOKIE ACK
    EXPECT_EQ(0, ATOMIC_LOAD(&gSnapHandshakeChunks));
    EXPECT_NE(std::string::npos, lastOfferSdp.find("a=sctp-init:"));
    EXPECT_NE(std::string::npos, lastAnswerSdp.find("a=sctp-init:"));
    EXPECT_TRUE(((PKvsPeerConnection) offerPc)->pSctpSession->snapPrepared);
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&((PKvsPeerConnection) offerPc)->pSctpSession->established));
    EXPECT_TRUE(ATOMIC_LOAD_BOOL(&((PKvsPeerConnection) answerPc)->pSctpSession->established));
    closeAndFree(&offerPc, &answerPc);
}

static VOID dropSctpPacket(UINT64 customData, PBYTE pPacket, UINT32 packetLen)
{
    UNUSED_PARAM(customData);
    UNUSED_PARAM(pPacket);
    UNUSED_PARAM(packetLen);
}

static struct sctp_paddrinfo primaryPathOf(PSctpSession pSctpSession)
{
    struct sctp_status status;
    socklen_t length = SIZEOF(status);

    MEMSET(&status, 0x00, SIZEOF(status));
    EXPECT_EQ(0, usrsctp_getsockopt(pSctpSession->socket, IPPROTO_SCTP, SCTP_STATUS, &status, &length));
    return status.sstat_primary;
}

// SNAP: the round trip given at establishment is the association's first measurement, as an INIT exchange's would be
TEST_F(DataChannelFunctionalityTest, snapTakesTheGivenRoundTrip)
{
    SctpSessionCallbacks callbacks;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    PSctpSession pPeer = NULL, pWan = NULL, pLan = NULL, pUnmeasured = NULL;
    BYTE peerInit[SCTP_SNAP_MAX_INIT_SIZE], init[SCTP_SNAP_MAX_INIT_SIZE];
    UINT32 peerInitLen = 0, initLen = 0;

    if (!sctpSnapSupported()) {
        GTEST_SKIP() << "usrsctp without SNAP";
    }
    MEMSET(&callbacks, 0x00, SIZEOF(callbacks));
    callbacks.outboundPacketFunc = dropSctpPacket;
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, createSctpSessionWithSnap(&callbacks, timerQueueHandle, DEFAULT_MTU_SIZE_BYTES, peerInit, &peerInitLen, &pPeer));
    EXPECT_EQ(STATUS_SUCCESS, createSctpSessionWithSnap(&callbacks, timerQueueHandle, DEFAULT_MTU_SIZE_BYTES, init, &initLen, &pWan));
    EXPECT_EQ(STATUS_SUCCESS, createSctpSessionWithSnap(&callbacks, timerQueueHandle, DEFAULT_MTU_SIZE_BYTES, init, &initLen, &pLan));
    EXPECT_EQ(STATUS_SUCCESS, createSctpSessionWithSnap(&callbacks, timerQueueHandle, DEFAULT_MTU_SIZE_BYTES, init, &initLen, &pUnmeasured));

    // 400 ms: RTO = SRTT + 4 x SRTT / 2
    EXPECT_EQ(STATUS_SUCCESS, sctpSessionSnapEstablish(pWan, peerInit, peerInitLen, 400 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND));
    EXPECT_LE(400, primaryPathOf(pWan).spinfo_srtt);
    EXPECT_GT(410, primaryPathOf(pWan).spinfo_srtt);
    EXPECT_LE(1200, primaryPathOf(pWan).spinfo_rto);
    EXPECT_GT(1230, primaryPathOf(pWan).spinfo_rto);
    // A sub-millisecond round trip still counts: RTO.Min
    EXPECT_EQ(STATUS_SUCCESS, sctpSessionSnapEstablish(pLan, peerInit, peerInitLen, 3000));
    EXPECT_EQ(1000, primaryPathOf(pLan).spinfo_rto);
    // None: RTO.Initial applies until the first SACK measures one
    EXPECT_EQ(STATUS_SUCCESS, sctpSessionSnapEstablish(pUnmeasured, peerInit, peerInitLen, 0));
    EXPECT_EQ(0, primaryPathOf(pUnmeasured).spinfo_srtt);
    EXPECT_EQ(0, primaryPathOf(pUnmeasured).spinfo_rto);

    EXPECT_EQ(STATUS_SUCCESS, freeSctpSession(&pUnmeasured));
    EXPECT_EQ(STATUS_SUCCESS, freeSctpSession(&pLan));
    EXPECT_EQ(STATUS_SUCCESS, freeSctpSession(&pWan));
    EXPECT_EQ(STATUS_SUCCESS, freeSctpSession(&pPeer));
    timerQueueFree(&timerQueueHandle);
}

// SNAP falls back to the SCTP handshake against a peer without it, whichever side offers
TEST_F(DataChannelFunctionalityTest, createDataChannel_SnapOnOneSide)
{
    RtcConfiguration snapConfiguration, plainConfiguration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    if (!sctpSnapSupported()) {
        GTEST_SKIP() << "usrsctp without SNAP";
    }
    MEMSET(&snapConfiguration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&plainConfiguration, 0x00, SIZEOF(RtcConfiguration));
    snapConfiguration.kvsRtcConfiguration.enableSctpSnap = TRUE;

    EXPECT_EQ(1, echoOverDataChannel(this, &snapConfiguration, &plainConfiguration, &offerPc, &answerPc));
    EXPECT_NE(std::string::npos, lastOfferSdp.find("a=sctp-init:"));
    EXPECT_EQ(std::string::npos, lastAnswerSdp.find("a=sctp-init:"));
    closeAndFree(&offerPc, &answerPc);

    MEMSET(stateChangeCount, 0x00, SIZEOF(stateChangeCount));
    EXPECT_EQ(1, echoOverDataChannel(this, &plainConfiguration, &snapConfiguration, &offerPc, &answerPc));
    EXPECT_EQ(std::string::npos, lastAnswerSdp.find("a=sctp-init:"));
    // Without the offerer's INIT, the answerer opens the association through the handshake from the start
    EXPECT_FALSE(((PKvsPeerConnection) answerPc)->pSctpSession->snapPrepared);
    closeAndFree(&offerPc, &answerPc);
}

// A remote a=sctp-init that is no INIT chunk fails the description
TEST_F(DataChannelFunctionalityTest, snapRejectsMalformedSctpInit)
{
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sdp;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    std::string offerSdp;
    size_t start, end;

    if (!sctpSnapSupported()) {
        GTEST_SKIP() << "usrsctp without SNAP";
    }
    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&sdp, 0x00, SIZEOF(RtcSessionDescriptionInit));
    configuration.kvsRtcConfiguration.enableSctpSnap = TRUE;
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
    offerSdp = sdp.sdp;
    start = offerSdp.find("a=sctp-init:");
    ASSERT_NE(std::string::npos, start);
    start += STRLEN("a=sctp-init:");
    end = offerSdp.find_first_of("\r\n", start);
    // Valid base64, but 6 bytes are no INIT chunk
    offerSdp.replace(start, end - start, "AQAABgAA");
    STRNCPY(sdp.sdp, offerSdp.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    EXPECT_EQ(STATUS_SCTP_INVALID_SNAP_INIT, setRemoteDescription(answerPc, &sdp));

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

// Each field the SNAP INIT check reads turns a valid INIT invalid
TEST_F(DataChannelFunctionalityTest, snapInitIsValidChecksEachField)
{
    SctpSessionCallbacks callbacks;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    PSctpSession pSctpSession = NULL;
    BYTE init[SCTP_SNAP_MAX_INIT_SIZE], bad[SCTP_SNAP_MAX_INIT_SIZE];
    UINT32 initLen = 0;
    auto isValidAfter = [&](std::function<VOID(PBYTE)> change, UINT32 badLen) {
        MEMCPY(bad, init, SIZEOF(bad));
        change(bad);
        return sctpSnapInitIsValid(bad, badLen);
    };

    if (!sctpSnapSupported()) {
        GTEST_SKIP() << "usrsctp without SNAP";
    }
    MEMSET(&callbacks, 0x00, SIZEOF(callbacks));
    MEMSET(init, 0x00, SIZEOF(init));
    callbacks.outboundPacketFunc = dropSctpPacket;
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, createSctpSessionWithSnap(&callbacks, timerQueueHandle, DEFAULT_MTU_SIZE_BYTES, init, &initLen, &pSctpSession));

    EXPECT_TRUE(sctpSnapInitIsValid(init, initLen));
    EXPECT_FALSE(sctpSnapInitIsValid(NULL, initLen));
    EXPECT_FALSE(sctpSnapInitIsValid(init, SCTP_INIT_CHUNK_MIN_LENGTH - 1));
    EXPECT_FALSE(sctpSnapInitIsValid(init, SCTP_SNAP_MAX_INIT_SIZE + 1));
    EXPECT_FALSE(isValidAfter([](PBYTE p) { p[0] = SCTP_INITIATION_ACK; }, initLen));
    // Chunk length (offset 2): below the minimum, past the bytes given, or with more than its padding after it
    EXPECT_FALSE(isValidAfter([](PBYTE p) { putUnalignedInt16BigEndian(p + 2, SCTP_INIT_CHUNK_MIN_LENGTH - 1); }, initLen));
    EXPECT_FALSE(isValidAfter([&](PBYTE p) { putUnalignedInt16BigEndian(p + 2, (INT16) (initLen + 1)); }, initLen));
    EXPECT_FALSE(isValidAfter([](PBYTE p) { UNUSED_PARAM(p); }, initLen + SIZEOF(UINT32)));
    // Initiate tag (offset 4), a_rwnd (8), outbound (12) and inbound (14) streams
    EXPECT_FALSE(isValidAfter([](PBYTE p) { putUnalignedInt32BigEndian(p + 4, 0); }, initLen));
    EXPECT_FALSE(isValidAfter([](PBYTE p) { putUnalignedInt32BigEndian(p + 8, SCTP_INIT_MIN_A_RWND - 1); }, initLen));
    EXPECT_FALSE(isValidAfter([](PBYTE p) { putUnalignedInt16BigEndian(p + 12, 0); }, initLen));
    EXPECT_FALSE(isValidAfter([](PBYTE p) { putUnalignedInt16BigEndian(p + 14, 0); }, initLen));

    EXPECT_EQ(STATUS_SUCCESS, freeSctpSession(&pSctpSession));
    timerQueueFree(&timerQueueHandle);
}

// SNAP with a negotiated channel: no DCEP, so the first packet carries the message alone and the remote announces nothing
TEST_F(DataChannelFunctionalityTest, createDataChannel_NegotiatedSnap)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;
    PRtcDataChannel pOfferNeg = NULL, pAnswerNeg = NULL;
    RtcDataChannelInit init;
    NegotiatedCounters offer, answer;

    if (!sctpSnapSupported()) {
        GTEST_SKIP() << "usrsctp without SNAP";
    }
    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.kvsRtcConfiguration.enableSctpSnap = TRUE;
    ATOMIC_STORE(&gSnapFirstDataChunks, 0);
    ATOMIC_STORE(&gSnapHandshakeChunks, 0);
    afterOfferSet = [](PRtcPeerConnection offerPc) {
        PSctpSession pSctpSession = ((PKvsPeerConnection) offerPc)->pSctpSession;
        ASSERT_NE(nullptr, pSctpSession);
        gSnapOutboundPacketFunc = pSctpSession->sctpSessionCallbacks.outboundPacketFunc;
        pSctpSession->sctpSessionCallbacks.outboundPacketFunc = countSnapFirstDataChunks;
    };
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(offerPc, (UINT64) &offer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    EXPECT_EQ(peerConnectionOnDataChannel(answerPc, (UINT64) &answer, negotiatedOnRemoteDataChannel), STATUS_SUCCESS);
    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(offerPc, (PCHAR) "negotiated", &init, &pOfferNeg), STATUS_SUCCESS);
    initNegotiated(&init, 0);
    EXPECT_EQ(createDataChannel(answerPc, (PCHAR) "negotiated", &init, &pAnswerNeg), STATUS_SUCCESS);
    EXPECT_EQ(dataChannelOnMessage(pAnswerNeg, (UINT64) &answer, negotiatedOnMessage), STATUS_SUCCESS);
    // The offerer sends as soon as its channel opens, before the association is up
    EXPECT_EQ(dataChannelOnOpen(pOfferNeg, 0,
                                [](UINT64 customData, PRtcDataChannel pDataChannel) {
                                    UNUSED_PARAM(customData);
                                    dataChannelSend(pDataChannel, FALSE, (PBYTE) TEST_DATA_CHANNEL_MESSAGE, STRLEN(TEST_DATA_CHANNEL_MESSAGE));
                                }),
              STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);
    for (auto i = 0; i <= 50 && ATOMIC_LOAD(&answer.msg) != 1; i++) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(1, ATOMIC_LOAD(&answer.msg));
    EXPECT_EQ(1, ATOMIC_LOAD(&gSnapFirstDataChunks));
    EXPECT_EQ(0, ATOMIC_LOAD(&gSnapHandshakeChunks));
    EXPECT_EQ(0, ATOMIC_LOAD(&answer.remoteOpen));
    closeAndFree(&offerPc, &answerPc);
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com

#endif
