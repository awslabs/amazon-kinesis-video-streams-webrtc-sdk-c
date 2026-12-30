#include "WebRTCClientTestFixture.h"
#include <vector>

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class JitterBufferFunctionalityTest : public WebRtcClientTestBase {
};

static STATUS reproFrameReadyFunc(UINT64, UINT16, UINT16, UINT32)
{
    return STATUS_SUCCESS;
}

static STATUS reproFrameDroppedFunc(UINT64, UINT16, UINT16, UINT32)
{
    return STATUS_SUCCESS;
}

// Fails the depay for a "corrupt" packet (first byte 0xEE) to force the parse-failure
// path inside jitterBufferPush().
static STATUS reproDepayRtpFunc(PBYTE payload, UINT32 payloadLength, PBYTE outBuffer, PUINT32 pBufferSize, PBOOL pIsStart)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 bufferSize = 0;
    BOOL sizeCalculationOnly = (outBuffer == NULL);

    CHK(payload != NULL && pBufferSize != NULL, STATUS_NULL_ARG);
    CHK(payloadLength > 0, retStatus);
    CHK(payload[0] != 0xEE, STATUS_INVALID_ARG);

    bufferSize = payloadLength;
    CHK(!sizeCalculationOnly, retStatus);
    CHK(payloadLength <= *pBufferSize, STATUS_BUFFER_TOO_SMALL);
    MEMCPY(outBuffer, payload, payloadLength);

CleanUp:
    if (STATUS_FAILED(retStatus) && sizeCalculationOnly) {
        bufferSize = 0;
    }
    if (pBufferSize != NULL) {
        *pBufferSize = bufferSize;
    }
    if (pIsStart != NULL && payload != NULL && payloadLength > 0) {
        *pIsStart = (payload[payloadLength] != 0);
    }
    return retStatus;
}

static PRtpPacket reproMakePacket(UINT16 seqNum, UINT32 timestamp, UINT8 firstByte, BOOL isStart)
{
    PRtpPacket pRtpPacket = NULL;
    PBYTE payload = (PBYTE) MEMALLOC(2);

    payload[0] = firstByte;
    payload[1] = isStart ? 1 : 0;
    EXPECT_EQ(STATUS_SUCCESS,
              createRtpPacket(2, FALSE, FALSE, 0, FALSE, 96, seqNum, timestamp, 0x1234ABCD, NULL, 0, 0, NULL, payload, 1, &pRtpPacket));
    pRtpPacket->pRawPacket = pRtpPacket->payload;
    return pRtpPacket;
}

// jitterBufferPush() inserts the packet into the hash table before it parses. If the
// parse fails, push must not return an error, or sendPacketToRtpReceiver() frees a
// packet the buffer still owns and a later drop frees it again.
TEST_F(JitterBufferFunctionalityTest, pushErrorPathDoesNotDoubleFreePacket)
{
    PJitterBuffer jitterBuffer = NULL;
    BOOL ownedByJitterBuffer;

    EXPECT_EQ(STATUS_SUCCESS,
              createJitterBuffer(reproFrameReadyFunc, reproFrameDroppedFunc, reproDepayRtpFunc, DEFAULT_JITTER_BUFFER_MAX_LATENCY,
                                 TEST_JITTER_BUFFER_CLOCK_RATE, (UINT64) this, &jitterBuffer));

    PRtpPacket p0 = reproMakePacket(0, 100, 0x01, TRUE);
    ownedByJitterBuffer = STATUS_SUCCEEDED(jitterBufferPush(jitterBuffer, p0, NULL));
    if (!ownedByJitterBuffer) {
        freeRtpPacket(&p0);
    }

    PRtpPacket p1 = reproMakePacket(1, 200, 0x02, TRUE);
    ownedByJitterBuffer = STATUS_SUCCEEDED(jitterBufferPush(jitterBuffer, p1, NULL));
    if (!ownedByJitterBuffer) {
        freeRtpPacket(&p1);
    }

    PRtpPacket pPoison = reproMakePacket(2, 300, 0xEE, TRUE);
    ownedByJitterBuffer = STATUS_SUCCEEDED(jitterBufferPush(jitterBuffer, pPoison, NULL));

    // Mirror sendPacketToRtpReceiver(): free only when push failed.
    if (!ownedByJitterBuffer) {
        freeRtpPacket(&pPoison);
    }

    jitterBufferDropBufferData(jitterBuffer, 2, 2, 300);
    freeJitterBuffer(&jitterBuffer);
}

// With head 0 and tail 65535 the buffered range covers every sequence number, so the closing parse drops nothing.
// The fixture's TearDown fails the test if freeJitterBuffer() does not free the packets.
TEST_F(JitterBufferFunctionalityTest, freeReleasesBufferedPackets)
{
    PJitterBuffer jitterBuffer = NULL;
    UINT16 seqNums[] = {0, 1, 5, 40000, 65535};
    UINT32 i;

    EXPECT_EQ(STATUS_SUCCESS,
              createJitterBuffer(reproFrameReadyFunc, reproFrameDroppedFunc, reproDepayRtpFunc, DEFAULT_JITTER_BUFFER_MAX_LATENCY,
                                 TEST_JITTER_BUFFER_CLOCK_RATE, (UINT64) this, &jitterBuffer));

    for (i = 0; i < ARRAY_SIZE(seqNums); i++) {
        PRtpPacket pRtpPacket = reproMakePacket(seqNums[i], 100 + i, 0x01, FALSE);
        if (STATUS_FAILED(jitterBufferPush(jitterBuffer, pRtpPacket, NULL))) {
            freeRtpPacket(&pRtpPacket);
        }
    }

    EXPECT_EQ(STATUS_SUCCESS, freeJitterBuffer(&jitterBuffer));
}

// Also works as closeBufferWithSingleContinousPacket
TEST_F(JitterBufferFunctionalityTest, continousPacketsComeInOrder)
{
    UINT32 i;
    UINT32 pktCount = 5;
    UINT32 startingSequenceNumber = 0;
    srand(time(0));
    startingSequenceNumber = rand()%UINT16_MAX;

    initializeJitterBuffer(3, 0, pktCount);

    // First frame "1" at timestamp 100 - rtp packet #0
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "1"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 1;
    mExpectedFrameSizeArr[0] = 1;

    // Second frame "2" "34" at timestamp 200 - rtp packet #1 #2
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[1]->header.timestamp = 200;
    mPRtpPackets[1]->header.sequenceNumber = startingSequenceNumber++;

    mPRtpPackets[2]->payloadLength = 2;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 4;
    mPRtpPackets[2]->payload[2] = 0; // following packet of a frame
    mPRtpPackets[2]->header.timestamp = 200;
    mPRtpPackets[2]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "234"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[1][0] = 2;
    mPExpectedFrameArr[1][1] = 3;
    mPExpectedFrameArr[1][2] = 4;
    mExpectedFrameSizeArr[1] = 3;

    // Third frame "56" "7" at timestamp 300 - rtp packet #3 #4
    mPRtpPackets[3]->payloadLength = 2;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 5;
    mPRtpPackets[3]->payload[1] = 6;
    mPRtpPackets[3]->payload[2] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = 300;
    mPRtpPackets[3]->header.sequenceNumber = startingSequenceNumber++;
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 7;
    mPRtpPackets[4]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[4]->header.timestamp = 300;
    mPRtpPackets[4]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "567" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[2][0] = 5;
    mPExpectedFrameArr[2][1] = 6;
    mPExpectedFrameArr[2][2] = 7;
    mExpectedFrameSizeArr[2] = 3;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 1:
            case 2:
                EXPECT_EQ(1, mReadyFrameIndex);
                break;
            case 3:
            case 4:
                EXPECT_EQ(2, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, continousPacketsComeOutOfOrder)
{
    UINT32 i;
    UINT32 pktCount = 5;
    UINT32 startingSequenceNumber = 0;

    //seeding with the current time
    srand(time(0));
    startingSequenceNumber = rand()%UINT16_MAX;
    initializeJitterBuffer(3, 0, pktCount);

    DLOGI("Starting sequence number: %u\n", startingSequenceNumber);
    // First frame "1" at timestamp 100 - rtp packet #0
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "1"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 1;
    mExpectedFrameSizeArr[0] = 1;

    // Second frame "2" "34" at timestamp 200 - rtp packet #3 #1
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 2;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = 200;
    mPRtpPackets[3]->header.sequenceNumber = startingSequenceNumber++;
    mPRtpPackets[1]->payloadLength = 2;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 3;
    mPRtpPackets[1]->payload[1] = 4;
    mPRtpPackets[1]->payload[2] = 0; // Following packet of a frame
    mPRtpPackets[1]->header.timestamp = 200;
    mPRtpPackets[1]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "234"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[1][0] = 2;
    mPExpectedFrameArr[1][1] = 3;
    mPExpectedFrameArr[1][2] = 4;
    mExpectedFrameSizeArr[1] = 3;

    // Third frame "56" "7" at timestamp 300 - rtp packet #2 #4
    mPRtpPackets[2]->payloadLength = 2;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 5;
    mPRtpPackets[2]->payload[1] = 6;
    mPRtpPackets[2]->payload[2] = 1; // First packet of a frame
    mPRtpPackets[2]->header.timestamp = 300;
    mPRtpPackets[2]->header.sequenceNumber = startingSequenceNumber++;
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 7;
    mPRtpPackets[4]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[4]->header.timestamp = 300;
    mPRtpPackets[4]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "567" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[2][0] = 5;
    mPExpectedFrameArr[2][1] = 6;
    mPExpectedFrameArr[2][2] = 7;
    mExpectedFrameSizeArr[2] = 3;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
            case 2:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 3:
            case 4:
                EXPECT_EQ(2, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

// This also serves as closeBufferWithMultipleImcompletePackets
TEST_F(JitterBufferFunctionalityTest, gapBetweenTwoContinousPackets)
{
    UINT32 i;
    UINT32 pktCount = 4;
    initializeJitterBuffer(1, 2, pktCount);

    // First frame "1" "2" "3" at timestamp 100 - rtp packet #0 #1 #2, not receiving #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 0;
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 3;
    mPRtpPackets[1]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[1]->header.timestamp = 100;
    mPRtpPackets[1]->header.sequenceNumber = 2;

    // Second frame "4" at timestamp 200 - rtp packet #3
    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 4;
    mPRtpPackets[2]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[2]->header.timestamp = 200;
    mPRtpPackets[2]->header.sequenceNumber = 3;

    // Third frame "5" at timestamp 300 - rtp packet #4, not receiving #4

    // Fourth frame "6" at timestamp 400 - rtp packet #5
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 6;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = 400;
    mPRtpPackets[3]->header.sequenceNumber = 5;

    // Expected to dropped frames when "1" "4" is not received
    mExpectedDroppedFrameTimestampArr[0] = 100;
    mExpectedDroppedFrameTimestampArr[1] = 200;

    // Expected to get frame "6"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 6;
    mExpectedFrameSizeArr[0] = 1;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        // packet "2" "5" is not received
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        EXPECT_EQ(0, mDroppedFrameIndex);
        EXPECT_EQ(0, mReadyFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, expiredCompleteFrameGotReadyFunc)
{
    UINT32 i;
    UINT32 pktCount = 2;
    initializeJitterBuffer(2, 0, pktCount);

    // First frame "1" at timestamp 100 - rtp packet #0
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;

    // Expected to get frame "1"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 1;
    mExpectedFrameSizeArr[0] = 1;

    // Second frame "2" at timestamp 3200 - rtp packet #1
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[1]->header.timestamp = 3200;

    // Expected to get frame "2"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[1][0] = 2;
    mExpectedFrameSizeArr[1] = 1;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 1:
                EXPECT_EQ(1, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }
    clearJitterBufferForTest();
}

// This also serves as closeBufferWithImcompletePacketsAndSingleContinousPacket
TEST_F(JitterBufferFunctionalityTest, expiredIncompleteFrameGotDropFunc)
{
    UINT32 i;
    UINT32 pktCount = 2;
    initializeJitterBuffer(1, 1, pktCount);

    // First frame "1" "2" at timestamp 100 - rtp packet #0 #1, not receiving #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 0;

    // Expected to dropped frame when "2" is not received
    mExpectedDroppedFrameTimestampArr[0] = 100;

    // Second frame "3" at timestamp 3200 - rtp packet #2
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 3;
    mPRtpPackets[1]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[1]->header.timestamp = 3200;
    mPRtpPackets[1]->header.sequenceNumber = 2;

    // Expected to get frame "3"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 3;
    mExpectedFrameSizeArr[0] = 1;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        // packet "2" is not received
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
                EXPECT_EQ(0, mDroppedFrameIndex);
                break;
            case 1:
                EXPECT_EQ(1, mDroppedFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mReadyFrameIndex);
    }
    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, closeBufferWithSingleImcompletePacket)
{
    UINT32 i;
    UINT32 pktCount = 2;
    initializeJitterBuffer(0, 1, pktCount);

    // First frame "1" "2" "3" at timestamp 100 - rtp packet #0 #1 #2, not receiving #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 0;
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 3;
    mPRtpPackets[1]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[1]->header.timestamp = 100;
    mPRtpPackets[1]->header.sequenceNumber = 2;

    // Expected to dropped frame when "2" is not received
    mExpectedDroppedFrameTimestampArr[0] = 100;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        // packet "2" is not received
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        EXPECT_EQ(0, mDroppedFrameIndex);
        EXPECT_EQ(0, mReadyFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, fillDataGiveExpectedData)
{
    PBYTE buffer = (PBYTE) MEMALLOC(2);
    UINT32 filledSize = 0, i = 0;
    BYTE expectedBuffer[] = {1, 2};
    initializeJitterBuffer(1, 0, 2);

    // First frame "1" "2" at timestamp 100 - rtp packet #0 #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[1]->header.timestamp = 100;

    // Expected to get frame "12"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(2);
    mPExpectedFrameArr[0][0] = 1;
    mPExpectedFrameArr[0][1] = 2;
    mExpectedFrameSizeArr[0] = 2;

    setPayloadToFree();

    for (i = 0; i < 2; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
    }

    EXPECT_EQ(STATUS_SUCCESS, jitterBufferFillFrameData(mJitterBuffer, buffer, 2, &filledSize, 0, 1));
    EXPECT_EQ(2, filledSize);
    EXPECT_EQ(0, MEMCMP(buffer, expectedBuffer, 2));

    clearJitterBufferForTest();
    MEMFREE(buffer);
}

TEST_F(JitterBufferFunctionalityTest, fillDataReturnErrorWithImcompleteFrame)
{
    PBYTE buffer = (PBYTE) MEMALLOC(2);
    UINT32 filledSize = 0, i = 0;
    initializeJitterBuffer(0, 1, 2);

    // First frame "1" "2" at timestamp 100 - rtp packet #0 #2
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 0;
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[1]->header.timestamp = 100;
    mPRtpPackets[1]->header.sequenceNumber = 2;

    // Expected to drop frame for timestamp 100
    mExpectedDroppedFrameTimestampArr[0] = 100;

    setPayloadToFree();

    for (i = 0; i < 2; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
    }

    EXPECT_EQ(STATUS_HASH_KEY_NOT_PRESENT, jitterBufferFillFrameData(mJitterBuffer, buffer, 2, &filledSize, 0, 1));

    clearJitterBufferForTest();
    MEMFREE(buffer);
}

TEST_F(JitterBufferFunctionalityTest, fillDataReturnErrorWithNotEnoughOutputBuffer)
{
    PBYTE buffer = (PBYTE) MEMALLOC(1);
    UINT32 filledSize = 0, i = 0;
    initializeJitterBuffer(1, 0, 2);

    // First frame "1" "2" at timestamp 100 - rtp packet #0 #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[1]->header.timestamp = 100;

    // Expected to get frame "12"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(2);
    mPExpectedFrameArr[0][0] = 1;
    mPExpectedFrameArr[0][1] = 2;
    mExpectedFrameSizeArr[0] = 2;

    setPayloadToFree();

    for (i = 0; i < 2; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
    }

    EXPECT_EQ(STATUS_BUFFER_TOO_SMALL, jitterBufferFillFrameData(mJitterBuffer, buffer, 1, &filledSize, 0, 1));

    clearJitterBufferForTest();
    MEMFREE(buffer);
}

TEST_F(JitterBufferFunctionalityTest, dropDataGivenSmallStartAndLargeEnd)
{
    UINT32 i = 0;
    initializeJitterBuffer(0, 1, 2);

    // First frame "1" "2" at timestamp 100 - rtp packet #0 #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[1]->header.timestamp = 100;

    // Expected to drop frame for timestamp 100
    mExpectedDroppedFrameTimestampArr[0] = 100;

    setPayloadToFree();

    for (i = 0; i < 2; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
    }

    EXPECT_EQ(STATUS_SUCCESS, jitterBufferDropBufferData(mJitterBuffer, 1, 2, 100));

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, dropDataGivenLargeStartAndSmallEnd)
{
    UINT32 i = 0;
    initializeJitterBuffer(0, 0, 2);

    // First frame "1" "2" at timestamp 100 - rtp packet #0 #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[1]->payloadLength = 2;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[2] = 0; // Following packet of a frame
    mPRtpPackets[1]->header.timestamp = 100;

    setPayloadToFree();

    for (i = 0; i < 2; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
    }

    // Directly drops all frames 10 - 65535 and 0 - 2, so no frame will be reported as ready/dropped callback
    EXPECT_EQ(STATUS_SUCCESS, jitterBufferDropBufferData(mJitterBuffer, 10, 2, 100));

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, continousPacketsComeInCycling)
{
    UINT32 i;
    UINT32 pktCount = 4;
    initializeJitterBuffer(4, 0, pktCount);

    // First frame "1" at timestamp 100 - rtp packet #65534
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 65534;

    // Expected to get frame "1"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 1;
    mExpectedFrameSizeArr[0] = 1;

    // Second frame "2" at timestamp 200 - rtp packet #65535
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[1]->header.timestamp = 200;
    mPRtpPackets[1]->header.sequenceNumber = 65535;

    // Expected to get frame "2"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[1][0] = 2;
    mExpectedFrameSizeArr[1] = 1;

    // Third frame "3" at timestamp 300 - rtp packet #0
    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[2]->header.timestamp = 300;
    mPRtpPackets[2]->header.sequenceNumber = 0;

    // Expected to get frame "3" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[2][0] = 3;
    mExpectedFrameSizeArr[2] = 1;

    // Third frame "4" at timestamp 400 - rtp packet #1
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 4;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = 400;
    mPRtpPackets[3]->header.sequenceNumber = 1;

    // Expected to get frame "4" at close
    mPExpectedFrameArr[3] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[3][0] = 4;
    mExpectedFrameSizeArr[3] = 1;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 1:
                EXPECT_EQ(1, mReadyFrameIndex);
                break;
            case 2:
                EXPECT_EQ(2, mReadyFrameIndex);
                break;
            case 3:
                EXPECT_EQ(3, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, getFrameReadyAfterDroppedFrame)
{
    UINT32 i = 0;
    initializeJitterBuffer(3, 1, 5);

    // First frame "1" "2" at timestamp 100 - rtp packet #0 #1, dropped #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 0;

    // Expected to drop frame for timestamp 100
    mExpectedDroppedFrameTimestampArr[0] = 100;

    // Second frame "3" "4" at timestamp 200 - rtp packet #3 #4
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 3;
    mPRtpPackets[1]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[1]->header.timestamp = 200;
    mPRtpPackets[1]->header.sequenceNumber = 3;
    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 4;
    mPRtpPackets[2]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[2]->header.timestamp = 200;
    mPRtpPackets[2]->header.sequenceNumber = 4;

    // Expected to get frame "34" at timestamp 200
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(2);
    mPExpectedFrameArr[0][0] = 3;
    mPExpectedFrameArr[0][1] = 4;
    mExpectedFrameSizeArr[0] = 2;

    // Second frame "5" at timestamp 300 - rtp packet #5
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 5;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = 300;
    mPRtpPackets[3]->header.sequenceNumber = 5;

    // Expected to get frame "5" at timestamp 300
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[1][0] = 5;
    mExpectedFrameSizeArr[1] = 1;

    // Second frame "6" at timestamp 3000 - rtp packet #6
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 6;
    mPRtpPackets[4]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[4]->header.timestamp = 3000;
    mPRtpPackets[4]->header.sequenceNumber = 6;

    // Expected to get frame "6" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[2][0] = 6;
    mExpectedFrameSizeArr[2] = 1;

    setPayloadToFree();

    for (i = 0; i < 5; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(0, mDroppedFrameIndex);
                break;
            case 1:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(0, mDroppedFrameIndex);
                break;
            case 2:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(0, mDroppedFrameIndex);
                break;
            case 3:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(0, mDroppedFrameIndex);
                break;
            case 4:
                EXPECT_EQ(2, mReadyFrameIndex);
                EXPECT_EQ(1, mDroppedFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, pushFrameArrivingLate)
{
    UINT32 i = 0;
    initializeJitterBuffer(1, 0, 2);

    // First frame "1" at timestamp 3000 - rtp packet #1
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 3000;
    mPRtpPackets[0]->header.sequenceNumber = 1;

    // Expected to get frame "1" at timestamp 3000
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 1;
    mExpectedFrameSizeArr[0] = 1;

    // Second frame "0" at timestamp 200 - rtp packet #0
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 0;
    mPRtpPackets[1]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[1]->header.timestamp = 200;
    mPRtpPackets[1]->header.sequenceNumber = 0;

    // No drop frame/frame ready for second frame as it is not pushed into jitter buffer but should get freed

    setPayloadToFree();

    for (i = 0; i < 2; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(0, mDroppedFrameIndex);
                break;
            case 1:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(0, mDroppedFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, missingSecondPacketInSecondFrame)
{
    UINT32 i;
    UINT32 pktCount = 7;
    initializeJitterBuffer(2, 1, pktCount);

    // First frame "1273" at timestamp 100 
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 0;

    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0; // following packet
    mPRtpPackets[1]->header.timestamp = 100;
    mPRtpPackets[1]->header.sequenceNumber = 1;

    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 7;
    mPRtpPackets[2]->payload[1] = 0; // following packet
    mPRtpPackets[2]->header.timestamp = 100;
    mPRtpPackets[2]->header.sequenceNumber = 2;

    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 3;
    mPRtpPackets[3]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[3]->header.timestamp = 100;
    mPRtpPackets[3]->header.sequenceNumber = 3;

    // Expected to get frame "1273"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(4);
    mPExpectedFrameArr[0][0] = 1;
    mPExpectedFrameArr[0][1] = 2;
    mPExpectedFrameArr[0][2] = 7;
    mPExpectedFrameArr[0][3] = 3;
    mExpectedFrameSizeArr[0] = 4;

    // Second frame "4?3" at timestamp 200 - missing contents of packet #5
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 4;
    mPRtpPackets[4]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[4]->header.timestamp = 200;
    mPRtpPackets[4]->header.sequenceNumber = 4;

    mPRtpPackets[5]->payloadLength = 1;
    mPRtpPackets[5]->payload = (PBYTE) MEMALLOC(mPRtpPackets[5]->payloadLength + 1);
    mPRtpPackets[5]->payload[0] = 3;
    mPRtpPackets[5]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[5]->header.timestamp = 200;
    mPRtpPackets[5]->header.sequenceNumber = 6;


    // Third frame "6" at timestamp 400 - rtp packet #7
    mPRtpPackets[6]->payloadLength = 1;
    mPRtpPackets[6]->payload = (PBYTE) MEMALLOC(mPRtpPackets[6]->payloadLength + 1);
    mPRtpPackets[6]->payload[0] = 6;
    mPRtpPackets[6]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[6]->header.timestamp = 400;
    mPRtpPackets[6]->header.sequenceNumber = 7;

    // Expected to dropped a frame when "5" is not received
    mExpectedDroppedFrameTimestampArr[0] = 200;

    // Expected to get frame "6"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[1][0] = 6;
    mExpectedFrameSizeArr[1] = 1;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        // packet "2" "5" is not received
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
            case 2:
            case 3:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 4:
            case 5:
            case 6:
                EXPECT_EQ(1, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }
    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, incompleteFirstFrame)
{
    UINT32 i;
    UINT32 pktCount = 5;
    initializeJitterBuffer(2, 1, pktCount);

    // First frame "1" at timestamp 100, has no start - rtp packet #0
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 0; // following packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;

    // Second frame "2" "34" at timestamp 200 - rtp packet #1 #2
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[1]->header.timestamp = 200;
    mPRtpPackets[2]->payloadLength = 2;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 4;
    mPRtpPackets[2]->payload[2] = 0; // following packet of a frame
    mPRtpPackets[2]->header.timestamp = 200;

    // Expected to get frame "234"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[0][0] = 2;
    mPExpectedFrameArr[0][1] = 3;
    mPExpectedFrameArr[0][2] = 4;
    mExpectedFrameSizeArr[0] = 3;

    // Third frame "56" "7" at timestamp 300 - rtp packet #3 #4
    mPRtpPackets[3]->payloadLength = 2;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 5;
    mPRtpPackets[3]->payload[1] = 6;
    mPRtpPackets[3]->payload[2] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = 300;
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 7;
    mPRtpPackets[4]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[4]->header.timestamp = 300;

    // Expected to get frame "567" at close
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[1][0] = 5;
    mPExpectedFrameArr[1][1] = 6;
    mPExpectedFrameArr[1][2] = 7;
    mExpectedFrameSizeArr[1] = 3;

    // Expected to drop first frame when we clear the buffer and it is still incomplete
    mExpectedDroppedFrameTimestampArr[0] = 100;
    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        EXPECT_EQ(0, mReadyFrameIndex);
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, outOfOrderFirstFrame)
{
    UINT32 i;
    UINT32 pktCount = 7;
    initializeJitterBuffer(3, 0, pktCount);

    // First frame "1" at timestamp 100, has no start - rtp packet #0
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 0; // following packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 1;

    // Second frame "2" "34" at timestamp 200 - rtp packet #1 #2
    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[1]->header.timestamp = 200;
    mPRtpPackets[1]->header.sequenceNumber = 3;
    mPRtpPackets[2]->payloadLength = 2;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 4;
    mPRtpPackets[2]->payload[2] = 0; // following packet of a frame
    mPRtpPackets[2]->header.timestamp = 200;
    mPRtpPackets[2]->header.sequenceNumber = 4;

    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 9;
    mPRtpPackets[3]->payload[1] = 0; // following packet of a frame
    mPRtpPackets[3]->header.timestamp = 100;
    mPRtpPackets[3]->header.sequenceNumber = 2;
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 8;
    mPRtpPackets[4]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[4]->header.timestamp = 100;
    mPRtpPackets[4]->header.sequenceNumber = 0;

    // Expected to get frames "819" "234"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[0][0] = 8;
    mPExpectedFrameArr[0][1] = 1;
    mPExpectedFrameArr[0][2] = 9;
    mExpectedFrameSizeArr[0] = 3;

    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[1][0] = 2;
    mPExpectedFrameArr[1][1] = 3;
    mPExpectedFrameArr[1][2] = 4;
    mExpectedFrameSizeArr[1] = 3;

    // Third frame "56" "7" at timestamp 300 - rtp packet #3 #4
    mPRtpPackets[5]->payloadLength = 2;
    mPRtpPackets[5]->payload = (PBYTE) MEMALLOC(mPRtpPackets[5]->payloadLength + 1);
    mPRtpPackets[5]->payload[0] = 5;
    mPRtpPackets[5]->payload[1] = 6;
    mPRtpPackets[5]->payload[2] = 1; // First packet of a frame
    mPRtpPackets[5]->header.timestamp = 300;
    mPRtpPackets[5]->header.sequenceNumber = 5;
    mPRtpPackets[6]->payloadLength = 1;
    mPRtpPackets[6]->payload = (PBYTE) MEMALLOC(mPRtpPackets[6]->payloadLength + 1);
    mPRtpPackets[6]->payload[0] = 7;
    mPRtpPackets[6]->payload[1] = 0; // Following packet of a frame
    mPRtpPackets[6]->header.timestamp = 300;
    mPRtpPackets[6]->header.sequenceNumber = 6;

    // Expected to get frame "567" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(3);
    mPExpectedFrameArr[2][0] = 5;
    mPExpectedFrameArr[2][1] = 6;
    mPExpectedFrameArr[2][2] = 7;
    mExpectedFrameSizeArr[2] = 3;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
            case 2:
            case 3:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 4:
                EXPECT_EQ(1, mReadyFrameIndex);
                break;
            case 5:
                EXPECT_EQ(2, mReadyFrameIndex);
                break;
            case 6:
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

// Records the timestamps and sizes of the frames a jitter buffer delivers and drops
struct FrameSizeLimitEvents {
    PJitterBuffer pJitterBuffer = NULL;
    std::vector<UINT32> readyTimestamps;
    std::vector<UINT32> readySizes;
    std::vector<UINT32> droppedTimestamps;
};

static STATUS frameSizeLimitFrameReady(UINT64 customData, UINT16 startIndex, UINT16 endIndex, UINT32 frameSize)
{
    UNUSED_PARAM(endIndex);
    FrameSizeLimitEvents* pEvents = (FrameSizeLimitEvents*) customData;
    UINT64 hashValue = 0;
    UINT32 timestamp = MAX_UINT32;

    if (STATUS_SUCCEEDED(hashTableGet(pEvents->pJitterBuffer->pPkgBufferHashTable, startIndex, &hashValue)) && hashValue != 0) {
        timestamp = ((PRtpPacket) hashValue)->header.timestamp;
    }
    pEvents->readyTimestamps.push_back(timestamp);
    pEvents->readySizes.push_back(frameSize);
    return STATUS_SUCCESS;
}

static STATUS frameSizeLimitFrameDropped(UINT64 customData, UINT16 startIndex, UINT16 endIndex, UINT32 timestamp)
{
    UNUSED_PARAM(startIndex);
    UNUSED_PARAM(endIndex);
    ((FrameSizeLimitEvents*) customData)->droppedTimestamps.push_back(timestamp);
    return STATUS_SUCCESS;
}

// Two packets of HALF_MAX_INBOUND_FRAME_SIZE are exactly MAX_INBOUND_FRAME_SIZE_BYTES. Two packets of HALF_MAX_INBOUND_FRAME_SIZE + 1 are over it.
#define HALF_MAX_INBOUND_FRAME_SIZE (MAX_INBOUND_FRAME_SIZE_BYTES / 2)

static void createFrameSizeLimitJitterBuffer(FrameSizeLimitEvents& events)
{
    ASSERT_EQ(STATUS_SUCCESS,
              createJitterBuffer(frameSizeLimitFrameReady, frameSizeLimitFrameDropped, reproDepayRtpFunc, DEFAULT_JITTER_BUFFER_MAX_LATENCY,
                                 TEST_JITTER_BUFFER_CLOCK_RATE, (UINT64) &events, &events.pJitterBuffer));
}

// Pushes a packet with payloadLength bytes and returns whether the jitter buffer discarded it
static BOOL pushFrameSizeLimitPacket(FrameSizeLimitEvents& events, UINT16 sequenceNumber, UINT32 timestamp, UINT32 payloadLength, BOOL isStart)
{
    PRtpPacket pRtpPacket = NULL;
    PBYTE payload = (PBYTE) MEMALLOC(payloadLength + 1);
    BOOL discarded = FALSE;

    MEMSET(payload, 0xAB, payloadLength);
    payload[payloadLength] = isStart ? 1 : 0;
    EXPECT_EQ(STATUS_SUCCESS,
              createRtpPacket(2, FALSE, FALSE, 0, FALSE, 96, sequenceNumber, timestamp, 0x1234ABCD, NULL, 0, 0, NULL, payload, payloadLength,
                              &pRtpPacket));
    pRtpPacket->pRawPacket = payload;
    EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(events.pJitterBuffer, pRtpPacket, &discarded));
    return discarded;
}

// Once a frame is over MAX_INBOUND_FRAME_SIZE_BYTES, its remaining packets are discarded and it is dropped when the next frame arrives.
// Later frames are delivered. A frame of exactly MAX_INBOUND_FRAME_SIZE_BYTES is delivered.
TEST_F(JitterBufferFunctionalityTest, packetsOfFrameLargerThanMaxInboundFrameSizeAreDiscarded)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 0, 100, HALF_MAX_INBOUND_FRAME_SIZE + 1, TRUE)); // A: over the limit at the second packet
    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 1, 100, HALF_MAX_INBOUND_FRAME_SIZE + 1, FALSE));
    EXPECT_TRUE(pushFrameSizeLimitPacket(events, 2, 100, 1, FALSE));
    EXPECT_TRUE(events.droppedTimestamps.empty());

    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 3, 200, MAX_INBOUND_FRAME_SIZE_BYTES, TRUE)); // B: exactly the limit. A is dropped.
    EXPECT_EQ(std::vector<UINT32>({100}), events.droppedTimestamps);

    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 4, 300, 1, TRUE)); // C: B is delivered
    EXPECT_EQ(std::vector<UINT32>({200}), events.readyTimestamps);
    EXPECT_EQ(std::vector<UINT32>({MAX_INBOUND_FRAME_SIZE_BYTES}), events.readySizes);
    EXPECT_EQ(std::vector<UINT32>({100}), events.droppedTimestamps);

    freeJitterBuffer(&events.pJitterBuffer);
}

// An oversized frame behind an incomplete frame is dropped as soon as the earlier frame is delivered, without waiting for the latency timeout
TEST_F(JitterBufferFunctionalityTest, frameLargerThanMaxInboundFrameSizeBehindIncompleteFrameIsDroppedWithoutWaiting)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 0, 100, 1, TRUE); // A, sequence number 1 is late
    pushFrameSizeLimitPacket(events, 2, 100, 1, FALSE);
    pushFrameSizeLimitPacket(events, 3, 200, HALF_MAX_INBOUND_FRAME_SIZE + 1, TRUE); // B: over the limit while A is the earliest frame
    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 4, 200, HALF_MAX_INBOUND_FRAME_SIZE + 1, FALSE));
    EXPECT_TRUE(pushFrameSizeLimitPacket(events, 5, 200, 1, FALSE));
    pushFrameSizeLimitPacket(events, 6, 300, 1, TRUE); // C
    EXPECT_TRUE(events.readyTimestamps.empty());
    EXPECT_TRUE(events.droppedTimestamps.empty());

    // A's late packet completes A. A is delivered and B is dropped in the same push.
    pushFrameSizeLimitPacket(events, 1, 100, 1, FALSE);
    EXPECT_EQ(std::vector<UINT32>({100}), events.readyTimestamps);
    EXPECT_EQ(std::vector<UINT32>({200}), events.droppedTimestamps);

    pushFrameSizeLimitPacket(events, 7, 400, 1, TRUE); // D: C is delivered
    EXPECT_EQ(std::vector<UINT32>({100, 300}), events.readyTimestamps);
    EXPECT_EQ(std::vector<UINT32>({200}), events.droppedTimestamps);

    freeJitterBuffer(&events.pJitterBuffer);
}

// Consecutive oversized frames behind an incomplete frame are all dropped as soon as the earlier frame is delivered
TEST_F(JitterBufferFunctionalityTest, consecutiveFramesLargerThanMaxInboundFrameSizeAreDroppedWithoutWaiting)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 0, 100, 1, TRUE);                               // A, sequence number 1 is late
    pushFrameSizeLimitPacket(events, 2, 200, HALF_MAX_INBOUND_FRAME_SIZE + 1, TRUE); // B: over the limit at the second packet
    pushFrameSizeLimitPacket(events, 3, 200, HALF_MAX_INBOUND_FRAME_SIZE + 1, FALSE);
    EXPECT_TRUE(pushFrameSizeLimitPacket(events, 4, 200, 1, FALSE));
    pushFrameSizeLimitPacket(events, 5, 300, HALF_MAX_INBOUND_FRAME_SIZE + 1, TRUE); // C: over the limit at the second packet
    pushFrameSizeLimitPacket(events, 6, 300, HALF_MAX_INBOUND_FRAME_SIZE + 1, FALSE);
    EXPECT_TRUE(pushFrameSizeLimitPacket(events, 7, 300, 1, FALSE));
    pushFrameSizeLimitPacket(events, 8, 400, 1, TRUE); // D

    // A's late packet completes A. A is delivered and B and C are dropped in the same push.
    pushFrameSizeLimitPacket(events, 1, 100, 1, FALSE);
    EXPECT_EQ(std::vector<UINT32>({100}), events.readyTimestamps);
    EXPECT_EQ(std::vector<UINT32>({200, 300}), events.droppedTimestamps);

    pushFrameSizeLimitPacket(events, 9, 500, 1, TRUE); // E: D is delivered
    EXPECT_EQ(std::vector<UINT32>({100, 400}), events.readyTimestamps);

    freeJitterBuffer(&events.pJitterBuffer);
}

// A packet of an oversized frame that arrives after the next frame has started is dropped with the oversized frame
TEST_F(JitterBufferFunctionalityTest, latePacketOfFrameLargerThanMaxInboundFrameSizeIsDroppedWithIt)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 0, 100, 1, TRUE);                               // A, sequence number 1 is late
    pushFrameSizeLimitPacket(events, 2, 200, HALF_MAX_INBOUND_FRAME_SIZE + 1, TRUE); // B: over the limit at the second packet
    pushFrameSizeLimitPacket(events, 3, 200, HALF_MAX_INBOUND_FRAME_SIZE + 1, FALSE);
    pushFrameSizeLimitPacket(events, 5, 300, 1, TRUE);  // C arrives before B's last packet
    pushFrameSizeLimitPacket(events, 4, 200, 1, FALSE); // B's last packet

    // A's late packet completes A. A is delivered and B is dropped once, with its last packet.
    pushFrameSizeLimitPacket(events, 1, 100, 1, FALSE);
    pushFrameSizeLimitPacket(events, 6, 400, 1, TRUE); // D: C is delivered
    EXPECT_EQ(std::vector<UINT32>({100, 300}), events.readyTimestamps);
    EXPECT_EQ(std::vector<UINT32>({200}), events.droppedTimestamps);

    freeJitterBuffer(&events.pJitterBuffer);
}

// An oversized frame just before the RTP timestamp wraps is dropped, and the frames after the wrap are delivered
TEST_F(JitterBufferFunctionalityTest, frameLargerThanMaxInboundFrameSizeBeforeTimestampWrapIsDropped)
{
    FrameSizeLimitEvents events;
    UINT32 discardedCount = 0;
    UINT16 i;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 10, 0xFFFFFF00, HALF_MAX_INBOUND_FRAME_SIZE + 1, TRUE); // A: over the limit at the second packet
    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 11, 0xFFFFFF00, HALF_MAX_INBOUND_FRAME_SIZE + 1, FALSE));
    for (i = 0; i < 20; i++) { // frames after the wrap, one packet each
        discardedCount += pushFrameSizeLimitPacket(events, 12 + i, 100 + 100 * i, 1, TRUE) ? 1 : 0;
    }
    EXPECT_EQ(0, discardedCount);
    EXPECT_EQ(std::vector<UINT32>({0xFFFFFF00}), events.droppedTimestamps);
    EXPECT_EQ(19, events.readyTimestamps.size());

    freeJitterBuffer(&events.pJitterBuffer);
}

// An oversized frame that is still in the buffer when it is closed is dropped, not delivered
TEST_F(JitterBufferFunctionalityTest, frameLargerThanMaxInboundFrameSizeIsDroppedWhenBufferIsClosed)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 0, 100, HALF_MAX_INBOUND_FRAME_SIZE + 1, TRUE); // A: over the limit at the second packet
    pushFrameSizeLimitPacket(events, 1, 100, HALF_MAX_INBOUND_FRAME_SIZE + 1, FALSE);
    freeJitterBuffer(&events.pJitterBuffer);

    EXPECT_TRUE(events.readyTimestamps.empty());
    EXPECT_EQ(std::vector<UINT32>({100}), events.droppedTimestamps);
}

// A late packet of an earlier frame in the middle of a frame does not restart the frame's byte count
TEST_F(JitterBufferFunctionalityTest, latePacketOfEarlierFrameDoesNotResetFrameSize)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 10, 3000, 1, TRUE); // A
    pushFrameSizeLimitPacket(events, 11, 3100, HALF_MAX_INBOUND_FRAME_SIZE, TRUE); // B: exactly the limit after two packets. A is delivered.
    pushFrameSizeLimitPacket(events, 12, 3100, HALF_MAX_INBOUND_FRAME_SIZE, FALSE);
    EXPECT_TRUE(pushFrameSizeLimitPacket(events, 5, 50, 1, TRUE)); // late packet of an earlier frame, outside the latency tolerance
    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 13, 3100, HALF_MAX_INBOUND_FRAME_SIZE, FALSE)); // B is over the limit
    EXPECT_TRUE(pushFrameSizeLimitPacket(events, 14, 3100, HALF_MAX_INBOUND_FRAME_SIZE, FALSE));
    pushFrameSizeLimitPacket(events, 15, 3200, 1, TRUE); // C: B is dropped
    EXPECT_EQ(std::vector<UINT32>({3000}), events.readyTimestamps);
    EXPECT_EQ(std::vector<UINT32>({3100}), events.droppedTimestamps);

    freeJitterBuffer(&events.pJitterBuffer);
}

// A duplicate of a packet that is already buffered is not counted again
TEST_F(JitterBufferFunctionalityTest, duplicatePacketIsNotCountedTowardsMaxInboundFrameSize)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 0, 100, 1, TRUE);                           // A
    pushFrameSizeLimitPacket(events, 1, 200, HALF_MAX_INBOUND_FRAME_SIZE, TRUE); // B: exactly the limit in three packets
    pushFrameSizeLimitPacket(events, 1, 200, HALF_MAX_INBOUND_FRAME_SIZE, TRUE); // duplicate of B's first packet
    pushFrameSizeLimitPacket(events, 2, 200, HALF_MAX_INBOUND_FRAME_SIZE - 1, FALSE);
    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 3, 200, 1, FALSE)); // kept, because the duplicate is not counted
    pushFrameSizeLimitPacket(events, 4, 300, 1, TRUE);                // C: B is delivered
    EXPECT_EQ(std::vector<UINT32>({100, 200}), events.readyTimestamps);
    EXPECT_TRUE(events.droppedTimestamps.empty());

    freeJitterBuffer(&events.pJitterBuffer);
}

// An oversized frame whose buffered packets have no gap is dropped, not delivered
TEST_F(JitterBufferFunctionalityTest, frameLargerThanMaxInboundFrameSizeWithoutGapIsDropped)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 1, 200, HALF_MAX_INBOUND_FRAME_SIZE, TRUE); // B: exactly the limit after two packets
    pushFrameSizeLimitPacket(events, 2, 200, HALF_MAX_INBOUND_FRAME_SIZE, FALSE);
    pushFrameSizeLimitPacket(events, 0, 200, 1, TRUE); // B's first packet arrives last and takes it over the limit
    pushFrameSizeLimitPacket(events, 3, 300, 1, TRUE); // C: B is dropped
    EXPECT_TRUE(events.readyTimestamps.empty());
    EXPECT_EQ(std::vector<UINT32>({200}), events.droppedTimestamps);

    freeJitterBuffer(&events.pJitterBuffer);
}

// A late RTP packet that arrives after an oversized frame crosses the threshold fills its gap, so the frame is rejected without waiting
TEST_F(JitterBufferFunctionalityTest, latePacketBeforeCrossingPacketFillsItsGap)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 0, 100, 1, TRUE);                           // A
    pushFrameSizeLimitPacket(events, 1, 200, HALF_MAX_INBOUND_FRAME_SIZE, TRUE); // B, sequence number 2 is late
    pushFrameSizeLimitPacket(events, 3, 200, HALF_MAX_INBOUND_FRAME_SIZE, FALSE);
    pushFrameSizeLimitPacket(events, 4, 200, 1, FALSE);              // B crosses the threshold
    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 2, 200, 1, FALSE)); // B's late RTP packet is kept
    pushFrameSizeLimitPacket(events, 5, 300, 1, TRUE);               // C: B is rejected
    EXPECT_EQ(std::vector<UINT32>({100}), events.readyTimestamps);
    EXPECT_EQ(std::vector<UINT32>({200}), events.droppedTimestamps);

    freeJitterBuffer(&events.pJitterBuffer);
}

// The limit applies to the depayloaded frame. An H.264 frame of exactly MAX_OUTBOUND_FRAME_SIZE_BYTES with a 4-byte start code,
// packetized as writeFrame() does, is delivered with MAX_INBOUND_FRAME_SIZE_BYTES even though its RTP payloads add FU-A headers.
TEST_F(JitterBufferFunctionalityTest, h264FrameOfMaxOutboundFrameSizeIsDelivered)
{
    FrameSizeLimitEvents events;
    UINT32 frameSize = MAX_OUTBOUND_FRAME_SIZE_BYTES, payloadLength = 0, packetCount = 0, i, offset = 0;
    PBYTE pFrame = (PBYTE) MEMALLOC(frameSize);
    PBYTE pPayloads = NULL, payload;
    PUINT32 pPacketLengths = NULL;
    PRtpPacket pRtpPacket;

    ASSERT_NE(nullptr, pFrame);
    MEMSET(pFrame, 0xAB, frameSize);
    pFrame[0] = 0x00;
    pFrame[1] = 0x00;
    pFrame[2] = 0x00;
    pFrame[3] = 0x01;
    pFrame[4] = 0x65; // IDR slice

    ASSERT_EQ(STATUS_SUCCESS, createPayloadForH264(DEFAULT_MTU_SIZE_BYTES, pFrame, frameSize, NULL, &payloadLength, NULL, &packetCount));
    pPayloads = (PBYTE) MEMALLOC(payloadLength);
    pPacketLengths = (PUINT32) MEMALLOC(packetCount * SIZEOF(UINT32));
    ASSERT_EQ(STATUS_SUCCESS,
              createPayloadForH264(DEFAULT_MTU_SIZE_BYTES, pFrame, frameSize, pPayloads, &payloadLength, pPacketLengths, &packetCount));
    EXPECT_GT(payloadLength, MAX_INBOUND_FRAME_SIZE_BYTES);

    ASSERT_EQ(STATUS_SUCCESS,
              createJitterBuffer(frameSizeLimitFrameReady, frameSizeLimitFrameDropped, depayH264FromRtpPayload, DEFAULT_JITTER_BUFFER_MAX_LATENCY,
                                 VIDEO_CLOCKRATE, (UINT64) &events, &events.pJitterBuffer));

    // The frame, then a one-packet frame so the first one is delivered
    for (i = 0; i <= packetCount; i++) {
        pRtpPacket = NULL;
        if (i < packetCount) {
            payload = (PBYTE) MEMALLOC(pPacketLengths[i]);
            MEMCPY(payload, pPayloads + offset, pPacketLengths[i]);
            offset += pPacketLengths[i];
            ASSERT_EQ(STATUS_SUCCESS,
                      createRtpPacket(2, FALSE, FALSE, 0, FALSE, 96, (UINT16) i, 90000, 0x1234ABCD, NULL, 0, 0, NULL, payload, pPacketLengths[i],
                                      &pRtpPacket));
        } else {
            payload = (PBYTE) MEMALLOC(2);
            payload[0] = 0x41; // non-IDR slice
            payload[1] = 0xAB;
            ASSERT_EQ(STATUS_SUCCESS,
                      createRtpPacket(2, FALSE, FALSE, 0, FALSE, 96, (UINT16) i, 93000, 0x1234ABCD, NULL, 0, 0, NULL, payload, 2, &pRtpPacket));
        }
        pRtpPacket->pRawPacket = payload;
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(events.pJitterBuffer, pRtpPacket, NULL));
    }
    EXPECT_EQ(std::vector<UINT32>({frameSize}), events.readySizes);
    EXPECT_TRUE(events.droppedTimestamps.empty());

    freeJitterBuffer(&events.pJitterBuffer);
    MEMFREE(pFrame);
    MEMFREE(pPayloads);
    MEMFREE(pPacketLengths);
}

// A late duplicate of a delivered frame's packet is stored below the head, where the closing parse does not look.
// The fixture's TearDown fails the test if freeJitterBuffer() does not free it.
TEST_F(JitterBufferFunctionalityTest, freeReleasesPacketBelowHead)
{
    FrameSizeLimitEvents events;
    createFrameSizeLimitJitterBuffer(events);

    pushFrameSizeLimitPacket(events, 0, 100, 1, TRUE);               // A
    pushFrameSizeLimitPacket(events, 1, 200, 1, TRUE);               // B: A is delivered
    pushFrameSizeLimitPacket(events, 2, 300, 1, TRUE);               // C: B is delivered
    EXPECT_FALSE(pushFrameSizeLimitPacket(events, 0, 100, 1, TRUE)); // late duplicate of A's packet, stored below the head
    EXPECT_EQ(std::vector<UINT32>({100, 200}), events.readyTimestamps);

    EXPECT_EQ(STATUS_SUCCESS, freeJitterBuffer(&events.pJitterBuffer));
}

TEST_F(JitterBufferFunctionalityTest, latePacketsOfAlreadyDroppedFrame)
{
    UINT32 i = 0;
    UINT32 pktCount = 4;
    initializeJitterBuffer(1, 1, pktCount);

    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 0;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 0;

    mPRtpPackets[1]->payloadLength = 4;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 1;
    mPRtpPackets[1]->payload[1] = 1;
    mPRtpPackets[1]->payload[2] = 1;
    mPRtpPackets[1]->payload[3] = 1;
    mPRtpPackets[1]->payload[4] = 0; // following packet of a frame
    mPRtpPackets[1]->header.timestamp = 100;
    mPRtpPackets[1]->header.sequenceNumber = 1;

    // Second frame "1" at timestamp 3000 - forces drop of earlier incomplete frame due to maxLatency being exceeded
    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 1;
    mPRtpPackets[2]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[2]->header.timestamp = 3000;
    mPRtpPackets[2]->header.sequenceNumber = 3;

    // Expected to get frame "1" at timestamp 3000
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 1;
    mExpectedFrameSizeArr[0] = 1;

    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 2;
    mPRtpPackets[3]->payload[1] = 0; // following packet of a frame
    mPRtpPackets[3]->header.timestamp = 100;
    mPRtpPackets[3]->header.sequenceNumber = 2;

    // Expected to drop first frame
    mExpectedDroppedFrameTimestampArr[0] = 100;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(0, mDroppedFrameIndex);
                break;
            case 2:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(1, mDroppedFrameIndex);
                break;
            case 3:
                EXPECT_EQ(0, mReadyFrameIndex);
                EXPECT_EQ(1, mDroppedFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, timestampOverflowTest)
{
    UINT32 i;
    UINT32 pktCount = 7;
    UINT32 startingSequenceNumber = 0;
    UINT32 missingSequenceNumber = 0;
    initializeJitterBuffer(4, 0, pktCount);
    srand(time(0));
    startingSequenceNumber = rand()%UINT16_MAX;

    // First frame "1"
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = MAX_RTP_TIMESTAMP - 500;
    mPRtpPackets[0]->header.sequenceNumber = startingSequenceNumber++;

    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0;
    mPRtpPackets[1]->header.timestamp = MAX_RTP_TIMESTAMP - 500;
    mPRtpPackets[1]->header.sequenceNumber = startingSequenceNumber++;

    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 0;
    mPRtpPackets[2]->header.timestamp = MAX_RTP_TIMESTAMP - 500;
    mPRtpPackets[2]->header.sequenceNumber = startingSequenceNumber++;
    missingSequenceNumber = startingSequenceNumber++;

    // Expected to get frame "1234"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(4);
    mPExpectedFrameArr[0][0] = 1;
    mPExpectedFrameArr[0][1] = 2;
    mPExpectedFrameArr[0][2] = 3;
    mPExpectedFrameArr[0][3] = 4;
    mExpectedFrameSizeArr[0] = 4;

    // Second frame "2"
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 2;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = MAX_RTP_TIMESTAMP - 100;
    mPRtpPackets[3]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "2"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[1][0] = 2;
    mExpectedFrameSizeArr[1] = 1;

    // Third frame "3"
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 3;
    mPRtpPackets[4]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[4]->header.timestamp = 300;
    mPRtpPackets[4]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "3" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[2][0] = 3;
    mExpectedFrameSizeArr[2] = 1;

    // Third frame "4"
    mPRtpPackets[5]->payloadLength = 1;
    mPRtpPackets[5]->payload = (PBYTE) MEMALLOC(mPRtpPackets[5]->payloadLength + 1);
    mPRtpPackets[5]->payload[0] = 4;
    mPRtpPackets[5]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[5]->header.timestamp = 600;
    mPRtpPackets[5]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "4" at close
    mPExpectedFrameArr[3] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[3][0] = 4;
    mExpectedFrameSizeArr[3] = 1;

    mPRtpPackets[6]->payloadLength = 1;
    mPRtpPackets[6]->payload = (PBYTE) MEMALLOC(mPRtpPackets[6]->payloadLength + 1);
    mPRtpPackets[6]->payload[0] = 4;
    mPRtpPackets[6]->payload[1] = 0; // First packet of a frame
    mPRtpPackets[6]->header.timestamp = MAX_RTP_TIMESTAMP - 500;
    mPRtpPackets[6]->header.sequenceNumber = missingSequenceNumber;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4:
            case 5:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 6:
                EXPECT_EQ(3, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, timestampUnderflowTest)
{
    UINT32 i;
    UINT32 pktCount = 8;
    UINT32 startingSequenceNumber = 0;
    UINT32 missingSequenceNumber = 0;
    UINT32 firstSequenceNumber = 0;
    srand(time(0));
    startingSequenceNumber = rand()%UINT16_MAX;
    firstSequenceNumber = startingSequenceNumber - 1;

    initializeJitterBuffer(5, 0, pktCount);

    // Second frame "1234" at timestamp 0 -- first frame comes later
    // The "4" will come late
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 0;
    mPRtpPackets[0]->header.sequenceNumber = startingSequenceNumber++;

    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0;
    mPRtpPackets[1]->header.timestamp = 0;
    mPRtpPackets[1]->header.sequenceNumber = startingSequenceNumber++;

    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 0;
    mPRtpPackets[2]->header.timestamp = 0;
    mPRtpPackets[2]->header.sequenceNumber = startingSequenceNumber++;

    //sequence number of 4th packet of this frame
    missingSequenceNumber = startingSequenceNumber++;

    // Expected to get frame "1234"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(4);
    mPExpectedFrameArr[1][0] = 1;
    mPExpectedFrameArr[1][1] = 2;
    mPExpectedFrameArr[1][2] = 3;
    mPExpectedFrameArr[1][3] = 4;
    mExpectedFrameSizeArr[1] = 4;

    // Third frame "2" at timestamp 300
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 2;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = 300;
    mPRtpPackets[3]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "2"
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[2][0] = 2;
    mExpectedFrameSizeArr[2] = 1;

    // Fourth frame "3" at timestamp 600
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 3;
    mPRtpPackets[4]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[4]->header.timestamp = 600;
    mPRtpPackets[4]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "3" at close
    mPExpectedFrameArr[3] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[3][0] = 3;
    mExpectedFrameSizeArr[3] = 1;

    // Fifth frame "4" at timestamp 400 - rtp packet #1
    mPRtpPackets[5]->payloadLength = 1;
    mPRtpPackets[5]->payload = (PBYTE) MEMALLOC(mPRtpPackets[5]->payloadLength + 1);
    mPRtpPackets[5]->payload[0] = 4;
    mPRtpPackets[5]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[5]->header.timestamp = 900;
    mPRtpPackets[5]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "4" at close
    mPExpectedFrameArr[4] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[4][0] = 4;
    mExpectedFrameSizeArr[4] = 1;

    // Actual first frame, underflow timestamp
    mPRtpPackets[6]->payloadLength = 1;
    mPRtpPackets[6]->payload = (PBYTE) MEMALLOC(mPRtpPackets[6]->payloadLength + 1);
    mPRtpPackets[6]->payload[0] = 4;
    mPRtpPackets[6]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[6]->header.timestamp = MAX_RTP_TIMESTAMP - 300;
    mPRtpPackets[6]->header.sequenceNumber = firstSequenceNumber;

    // Expected to get frame "4" at close
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 4;
    mExpectedFrameSizeArr[0] = 1;

    // Missing 4th packet in 2nd frame
    mPRtpPackets[7]->payloadLength = 1;
    mPRtpPackets[7]->payload = (PBYTE) MEMALLOC(mPRtpPackets[7]->payloadLength + 1);
    mPRtpPackets[7]->payload[0] = 4;
    mPRtpPackets[7]->payload[1] = 0; 
    mPRtpPackets[7]->header.timestamp = 0;
    mPRtpPackets[7]->header.sequenceNumber = missingSequenceNumber;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4:
            case 5:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 6:
                EXPECT_EQ(1, mReadyFrameIndex);
                break;
            case 7:
                EXPECT_EQ(4, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, SequenceNumberOverflowTest)
{
    UINT32 i;
    UINT32 pktCount = 7;
    initializeJitterBuffer(4, 0, pktCount);

    // First frame "1" at timestamp 100 - rtp packet #65534
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = 100;
    mPRtpPackets[0]->header.sequenceNumber = 65534;

    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0;
    mPRtpPackets[1]->header.timestamp = 100;
    mPRtpPackets[1]->header.sequenceNumber = 65535;

    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 0;
    mPRtpPackets[2]->header.timestamp = 100;
    mPRtpPackets[2]->header.sequenceNumber = 0;

    // Expected to get frame "1234"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(4);
    mPExpectedFrameArr[0][0] = 1;
    mPExpectedFrameArr[0][1] = 2;
    mPExpectedFrameArr[0][2] = 3;
    mPExpectedFrameArr[0][3] = 4;
    mExpectedFrameSizeArr[0] = 4;

    // Second frame "2" at timestamp 200 - rtp packet #65535
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 2;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = 200;
    mPRtpPackets[3]->header.sequenceNumber = 2;

    // Expected to get frame "2"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[1][0] = 2;
    mExpectedFrameSizeArr[1] = 1;

    // Third frame "3" at timestamp 300 - rtp packet #0
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 3;
    mPRtpPackets[4]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[4]->header.timestamp = 300;
    mPRtpPackets[4]->header.sequenceNumber = 3;

    // Expected to get frame "3" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[2][0] = 3;
    mExpectedFrameSizeArr[2] = 1;

    // Third frame "4" at timestamp 400 - rtp packet #1
    mPRtpPackets[5]->payloadLength = 1;
    mPRtpPackets[5]->payload = (PBYTE) MEMALLOC(mPRtpPackets[5]->payloadLength + 1);
    mPRtpPackets[5]->payload[0] = 4;
    mPRtpPackets[5]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[5]->header.timestamp = 400;
    mPRtpPackets[5]->header.sequenceNumber = 4;

    // Expected to get frame "4" at close
    mPExpectedFrameArr[3] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[3][0] = 4;
    mExpectedFrameSizeArr[3] = 1;

    mPRtpPackets[6]->payloadLength = 1;
    mPRtpPackets[6]->payload = (PBYTE) MEMALLOC(mPRtpPackets[6]->payloadLength + 1);
    mPRtpPackets[6]->payload[0] = 4;
    mPRtpPackets[6]->payload[1] = 0; // First packet of a frame
    mPRtpPackets[6]->header.timestamp = 100;
    mPRtpPackets[6]->header.sequenceNumber = 1;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4:
            case 5:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 6:
                EXPECT_EQ(3, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, SequenceNumberUnderflowTest)
{
    UINT32 i;
    UINT32 pktCount = 8;
    UINT32 startingSequenceNumber = 0;
    UINT32 missingSequenceNumber = 0;
    UINT32 firstSequenceNumber = MAX_RTP_SEQUENCE_NUM-2;

    srand(time(0));
    UINT32 startingTimestamp = rand()%UINT32_MAX;

    initializeJitterBuffer(5, 0, pktCount);

    // Fourth frame "1234", first frame comes later
    // The "4" will come late
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = startingTimestamp + 300;
    mPRtpPackets[0]->header.sequenceNumber = startingSequenceNumber++;

    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0;
    mPRtpPackets[1]->header.timestamp = startingTimestamp + 300;
    mPRtpPackets[1]->header.sequenceNumber = startingSequenceNumber++;

    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 0;
    mPRtpPackets[2]->header.timestamp = startingTimestamp + 300;
    mPRtpPackets[2]->header.sequenceNumber = startingSequenceNumber++;

    //sequence number of 4th packet of this frame
    missingSequenceNumber = startingSequenceNumber++;

    // Expected to get frame "1234"
    mPExpectedFrameArr[3] = (PBYTE) MEMALLOC(4);
    mPExpectedFrameArr[3][0] = 1;
    mPExpectedFrameArr[3][1] = 2;
    mPExpectedFrameArr[3][2] = 3;
    mPExpectedFrameArr[3][3] = 4;
    mExpectedFrameSizeArr[3] = 4;

    // First frame "2" at timestamp 300
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 2;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = startingTimestamp;
    mPRtpPackets[3]->header.sequenceNumber = firstSequenceNumber++;

    // Expected to get frame "2"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[0][0] = 2;
    mExpectedFrameSizeArr[0] = 1;

    // Second frame "3" at timestamp 600
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 3;
    mPRtpPackets[4]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[4]->header.timestamp = startingTimestamp+100;
    mPRtpPackets[4]->header.sequenceNumber = firstSequenceNumber++;

    // Expected to get frame "3" at close
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[1][0] = 3;
    mExpectedFrameSizeArr[1] = 1;

    // Third frame "4" 
    mPRtpPackets[5]->payloadLength = 1;
    mPRtpPackets[5]->payload = (PBYTE) MEMALLOC(mPRtpPackets[5]->payloadLength + 1);
    mPRtpPackets[5]->payload[0] = 4;
    mPRtpPackets[5]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[5]->header.timestamp = startingTimestamp+200;
    mPRtpPackets[5]->header.sequenceNumber = firstSequenceNumber++;

    // Expected to get frame "4" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[2][0] = 4;
    mExpectedFrameSizeArr[2] = 1;

    // Fifth frame
    mPRtpPackets[6]->payloadLength = 1;
    mPRtpPackets[6]->payload = (PBYTE) MEMALLOC(mPRtpPackets[6]->payloadLength + 1);
    mPRtpPackets[6]->payload[0] = 4;
    mPRtpPackets[6]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[6]->header.timestamp = startingTimestamp+400;
    mPRtpPackets[6]->header.sequenceNumber = startingSequenceNumber++;

    // Expected to get frame "4" at close
    mPExpectedFrameArr[4] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[4][0] = 4;
    mExpectedFrameSizeArr[4] = 1;

    // Missing 4th packet in 4th frame
    mPRtpPackets[7]->payloadLength = 1;
    mPRtpPackets[7]->payload = (PBYTE) MEMALLOC(mPRtpPackets[7]->payloadLength + 1);
    mPRtpPackets[7]->payload[0] = 4;
    mPRtpPackets[7]->payload[1] = 0; 
    mPRtpPackets[7]->header.timestamp = startingTimestamp+300;
    mPRtpPackets[7]->header.sequenceNumber = missingSequenceNumber;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
            case 2:
            case 3:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 4:
                EXPECT_EQ(1, mReadyFrameIndex);
                break;
            case 5:
            case 6:
                EXPECT_EQ(3, mReadyFrameIndex);
                break;
            case 7:
                EXPECT_EQ(4, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

TEST_F(JitterBufferFunctionalityTest, DoubleOverflowTest)
{
    UINT32 i;
    UINT32 pktCount = 7;
    initializeJitterBuffer(4, 0, pktCount);

    // First frame "1" at timestamp 100 - rtp packet #65534
    mPRtpPackets[0]->payloadLength = 1;
    mPRtpPackets[0]->payload = (PBYTE) MEMALLOC(mPRtpPackets[0]->payloadLength + 1);
    mPRtpPackets[0]->payload[0] = 1;
    mPRtpPackets[0]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[0]->header.timestamp = MAX_RTP_TIMESTAMP - 500;
    mPRtpPackets[0]->header.sequenceNumber = 65534;

    mPRtpPackets[1]->payloadLength = 1;
    mPRtpPackets[1]->payload = (PBYTE) MEMALLOC(mPRtpPackets[1]->payloadLength + 1);
    mPRtpPackets[1]->payload[0] = 2;
    mPRtpPackets[1]->payload[1] = 0;
    mPRtpPackets[1]->header.timestamp = MAX_RTP_TIMESTAMP - 500;
    mPRtpPackets[1]->header.sequenceNumber = 65535;

    mPRtpPackets[2]->payloadLength = 1;
    mPRtpPackets[2]->payload = (PBYTE) MEMALLOC(mPRtpPackets[2]->payloadLength + 1);
    mPRtpPackets[2]->payload[0] = 3;
    mPRtpPackets[2]->payload[1] = 0;
    mPRtpPackets[2]->header.timestamp = MAX_RTP_TIMESTAMP - 500;
    mPRtpPackets[2]->header.sequenceNumber = 0;

    // Expected to get frame "1234"
    mPExpectedFrameArr[0] = (PBYTE) MEMALLOC(4);
    mPExpectedFrameArr[0][0] = 1;
    mPExpectedFrameArr[0][1] = 2;
    mPExpectedFrameArr[0][2] = 3;
    mPExpectedFrameArr[0][3] = 4;
    mExpectedFrameSizeArr[0] = 4;

    // Second frame "2" at timestamp 200 - rtp packet #65535
    mPRtpPackets[3]->payloadLength = 1;
    mPRtpPackets[3]->payload = (PBYTE) MEMALLOC(mPRtpPackets[3]->payloadLength + 1);
    mPRtpPackets[3]->payload[0] = 2;
    mPRtpPackets[3]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[3]->header.timestamp = MAX_RTP_TIMESTAMP - 100;
    mPRtpPackets[3]->header.sequenceNumber = 2;

    // Expected to get frame "2"
    mPExpectedFrameArr[1] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[1][0] = 2;
    mExpectedFrameSizeArr[1] = 1;

    // Third frame "3" at timestamp 300 - rtp packet #0
    mPRtpPackets[4]->payloadLength = 1;
    mPRtpPackets[4]->payload = (PBYTE) MEMALLOC(mPRtpPackets[4]->payloadLength + 1);
    mPRtpPackets[4]->payload[0] = 3;
    mPRtpPackets[4]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[4]->header.timestamp = 300;
    mPRtpPackets[4]->header.sequenceNumber = 3;

    // Expected to get frame "3" at close
    mPExpectedFrameArr[2] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[2][0] = 3;
    mExpectedFrameSizeArr[2] = 1;

    // Third frame "4" at timestamp 400 - rtp packet #1
    mPRtpPackets[5]->payloadLength = 1;
    mPRtpPackets[5]->payload = (PBYTE) MEMALLOC(mPRtpPackets[5]->payloadLength + 1);
    mPRtpPackets[5]->payload[0] = 4;
    mPRtpPackets[5]->payload[1] = 1; // First packet of a frame
    mPRtpPackets[5]->header.timestamp = 600;
    mPRtpPackets[5]->header.sequenceNumber = 4;

    // Expected to get frame "4" at close
    mPExpectedFrameArr[3] = (PBYTE) MEMALLOC(1);
    mPExpectedFrameArr[3][0] = 4;
    mExpectedFrameSizeArr[3] = 1;

    mPRtpPackets[6]->payloadLength = 1;
    mPRtpPackets[6]->payload = (PBYTE) MEMALLOC(mPRtpPackets[6]->payloadLength + 1);
    mPRtpPackets[6]->payload[0] = 4;
    mPRtpPackets[6]->payload[1] = 0; // First packet of a frame
    mPRtpPackets[6]->header.timestamp = MAX_RTP_TIMESTAMP - 500;
    mPRtpPackets[6]->header.sequenceNumber = 1;

    setPayloadToFree();

    for (i = 0; i < pktCount; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
        switch (i) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4:
            case 5:
                EXPECT_EQ(0, mReadyFrameIndex);
                break;
            case 6:
                EXPECT_EQ(3, mReadyFrameIndex);
                break;
            default:
                ASSERT_TRUE(FALSE);
        }
        EXPECT_EQ(0, mDroppedFrameIndex);
    }

    clearJitterBufferForTest();
}

#if 0
//TODO complete this test
TEST_F(JitterBufferFunctionalityTest, LongRunningWithDroppedPacketsTest)
{
    UINT32 timeStep = 100;
    UINT16 startingSequenceNumber = 0;
    UINT32 startingTimestamp = 0;
    UINT32 totalPackets = 0;
    UINT32 droppedPackets = 0;
    UINT32 rangeForNextDrop = 0;
    UINT32 nextDrop = 0;
    UINT32 dropSection = 0;
    UINT32 packetCount = 0;
    UINT32 frameCount = 0;
    UINT32 readyFrameCount = 0;
    UINT32 droppedFrameCount = 0;
    UINT32 currentDroppedPacket = 0;
    BOOL dropped = FALSE;
    std::vector<UINT32> dropNextPacket;
    std::vector<UINT32> packetsPerFrame;
    std::vector<UINT32> packetsOfFrameToDrop;
  
    srand(time(0));

    //between 1-3 UINT16 cycles
    totalPackets = rand()%(UINT16_MAX*2) + UINT16_MAX;
    //100-200 dropped OR very late packets
    droppedPackets = rand()%(100) + 100;
    startingSequenceNumber = rand()%UINT16_MAX;
    startingTimestamp = rand()%UINT32_MAX;

    dropSection = totalPackets/droppedPackets;
    rangeForNextDrop = dropSection;
    for(auto i = 0; i < droppedPackets; i++) {
        nextDrop = rand()%rangeForNextDrop;
        rangeForNextDrop += std::abs(dropSection-nextDrop);
        if(i == 0) {
            dropNextPacket.push_back(nextDrop);
        }
        else {
            dropNextPacket.push_back(dropNextPacket.back() + nextDrop);
        }
    }

    while(packetCount < totalPackets) {
        if((totalPackets - packetCount) <= 30) {
            packetsPerFrame.push_back(totalPackets-packetCount);
        }
        else {
            packetsPerFrame.push_back(rand()%29 + 2);
        }
        packetCount += packetsPerFrame.back();
        frameCount++;
        while(packetCount > dropNextPacket[currentDroppedPacket]) {
            dropped = TRUE;
            currentDroppedPacket++;
        }
        if(dropped) {
            droppedFrameCount++;
        }
        else {
            readyFrameCount++;
        }
        dropped = FALSE;
    }

    initializeJitterBuffer(readyFrameCount, droppedFrameCount, totalPackets);

    dropped = FALSE;
    packetCount = 0;
    droppedFrameCount = 0;
    currentDroppedPacket = 0;

    for(auto frame = 0; frame < frameCount; frame++) {
        //is frame missing a packet
        while((packetsPerFrame[frame] + packetCount ) > dropNextPacket[currentDroppedPacket]){
            dropped = TRUE;
            packetsOfFrameToDrop.push_back(dropNextPacket[currentDroppedPacket] - packetCount);
            currentDroppedPacket++;
        }
        if(dropped) {
            droppedFrameCount++;
        }
        else {
            mPExpectedFrameArr[frame-droppedFrameCount] = (PBYTE) MEMALLOC(packetsPerFrame[frame]);
            mExpectedFrameSizeArr[frame-droppedFrameCount] = packetsPerFrame[frame];
        }
        for(auto packet = 0; packet < packetsPerFrame[frame]; packet++) {
            if(!dropped) {
                mPExpectedFrameArr[frame-droppedFrameCount][packet] = packet;
            }

            mPRtpPackets[packetCount]->payloadLength = 1;
            mPRtpPackets[packetCount]->payload = (PBYTE) MEMALLOC(mPRtpPackets[packetCount]->payloadLength + 1);
            mPRtpPackets[packetCount]->payload[0] = packet;
            if(packet == 0) {
                mPRtpPackets[packetCount]->payload[1] = 1; // First packet of a frame
            }
            else {
                mPRtpPackets[packetCount]->payload[1] = 0;
            }
            mPRtpPackets[packetCount]->header.timestamp = startingTimestamp;
            mPRtpPackets[packetCount]->header.sequenceNumber = startingSequenceNumber++;

            packetCount++;
        }
        if(dropped) {
            mExpectedDroppedFrameTimestampArr[droppedFrameCount-1] = startingTimestamp;
        }
        startingTimestamp += timeStep;

    }

    setPayloadToFree();

    for(auto i = 0; i < totalPackets; i++) {
        EXPECT_EQ(STATUS_SUCCESS, jitterBufferPush(mJitterBuffer, mPRtpPackets[i], nullptr));
    }
    clearJitterBufferForTest();
}
#endif

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
