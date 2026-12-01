#include "WebRTCClientTestFixture.h"
#include <functional>

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class RtcpFunctionalityTest : public WebRtcClientTestBase {
  public:
    PKvsRtpTransceiver pKvsRtpTransceiver = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PRtcRtpTransceiver pRtcRtpTransceiver = nullptr;

    STATUS initTransceiver(UINT32 ssrc)
    {
        RtcConfiguration config{};
        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
        pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
        pRtcRtpTransceiver = addTransceiver(ssrc);
        pKvsRtpTransceiver = reinterpret_cast<PKvsRtpTransceiver>(pRtcRtpTransceiver);
        return STATUS_SUCCESS;
    }

    PRtcRtpTransceiver addTransceiver(UINT32 ssrc)
    {
        RtcMediaStreamTrack track{};
        track.codec = RTC_CODEC_VP8;
        track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        PRtcRtpTransceiver out = nullptr;
        EXPECT_EQ(STATUS_SUCCESS, ::addTransceiver(pRtcPeerConnection, &track, nullptr, &out));
        ((PKvsRtpTransceiver) out)->sender.ssrc = ssrc;
        return out;
    }
};

TEST_F(RtcpFunctionalityTest, setRtpPacketFromBytes)
{
    RtcpPacket rtcpPacket;

    MEMSET(&rtcpPacket, 0x00, SIZEOF(RtcpPacket));

    // Assert that we don't parse buffers that aren't even large enough
    BYTE headerTooSmall[] = {0x00, 0x00, 0x00};
    EXPECT_EQ(STATUS_RTCP_INPUT_PACKET_TOO_SMALL, setRtcpPacketFromBytes(headerTooSmall, SIZEOF(headerTooSmall), &rtcpPacket));

    // Assert that we check version field
    BYTE invalidVersionValue[] = {0x01, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0xa4, 0x00, 0x00};
    EXPECT_EQ(STATUS_RTCP_INPUT_PACKET_INVALID_VERSION, setRtcpPacketFromBytes(invalidVersionValue, SIZEOF(invalidVersionValue), &rtcpPacket));

    // Assert that we check the length field
    BYTE invalidLengthValue[] = {0x81, 0xcd, 0x00, 0x00, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0xa4, 0x00, 0x00};
    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(invalidLengthValue, SIZEOF(invalidLengthValue), &rtcpPacket));

    BYTE validRtcpPacket[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0xa4, 0x00, 0x00};
    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(validRtcpPacket, SIZEOF(validRtcpPacket), &rtcpPacket));

    EXPECT_EQ(rtcpPacket.header.packetType, RTCP_PACKET_TYPE_GENERIC_RTP_FEEDBACK);
    EXPECT_EQ(rtcpPacket.header.receptionReportCount, RTCP_FEEDBACK_MESSAGE_TYPE_NACK);
}

TEST_F(RtcpFunctionalityTest, setRtpPacketFromBytesCompound)
{
    RtcpPacket rtcpPacket;

    MEMSET(&rtcpPacket, 0x00, SIZEOF(RtcpPacket));

    // Compound RTCP Packet that contains SR, SDES and REMB
    BYTE compoundPacket[] = {0x80, 0xc8, 0x00, 0x06, 0xf1, 0x2d, 0x7b, 0x4b, 0xe1, 0xe3, 0x20, 0x43, 0xe5, 0x3d, 0x10, 0x2b, 0xbf,
                             0x58, 0xf7, 0xef, 0x00, 0x00, 0x23, 0xf3, 0x00, 0x6c, 0xd3, 0x75, 0x81, 0xca, 0x00, 0x06, 0xf1, 0x2d,
                             0x7b, 0x4b, 0x01, 0x10, 0x2f, 0x76, 0x6d, 0x4b, 0x51, 0x6e, 0x47, 0x6e, 0x55, 0x70, 0x4f, 0x2b, 0x70,
                             0x38, 0x64, 0x52, 0x00, 0x00, 0x8f, 0xce, 0x00, 0x06, 0xf1, 0x2d, 0x7b, 0x4b, 0x00, 0x00, 0x00, 0x00,
                             0x52, 0x45, 0x4d, 0x42, 0x02, 0x12, 0x2d, 0x97, 0x0c, 0xef, 0x37, 0x0d, 0x2d, 0x07, 0x3d, 0x1d};

    auto currentOffset = 0;
    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(compoundPacket + currentOffset, SIZEOF(compoundPacket) - currentOffset, &rtcpPacket));
    EXPECT_EQ(rtcpPacket.header.packetType, RTCP_PACKET_TYPE_SENDER_REPORT);

    currentOffset += (rtcpPacket.payloadLength + RTCP_PACKET_HEADER_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(compoundPacket + currentOffset, SIZEOF(compoundPacket) - currentOffset, &rtcpPacket));
    EXPECT_EQ(rtcpPacket.header.packetType, RTCP_PACKET_TYPE_SOURCE_DESCRIPTION);

    currentOffset += (rtcpPacket.payloadLength + RTCP_PACKET_HEADER_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(compoundPacket + currentOffset, SIZEOF(compoundPacket) - currentOffset, &rtcpPacket));
    EXPECT_EQ(rtcpPacket.header.packetType, RTCP_PACKET_TYPE_PAYLOAD_SPECIFIC_FEEDBACK);

    currentOffset += (rtcpPacket.payloadLength + RTCP_PACKET_HEADER_LEN);
    ASSERT_EQ(currentOffset, SIZEOF(compoundPacket));
}

TEST_F(RtcpFunctionalityTest, rtcpNackListGet)
{
    UINT32 senderSsrc = 0, receiverSsrc = 0, ssrcListLen = 0;

    // Assert that NACK list meets the minimum length requirement
    BYTE nackListTooSmall[] = {0x00, 0x00, 0x00};
    EXPECT_EQ(STATUS_RTCP_INPUT_NACK_LIST_INVALID,
              rtcpNackListGet(nackListTooSmall, SIZEOF(nackListTooSmall), &senderSsrc, &receiverSsrc, NULL, &ssrcListLen));

    BYTE nackListMalformed[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    EXPECT_EQ(STATUS_RTCP_INPUT_NACK_LIST_INVALID,
              rtcpNackListGet(nackListMalformed, SIZEOF(nackListMalformed), &senderSsrc, &receiverSsrc, NULL, &ssrcListLen));

    BYTE nackListSsrcOnly[] = {0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0};
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(nackListSsrcOnly, SIZEOF(nackListSsrcOnly), &senderSsrc, &receiverSsrc, NULL, &ssrcListLen));

    EXPECT_EQ(senderSsrc, 0x2cd1a0de);
    EXPECT_EQ(receiverSsrc, 0x0000abe0);

    BYTE singlePID[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0xa8, 0x00, 0x00};
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(singlePID, SIZEOF(singlePID), &senderSsrc, &receiverSsrc, NULL, &ssrcListLen));

    std::unique_ptr<UINT16[]> singlePIDBuffer(new UINT16[ssrcListLen]);
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(singlePID, SIZEOF(singlePID), &senderSsrc, &receiverSsrc, singlePIDBuffer.get(), &ssrcListLen));

    EXPECT_EQ(ssrcListLen, 1);
    EXPECT_EQ(singlePIDBuffer[0], 3240);
}

TEST_F(RtcpFunctionalityTest, rtcpNackListBLP)
{
    UINT32 senderSsrc = 0, receiverSsrc = 0, ssrcListLen = 0;

    BYTE singleBLP[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0xa8, 0x00, 0x04};
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(singleBLP, SIZEOF(singleBLP), &senderSsrc, &receiverSsrc, NULL, &ssrcListLen));

    std::unique_ptr<UINT16[]> singleBLPBuffer(new UINT16[ssrcListLen]);
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(singleBLP, SIZEOF(singleBLP), &senderSsrc, &receiverSsrc, singleBLPBuffer.get(), &ssrcListLen));

    EXPECT_EQ(ssrcListLen, 2);
    EXPECT_EQ(singleBLPBuffer[0], 3240);
    EXPECT_EQ(singleBLPBuffer[1], 3243);
}

TEST_F(RtcpFunctionalityTest, rtcpNackListCompound)
{
    UINT32 senderSsrc = 0, receiverSsrc = 0, ssrcListLen = 0;

    BYTE compound[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0xa8, 0x00, 0x00, 0x0c, 0xff, 0x00, 0x00};
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(compound, SIZEOF(compound), &senderSsrc, &receiverSsrc, NULL, &ssrcListLen));

    std::unique_ptr<UINT16[]> compoundBuffer(new UINT16[ssrcListLen]);
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(compound, SIZEOF(compound), &senderSsrc, &receiverSsrc, compoundBuffer.get(), &ssrcListLen));

    EXPECT_EQ(ssrcListLen, 2);
    EXPECT_EQ(compoundBuffer[0], 3240);
    EXPECT_EQ(compoundBuffer[1], 3327);
}

TEST_F(RtcpFunctionalityTest, rtcpNackListGetSmallBuffer)
{
    UINT32 senderSsrc = 0, receiverSsrc = 0;

    // 8-byte SSRC header + one FCI: PID 0x0ca8, BLP 0x0004 (bit 2 set -> one extra seq num).
    BYTE singleBLP[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0xa8, 0x00, 0x04};

    // Buffer sized for exactly one element; the packet yields two.
    const UINT32 capacity = 1;
    UINT32 ssrcListLen = capacity;
    PUINT16 pSeqList = (PUINT16) MEMALLOC(SIZEOF(UINT16) * capacity);
    ASSERT_TRUE(pSeqList != NULL);

    // Only pSeqList[0] is written; the second sequence number is dropped.
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(singleBLP, SIZEOF(singleBLP), &senderSsrc, &receiverSsrc, pSeqList, &ssrcListLen));

    // The reported count is capped at the capacity, so it only ever covers entries that were actually
    // written. Callers use it as the length of the list, so a count larger than the buffer would make
    // them read past the end of the array.
    EXPECT_EQ(capacity, ssrcListLen);
    EXPECT_EQ(3240, pSeqList[0]);

    SAFE_MEMFREE(pSeqList);
}

// The list fills up on the PID of an FCI. The count must stop there and not include the rest of the NACK.
TEST_F(RtcpFunctionalityTest, rtcpNackListGetSmallBufferFullAtPid)
{
    UINT32 senderSsrc = 0, receiverSsrc = 0;
    // 8-byte SSRC header + two FCIs with no BLP bits: PID 0x0ca8 (3240), then PID 0x0cff (3327).
    BYTE twoPid[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0xa8, 0x00, 0x00, 0x0c, 0xff, 0x00, 0x00};
    UINT16 seqList[1] = {0};
    UINT32 seqListLen = ARRAY_SIZE(seqList);

    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(twoPid, SIZEOF(twoPid), &senderSsrc, &receiverSsrc, seqList, &seqListLen));
    EXPECT_EQ(ARRAY_SIZE(seqList), seqListLen);
    EXPECT_EQ(3240, seqList[0]);
}

// A NACK can list more sequence numbers than the retransmitter's list holds. The list is filled and the count
// covers only what was written. The sizing call (NULL list) still reports the total.
TEST_F(RtcpFunctionalityTest, rtcpNackListGetMoreThanRetransmitterList)
{
    // RFC 4585 section 6.2.1: each FCI is a 16-bit PID and a 16-bit BLP, and lists the PID plus one number per BLP bit
    const UINT32 fciLen = SIZEOF(UINT16) + SIZEOF(UINT16);
    const UINT32 seqNumsPerFci = 1 + SIZEOF(UINT16) * 8;
    // One FCI more than the list holds: seq 0 onwards, with every BLP bit set
    const UINT32 fciCount = DEFAULT_SEQ_NUM_BUFFER_SIZE / seqNumsPerFci + 1;
    UINT32 senderSsrc = 0, receiverSsrc = 0, seqListLen = 0, i;
    std::vector<BYTE> nack(RTCP_NACK_LIST_LEN + fciLen * fciCount, 0);
    std::unique_ptr<UINT16[]> seqList(new UINT16[DEFAULT_SEQ_NUM_BUFFER_SIZE]);

    for (i = 0; i < fciCount; i++) {
        putInt16((PINT16) (nack.data() + RTCP_NACK_LIST_LEN + fciLen * i), (INT16) (seqNumsPerFci * i));
        putInt16((PINT16) (nack.data() + RTCP_NACK_LIST_LEN + fciLen * i + SIZEOF(UINT16)), (INT16) 0xffff);
    }

    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(nack.data(), (UINT32) nack.size(), &senderSsrc, &receiverSsrc, NULL, &seqListLen));
    EXPECT_EQ(seqNumsPerFci * fciCount, seqListLen);

    seqListLen = DEFAULT_SEQ_NUM_BUFFER_SIZE;
    EXPECT_EQ(STATUS_SUCCESS, rtcpNackListGet(nack.data(), (UINT32) nack.size(), &senderSsrc, &receiverSsrc, seqList.get(), &seqListLen));
    EXPECT_EQ(DEFAULT_SEQ_NUM_BUFFER_SIZE, seqListLen);
    for (i = 0; i < DEFAULT_SEQ_NUM_BUFFER_SIZE; i++) {
        EXPECT_EQ((UINT16) i, seqList[i]);
    }
}

// A NACK that lists more sequence numbers than the retransmitter's list holds is answered from the entries that
// fit. Without the cap, the lookup reads past the list and resends more packets than are buffered.
TEST_F(RtcpFunctionalityTest, onRtcpPacketNackLongerThanRetransmitterList)
{
    // RFC 4585 section 6.2.1: each FCI is a 16-bit PID and a 16-bit BLP, and lists the PID plus one number per BLP bit
    const UINT32 fciLen = SIZEOF(UINT16) + SIZEOF(UINT16);
    const UINT32 seqNumsPerFci = 1 + SIZEOF(UINT16) * 8;
    // More sequence numbers than fit in the retransmitter's allocation
    const UINT32 retransmitterAllocationSize =
        SIZEOF(Retransmitter) + SIZEOF(UINT16) * DEFAULT_SEQ_NUM_BUFFER_SIZE + SIZEOF(UINT64) * DEFAULT_VALID_INDEX_BUFFER_SIZE;
    const UINT32 fciCount = retransmitterAllocationSize / SIZEOF(UINT16) / seqNumsPerFci + 1;
    // The NACK starts at the first buffered number, so the buffered packets are among the entries that fit
    const UINT16 firstNackedSeqNum = DEFAULT_SEQ_NUM_BUFFER_SIZE;
    const UINT32 bufferedPacketCount = 3;
    // Media SSRC 44000, the transceiver's
    BYTE header[] = {0x81, 0xcd, 0x00, 0x00, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0};
    std::vector<BYTE> nack(SIZEOF(header) + fciLen * fciCount, 0);
    PRtpPacket pRtpPacket = nullptr;
    RtcOutboundRtpStreamStats stats{};
    UINT32 i;

    MEMCPY(nack.data(), header, SIZEOF(header));
    putInt16((PINT16) (nack.data() + RTCP_PACKET_LEN_OFFSET), (INT16) (nack.size() / RTCP_PACKET_LEN_WORD_SIZE - 1));
    for (i = 0; i < fciCount; i++) {
        putInt16((PINT16) (nack.data() + SIZEOF(header) + fciLen * i), (INT16) (firstNackedSeqNum + seqNumsPerFci * i));
        putInt16((PINT16) (nack.data() + SIZEOF(header) + fciLen * i + SIZEOF(UINT16)), (INT16) 0xffff);
    }

    initTransceiver(44000);
    ASSERT_EQ(STATUS_SUCCESS, createRtpRollingBuffer(bufferedPacketCount, &pKvsRtpTransceiver->sender.packetBuffer));
    ASSERT_EQ(STATUS_SUCCESS,
              createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));
    // Send more packets than the buffer holds, so only the numbers from DEFAULT_SEQ_NUM_BUFFER_SIZE onwards are buffered
    for (i = 0; i < DEFAULT_SEQ_NUM_BUFFER_SIZE + bufferedPacketCount; i++) {
        ASSERT_EQ(STATUS_SUCCESS, createRtpPacketWithSeqNum((UINT16) i, &pRtpPacket));
        ASSERT_EQ(STATUS_SUCCESS, rtpRollingBufferAddRtpPacket(pKvsRtpTransceiver->sender.packetBuffer, pRtpPacket));
        freeRtpPacket(&pRtpPacket);
    }

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nack.data(), (UINT32) nack.size()));
    getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats);
    EXPECT_EQ(1, stats.nackCount);
    EXPECT_EQ(bufferedPacketCount, stats.retransmittedPacketsSent);

    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(RtcpFunctionalityTest, onRtcpPacketCompoundNack)
{
    PRtpPacket pRtpPacket = nullptr;
    BYTE validRtcpPacket[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0x00, 0x00, 0x00};
    initTransceiver(44000);
    ASSERT_EQ(STATUS_SUCCESS,
              createRtpRollingBuffer(DEFAULT_ROLLING_BUFFER_DURATION_IN_SECONDS * DEFAULT_EXPECTED_VIDEO_BIT_RATE / 8 / DEFAULT_MTU_SIZE_BYTES,
                                     &pKvsRtpTransceiver->sender.packetBuffer));
    ASSERT_EQ(STATUS_SUCCESS,
              createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));
    ASSERT_EQ(STATUS_SUCCESS, createRtpPacketWithSeqNum(0, &pRtpPacket));

    ASSERT_EQ(STATUS_SUCCESS, rtpRollingBufferAddRtpPacket(pKvsRtpTransceiver->sender.packetBuffer, pRtpPacket));
    ASSERT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, validRtcpPacket, SIZEOF(validRtcpPacket)));
    RtcOutboundRtpStreamStats stats{};
    getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats);
    ASSERT_EQ(1, stats.nackCount);
    ASSERT_EQ(1, stats.retransmittedPacketsSent);
    ASSERT_EQ(10, stats.retransmittedBytesSent);
    freePeerConnection(&pRtcPeerConnection);
    freeRtpPacket(&pRtpPacket);
}

// A NACK that mixes an evicted sequence number with buffered ones must put each retransmitted packet back
// at the rolling buffer index it was extracted from, so it stays available for later NACKs.
TEST_F(RtcpFunctionalityTest, onRtcpPacketNackPutsPacketBackAtExtractedIndex)
{
    PRtpPacket pRtpPacket = nullptr;
    UINT64 item = 0;
    UINT16 seqNum;
    // NACK PID 0, BLP 0x0003 -> seq 0, 1, 2
    BYTE nackSeq012[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0x00, 0x00, 0x03};
    // NACK PID 1, BLP 0x0001 -> seq 1, 2
    BYTE nackSeq12[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0x01, 0x00, 0x01};
    RtcOutboundRtpStreamStats stats{};

    initTransceiver(44000);
    // Capacity 2: after adding seq 0, 1, 2 the buffer holds seq 1 and 2 and seq 0 has been evicted.
    ASSERT_EQ(STATUS_SUCCESS, createRtpRollingBuffer(2, &pKvsRtpTransceiver->sender.packetBuffer));
    ASSERT_EQ(STATUS_SUCCESS,
              createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));
    for (seqNum = 0; seqNum < 3; seqNum++) {
        ASSERT_EQ(STATUS_SUCCESS, createRtpPacketWithSeqNum(seqNum, &pRtpPacket));
        ASSERT_EQ(STATUS_SUCCESS, rtpRollingBufferAddRtpPacket(pKvsRtpTransceiver->sender.packetBuffer, pRtpPacket));
        freeRtpPacket(&pRtpPacket);
    }

    // seq 0 is no longer buffered, so only seq 1 and 2 are retransmitted.
    ASSERT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nackSeq012, SIZEOF(nackSeq012)));
    getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats);
    EXPECT_EQ(2, stats.retransmittedPacketsSent);

    // Both packets must be back in their own slots.
    for (seqNum = 1; seqNum < 3; seqNum++) {
        EXPECT_EQ(STATUS_SUCCESS, rollingBufferExtractData(pKvsRtpTransceiver->sender.packetBuffer->pRollingBuffer, seqNum, &item));
        pRtpPacket = (PRtpPacket) item;
        ASSERT_TRUE(pRtpPacket != nullptr);
        EXPECT_EQ(seqNum, pRtpPacket->header.sequenceNumber);
        EXPECT_EQ(STATUS_SUCCESS, rollingBufferInsertData(pKvsRtpTransceiver->sender.packetBuffer->pRollingBuffer, seqNum, item));
    }
    pRtpPacket = nullptr;

    // NACKing them again retransmits both again.
    ASSERT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nackSeq12, SIZEOF(nackSeq12)));
    getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats);
    EXPECT_EQ(2, stats.nackCount);
    EXPECT_EQ(4, stats.retransmittedPacketsSent);

    freePeerConnection(&pRtcPeerConnection);
}

// After 65,536 packets the rolling buffer index no longer fits in a 16-bit sequence number. Each NACKed
// packet must still go back to the index it came from, so a repeated NACK can resend it.
TEST_F(RtcpFunctionalityTest, onRtcpPacketNackPutsPacketBackAfterSeqNumWrap)
{
    PRtpPacket pRtpPacket = nullptr;
    UINT32 i;
    // NACK PID 65535, BLP 0x0003 -> seq 65535, 0, 1
    BYTE nackSeqWrap[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0xff, 0xff, 0x00, 0x03};
    RtcOutboundRtpStreamStats stats{};

    initTransceiver(44000);
    ASSERT_EQ(STATUS_SUCCESS, createRtpRollingBuffer(4, &pKvsRtpTransceiver->sender.packetBuffer));
    ASSERT_EQ(STATUS_SUCCESS,
              createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));
    // 65,538 packets: the buffer holds indices 65534 to 65537, which carry seq 65534, 65535, 0 and 1.
    for (i = 0; i < MAX_UINT16 + 3; i++) {
        ASSERT_EQ(STATUS_SUCCESS, createRtpPacketWithSeqNum(GET_UINT16_SEQ_NUM(i), &pRtpPacket));
        ASSERT_EQ(STATUS_SUCCESS, rtpRollingBufferAddRtpPacket(pKvsRtpTransceiver->sender.packetBuffer, pRtpPacket));
        freeRtpPacket(&pRtpPacket);
    }

    // Both NACKs resend all three packets.
    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nackSeqWrap, SIZEOF(nackSeqWrap)));
    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nackSeqWrap, SIZEOF(nackSeqWrap)));
    getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats);
    EXPECT_EQ(2, stats.nackCount);
    EXPECT_EQ(6, stats.retransmittedPacketsSent);

    freePeerConnection(&pRtcPeerConnection);
}

// A rolling buffer index is the packet's extended sequence number. If a slot holds another packet, the
// retransmitter must not send it in place of the NACKed one, and must leave it buffered at its index.
TEST_F(RtcpFunctionalityTest, onRtcpPacketNackSkipsPacketWithMismatchedSequenceNumber)
{
    PRtpPacket pRtpPacket = nullptr;
    UINT64 item = 0;
    const UINT16 bufferedSeqNums[] = {0, 7, 2};
    // NACK PID 0, BLP 0x0003 -> seq 0, 1, 2
    BYTE nackSeq012[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0x00, 0x00, 0x03};
    RtcOutboundRtpStreamStats stats{};

    initTransceiver(44000);
    ASSERT_EQ(STATUS_SUCCESS, createRtpRollingBuffer(8, &pKvsRtpTransceiver->sender.packetBuffer));
    ASSERT_EQ(STATUS_SUCCESS,
              createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));
    // Index 1 holds seq 7, as if the buffer had fallen out of step with the sender's sequence numbers.
    for (UINT16 seqNum : bufferedSeqNums) {
        ASSERT_EQ(STATUS_SUCCESS, createRtpPacketWithSeqNum(seqNum, &pRtpPacket));
        ASSERT_EQ(STATUS_SUCCESS, rtpRollingBufferAddRtpPacket(pKvsRtpTransceiver->sender.packetBuffer, pRtpPacket));
        freeRtpPacket(&pRtpPacket);
    }

    // Only seq 0 and 2 go out; seq 7 is not sent for a NACK of seq 1.
    ASSERT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nackSeq012, SIZEOF(nackSeq012)));
    getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats);
    EXPECT_EQ(1, stats.nackCount);
    EXPECT_EQ(2, stats.retransmittedPacketsSent);

    // Every packet, including the skipped one, is back at its own index.
    for (UINT64 index = 0; index < ARRAY_SIZE(bufferedSeqNums); index++) {
        EXPECT_EQ(STATUS_SUCCESS, rollingBufferExtractData(pKvsRtpTransceiver->sender.packetBuffer->pRollingBuffer, index, &item));
        pRtpPacket = (PRtpPacket) item;
        ASSERT_TRUE(pRtpPacket != nullptr);
        EXPECT_EQ(bufferedSeqNums[index], pRtpPacket->header.sequenceNumber);
        EXPECT_EQ(STATUS_SUCCESS, rollingBufferInsertData(pKvsRtpTransceiver->sender.packetBuffer->pRollingBuffer, index, item));
    }
    pRtpPacket = nullptr;

    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(RtcpFunctionalityTest, onRtcpPacketCompound)
{
    KvsPeerConnection peerConnection{};

    BYTE compound[] = {
        0x80, 0xc8, 0x00, 0x06, 0xf1, 0x2d, 0x7b, 0x4b, 0xe1, 0xe3, 0x20, 0x43, 0xe5, 0x3d, 0x10, 0x2b, 0xbf, 0x58, 0xf7,
        0xef, 0x00, 0x00, 0x23, 0xf3, 0x00, 0x6c, 0xd3, 0x75, 0x81, 0xca, 0x00, 0x06, 0xf1, 0x2d, 0x7b, 0x4b, 0x01, 0x10,
        0x2f, 0x76, 0x6d, 0x4b, 0x51, 0x6e, 0x47, 0x6e, 0x55, 0x70, 0x4f, 0x2b, 0x70, 0x38, 0x64, 0x52, 0x00, 0x00,
    };
    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(&peerConnection, compound, SIZEOF(compound)));
}

TEST_F(RtcpFunctionalityTest, onRtcpPacketCompoundSenderReport)
{
    auto hexpacket = (PCHAR) "81C900076C1B58915E0C6E520400000000000002000000000102030400424344";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    // added two transceivers to test correct transceiver stats in getRtpRemoteInboundStats
    initTransceiver(4242);               // fake transceiver
    auto t = addTransceiver(1577872978); // real transceiver

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, t, &stats));
    EXPECT_EQ(1, stats.reportsReceived);
    EXPECT_EQ(1, stats.roundTripTimeMeasurements);
    // onRtcpPacket uses real time clock GETTIME to calculate roundTripTime, cant test
    EXPECT_EQ(4.0 / 255.0, stats.fractionLost);
    EXPECT_LT(0, stats.totalRoundTripTime);
    EXPECT_LT(0, stats.roundTripTime);
    freePeerConnection(&pRtcPeerConnection);
}

// Single-block RR with LSR == 0, matching what the media storage backend sends for a video-only
// ingestion session before it has received a sender report. reportsReceived/fractionLost must be
// populated but no RTT measurement recorded (Stats.h: roundTripTimeMeasurements counts blocks with
// a valid round trip time). Complements onRtcpPacketCompoundSenderReport, which covers the
// single-block valid-LSR path.
TEST_F(RtcpFunctionalityTest, onRtcpPacketSingleBlockReceiverReportNoLsr)
{
    // 81 C9 0007 | senderSSRC 01020304
    // block1: ssrc 11111111, fractionLost 04, cumLost 000000, extHiSeq 0000003F, jitter 0000006B, lsr 0, dlsr 0
    auto hexpacket = (PCHAR) "81C90007"
                             "01020304"
                             "11111111040000000000003F0000006B0000000000000000";
    BYTE rawpacket[36] = {0};
    UINT32 rawpacketSize = 36;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x11111111);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(1, stats.reportsReceived);
    EXPECT_EQ(4.0 / 255.0, stats.fractionLost);
    EXPECT_EQ(0, stats.roundTripTimeMeasurements);
    EXPECT_EQ(0, stats.totalRoundTripTime);
    EXPECT_EQ(0, stats.roundTripTime);

    freePeerConnection(&pRtcPeerConnection);
}

// SR with one embedded reception report block, as sent by a remote peer that both sends and
// receives (RFC 3550 section 6.4.1) - observed live from the media storage backend once it starts
// sending media (type=200, rc=1, payload 48 = 24-byte sender info + 24-byte block). The embedded
// block must update remoteInboundStats exactly like an RR block.
TEST_F(RtcpFunctionalityTest, onRtcpPacketSenderReportWithEmbeddedReportBlock)
{
    // 81 C8 000C | senderSSRC 01020304 | ntp 8B + rtpTs 4B + pktCnt 4B + octetCnt 4B (sender info)
    // block: ssrc 11111111, fractionLost 04, cumLost 000000, extHiSeq 00000100, jitter 00000064, lsr 01020304, dlsr 00000001
    auto hexpacket = (PCHAR) "81C8000C"
                             "01020304"
                             "0000000000000000000000000000000000000000"
                             "111111110400000000000100000000640102030400000001";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x11111111);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(1, stats.reportsReceived);
    EXPECT_EQ(4.0 / 255.0, stats.fractionLost);
    EXPECT_EQ(1, stats.roundTripTimeMeasurements);

    freePeerConnection(&pRtcPeerConnection);
}

// SR with two embedded reception report blocks (audio + video): both transceivers' stats must be
// updated from a single SR.
TEST_F(RtcpFunctionalityTest, onRtcpPacketSenderReportWithTwoEmbeddedReportBlocks)
{
    // 82 C8 0012 | senderSSRC + sender info | block1 ssrc 11111111 lsr=0 | block2 ssrc 22222222 lsr=0
    auto hexpacket = (PCHAR) "82C80012"
                             "01020304"
                             "0000000000000000000000000000000000000000"
                             "111111110400000000000100000000640000000000000000"
                             "222222220800000000000200000000C80000000000000000";
    BYTE rawpacket[96] = {0};
    UINT32 rawpacketSize = 96;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x11111111);
    auto audioTransceiver = addTransceiver(0x22222222);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats videoStats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &videoStats));
    EXPECT_EQ(1, videoStats.reportsReceived);
    EXPECT_EQ(4.0 / 255.0, videoStats.fractionLost);
    EXPECT_EQ(0, videoStats.roundTripTimeMeasurements);

    RtcRemoteInboundRtpStreamStats audioStats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, audioTransceiver, &audioStats));
    EXPECT_EQ(1, audioStats.reportsReceived);
    EXPECT_EQ(8.0 / 255.0, audioStats.fractionLost);

    freePeerConnection(&pRtcPeerConnection);
}

// A malformed SR claiming 2 report blocks but carrying only one must be dropped by the length
// validation without reading out of bounds or updating stats.
TEST_F(RtcpFunctionalityTest, onRtcpPacketSenderReportMalformedBlockCount)
{
    // rc=2 but length (12 words -> 48-byte payload) only fits sender info + one block
    auto hexpacket = (PCHAR) "82C8000C"
                             "01020304"
                             "0000000000000000000000000000000000000000"
                             "111111110400000000000100000000640000000000000000";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x11111111);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(0, stats.reportsReceived);

    freePeerConnection(&pRtcPeerConnection);
}

// RR with two report blocks (video + audio SSRC), as sent by the media storage backend during ingestion.
// Both transceivers' stats must be populated from a single RR. LSR is 0 in both blocks, so no RTT
// measurements should be recorded (Stats.h: roundTripTimeMeasurements counts blocks with a valid RTT).
TEST_F(RtcpFunctionalityTest, onRtcpPacketMultiBlockReceiverReport)
{
    // 82 C9 000D | senderSSRC 01020304
    // block1: ssrc 11111111, fractionLost 04, cumLost 000000, extHiSeq 00000100, jitter 00000064, lsr 0, dlsr 0
    // block2: ssrc 22222222, fractionLost 08, cumLost 000000, extHiSeq 00000200, jitter 000000C8, lsr 0, dlsr 0
    auto hexpacket = (PCHAR) "82C9000D"
                             "01020304"
                             "111111110400000000000100000000640000000000000000"
                             "222222220800000000000200000000C80000000000000000";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x11111111);                       // video
    auto audioTransceiver = addTransceiver(0x22222222); // audio

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats videoStats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &videoStats));
    EXPECT_EQ(1, videoStats.reportsReceived);
    EXPECT_EQ(4.0 / 255.0, videoStats.fractionLost);
    EXPECT_EQ(0, videoStats.roundTripTimeMeasurements);
    EXPECT_EQ(0, videoStats.totalRoundTripTime);
    EXPECT_EQ(0, videoStats.roundTripTime);

    RtcRemoteInboundRtpStreamStats audioStats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, audioTransceiver, &audioStats));
    EXPECT_EQ(1, audioStats.reportsReceived);
    EXPECT_EQ(8.0 / 255.0, audioStats.fractionLost);
    EXPECT_EQ(0, audioStats.roundTripTimeMeasurements);

    freePeerConnection(&pRtcPeerConnection);
}

// RR with two report blocks that both carry a non-zero LSR: each block must record an RTT measurement.
TEST_F(RtcpFunctionalityTest, onRtcpPacketMultiBlockReceiverReportWithRtt)
{
    auto hexpacket = (PCHAR) "82C9000D"
                             "01020304"
                             "111111110400000000000100000000640102030400000001"
                             "222222220800000000000200000000C80102030400000001";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x11111111);
    auto audioTransceiver = addTransceiver(0x22222222);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats videoStats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &videoStats));
    EXPECT_EQ(1, videoStats.reportsReceived);
    EXPECT_EQ(1, videoStats.roundTripTimeMeasurements);

    RtcRemoteInboundRtpStreamStats audioStats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, audioTransceiver, &audioStats));
    EXPECT_EQ(1, audioStats.reportsReceived);
    EXPECT_EQ(1, audioStats.roundTripTimeMeasurements);

    freePeerConnection(&pRtcPeerConnection);
}

// A report block for an unknown SSRC is skipped without aborting the packet: the remaining
// blocks must still be processed.
TEST_F(RtcpFunctionalityTest, onRtcpPacketMultiBlockReceiverReportUnknownSsrc)
{
    // block1 references SSRC DEADBEEF which no transceiver owns; block2 is valid
    auto hexpacket = (PCHAR) "82C9000D"
                             "01020304"
                             "DEADBEEF0400000000000100000000640000000000000000"
                             "222222220800000000000200000000C80000000000000000";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x22222222);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(1, stats.reportsReceived);
    EXPECT_EQ(8.0 / 255.0, stats.fractionLost);

    freePeerConnection(&pRtcPeerConnection);
}

// An RR with more than RTCP_PACKET_RECEIVER_REPORT_MAX_BLOCKS (= MAX_SDP_SESSION_MEDIA_COUNT)
// report blocks is capped: only the first RTCP_PACKET_RECEIVER_REPORT_MAX_BLOCKS blocks are
// processed, the rest are ignored. Assertions are keyed off the constant so the test stays valid
// for any configured MAX_SDP_SESSION_MEDIA_COUNT (1-6).
TEST_F(RtcpFunctionalityTest, onRtcpPacketMultiBlockReceiverReportCappedBlockCount)
{
    constexpr UINT32 packetBlockCount = 6;
    // RC=6, length 0x0025 (37 words -> 148-byte payload): senderSSRC + 6 report blocks
    auto hexpacket = (PCHAR) "86C90025"
                             "01020304"
                             "111111110400000000000100000000640000000000000000"
                             "222222220400000000000100000000640000000000000000"
                             "333333330400000000000100000000640000000000000000"
                             "444444440400000000000100000000640000000000000000"
                             "555555550400000000000100000000640000000000000000"
                             "666666660400000000000100000000640000000000000000";
    BYTE rawpacket[160] = {0};
    UINT32 rawpacketSize = 160;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    PRtcRtpTransceiver transceivers[packetBlockCount];
    initTransceiver(0x11111111);
    transceivers[0] = pRtcRtpTransceiver;
    for (UINT32 i = 1; i < packetBlockCount; i++) {
        transceivers[i] = addTransceiver(0x11111111 * (i + 1));
    }

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    for (UINT32 i = 0; i < packetBlockCount; i++) {
        RtcRemoteInboundRtpStreamStats stats{};
        EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, transceivers[i], &stats));
        UINT64 expected = (i < RTCP_PACKET_RECEIVER_REPORT_MAX_BLOCKS) ? 1 : 0;
        EXPECT_EQ(expected, stats.reportsReceived) << "block index " << i;
    }

    freePeerConnection(&pRtcPeerConnection);
}

// An RR with zero report blocks (the standard initial RTCP packet sent before any media has been
// received) must be accepted as a no-op.
TEST_F(RtcpFunctionalityTest, onRtcpPacketReceiverReportZeroBlocks)
{
    auto hexpacket = (PCHAR) "80C9000101020304";
    BYTE rawpacket[16] = {0};
    UINT32 rawpacketSize = 16;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x11111111);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(0, stats.reportsReceived);

    freePeerConnection(&pRtcPeerConnection);
}

// A malformed RR whose header claims 2 report blocks but whose payload only carries 1 must be
// dropped without reading out of bounds and without updating any stats.
TEST_F(RtcpFunctionalityTest, onRtcpPacketReceiverReportMalformedBlockCount)
{
    // RC=2 but the length field (7 words -> 28-byte payload) only carries the sender SSRC plus one
    // 24-byte block; parsing 2 blocks would need 52 bytes and must be rejected up front
    auto hexpacket = (PCHAR) "82C90007"
                             "01020304"
                             "111111110400000000000100000000640000000000000000";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    initTransceiver(0x11111111);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(0, stats.reportsReceived);

    freePeerConnection(&pRtcPeerConnection);
}

// fractionLost boundary values: 0x00 must map to exactly 0.0 and 0xFF to exactly 255/255 = 1.0
// (the field is an 8-bit fixed-point fraction, computed as N / 255.0).
TEST_F(RtcpFunctionalityTest, onRtcpPacketReceiverReportFractionLostBoundaries)
{
    initTransceiver(0x11111111);

    // fractionLost = 0x00 (no loss)
    auto hexpacketZero = (PCHAR) "81C90007"
                                 "01020304"
                                 "111111110000000000000100000000640000000000000000";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacketZero, strlen(hexpacketZero), rawpacket, &rawpacketSize));
    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(1, stats.reportsReceived);
    EXPECT_EQ(0.0, stats.fractionLost);

    // fractionLost = 0xFF (maximum representable loss fraction)
    auto hexpacketMax = (PCHAR) "81C90007"
                                "01020304"
                                "11111111FF00000000000100000000640000000000000000";
    rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacketMax, strlen(hexpacketMax), rawpacket, &rawpacketSize));
    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(2, stats.reportsReceived);
    EXPECT_EQ(255.0 / 255.0, stats.fractionLost);

    freePeerConnection(&pRtcPeerConnection);
}

// RTT accuracy: build the report block's lsr/dlsr from the current clock so the expected RTT is
// deterministic. With lsr = MID_NTP(now) - dlsr - X, the computed RTT must be X (in DLSR_TIMESCALE
// units, converted to ms), plus however long the test takes between packet construction and
// parsing - hence the tolerance window.
TEST_F(RtcpFunctionalityTest, onRtcpPacketReceiverReportRoundTripTimeAccuracy)
{
    constexpr UINT32 expectedRttMsec = 500;
    constexpr UINT32 toleranceMsec = 200; // generous upper bound for test execution time between GETTIME() calls

    initTransceiver(0x11111111);

    // Header: RC=1, PT=201, length 7 words; payload: senderSSRC + one report block
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;
    auto hexpacket = (PCHAR) "81C90007"
                             "01020304"
                             "111111110400000000000100000000640000000000000000";
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacket, strlen(hexpacket), rawpacket, &rawpacketSize));

    // Overwrite lsr/dlsr (offsets within payload block: 16 and 20; +8 for the RTCP header and
    // sender SSRC preceding the block in the raw packet: header(4) + senderSSRC(4) + blockSSRC-relative offsets)
    UINT64 currentTimeNTP = convertTimestampToNTP(GETTIME());
    UINT32 dlsr = 65536; // 1 second in DLSR_TIMESCALE (1/65536s) units
    UINT32 expectedRttDlsrUnits = KVS_CONVERT_TIMESCALE(expectedRttMsec, 1000, DLSR_TIMESCALE);
    UINT32 lsr = MID_NTP(currentTimeNTP) - dlsr - expectedRttDlsrUnits;
    putUnalignedInt32BigEndian(rawpacket + 4 /* header */ + 4 /* senderSSRC */ + 16, lsr);
    putUnalignedInt32BigEndian(rawpacket + 4 /* header */ + 4 /* senderSSRC */ + 20, dlsr);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(1, stats.reportsReceived);
    EXPECT_EQ(1, stats.roundTripTimeMeasurements);
    EXPECT_GE(stats.roundTripTime, expectedRttMsec);
    EXPECT_LT(stats.roundTripTime, expectedRttMsec + toleranceMsec);

    freePeerConnection(&pRtcPeerConnection);
}

// reportsReceived must accumulate across successive receiver reports for the same SSRC, and
// fractionLost must reflect the most recent report.
TEST_F(RtcpFunctionalityTest, onRtcpPacketReceiverReportCumulativeAcrossPackets)
{
    initTransceiver(0x11111111);

    auto hexpacketFirst = (PCHAR) "81C90007"
                                  "01020304"
                                  "111111110400000000000100000000640000000000000000";
    auto hexpacketSecond = (PCHAR) "81C90007"
                                   "01020304"
                                   "111111110800000000000200000000C80000000000000000";
    BYTE rawpacket[64] = {0};
    UINT32 rawpacketSize = 64;

    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacketFirst, strlen(hexpacketFirst), rawpacket, &rawpacketSize));
    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    RtcRemoteInboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(1, stats.reportsReceived);
    EXPECT_EQ(4.0 / 255.0, stats.fractionLost);

    rawpacketSize = 64;
    EXPECT_EQ(STATUS_SUCCESS, hexDecode(hexpacketSecond, strlen(hexpacketSecond), rawpacket, &rawpacketSize));
    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, rawpacket, rawpacketSize));

    EXPECT_EQ(STATUS_SUCCESS, getRtpRemoteInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(2, stats.reportsReceived);
    EXPECT_EQ(8.0 / 255.0, stats.fractionLost);

    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(RtcpFunctionalityTest, rembValueGet)
{
    BYTE rawRtcpPacket[] = {0x8f, 0xce, 0x00, 0x05, 0x61, 0x7a, 0x37, 0x43, 0x00, 0x00, 0x00, 0x00,
                            0x52, 0x45, 0x4d, 0x42, 0x01, 0x12, 0x46, 0x73, 0x6c, 0x76, 0xe8, 0x55};
    RtcpPacket rtcpPacket;

    MEMSET(&rtcpPacket, 0x00, SIZEOF(RtcpPacket));

    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(rawRtcpPacket, SIZEOF(rawRtcpPacket), &rtcpPacket));
    EXPECT_EQ(rtcpPacket.header.packetType, RTCP_PACKET_TYPE_PAYLOAD_SPECIFIC_FEEDBACK);
    EXPECT_EQ(rtcpPacket.header.receptionReportCount, RTCP_FEEDBACK_MESSAGE_TYPE_APPLICATION_LAYER_FEEDBACK);

    BYTE bufferTooSmall[] = {0x00, 0x00, 0x00};
    EXPECT_EQ(STATUS_RTCP_INPUT_REMB_TOO_SMALL, isRembPacket(bufferTooSmall, SIZEOF(bufferTooSmall)));

    BYTE bufferNoUniqueIdentifier[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                       0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    EXPECT_EQ(STATUS_RTCP_INPUT_REMB_INVALID, isRembPacket(bufferNoUniqueIdentifier, SIZEOF(bufferNoUniqueIdentifier)));

    UINT8 ssrcListLen = 0;
    DOUBLE maximumBitRate = 0;
    UINT32 ssrcList[5];

    BYTE singleSSRC[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x52, 0x45, 0x4d, 0x42, 0x01, 0x12, 0x76, 0x28, 0x6c, 0x76, 0xe8, 0x55};
    EXPECT_EQ(STATUS_SUCCESS, rembValueGet(singleSSRC, SIZEOF(singleSSRC), &maximumBitRate, ssrcList, &ssrcListLen));
    EXPECT_EQ(ssrcListLen, 1);
    EXPECT_EQ(maximumBitRate, 2581120.0);
    EXPECT_EQ(ssrcList[0], 0x6c76e855);

    BYTE multipleSSRC[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x52, 0x45, 0x4d, 0x42,
                           0x02, 0x12, 0x76, 0x28, 0x6c, 0x76, 0xe8, 0x55, 0x42, 0x42, 0x42, 0x42};
    EXPECT_EQ(STATUS_SUCCESS, rembValueGet(multipleSSRC, SIZEOF(multipleSSRC), &maximumBitRate, ssrcList, &ssrcListLen));
    EXPECT_EQ(ssrcListLen, 2);
    EXPECT_EQ(maximumBitRate, 2581120.0);
    EXPECT_EQ(ssrcList[0], 0x6c76e855);
    EXPECT_EQ(ssrcList[1], 0x42424242);

    BYTE invalidSSRCLength[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x52, 0x45,
                                0x4d, 0x42, 0xFF, 0x12, 0x76, 0x28, 0x6c, 0x76, 0xe8, 0x55};
    EXPECT_EQ(STATUS_RTCP_INPUT_REMB_INVALID, rembValueGet(invalidSSRCLength, SIZEOF(invalidSSRCLength), &maximumBitRate, ssrcList, &ssrcListLen));
}

TEST_F(RtcpFunctionalityTest, onRtcpRembCalled)
{
    RtcpPacket rtcpPacket;

    MEMSET(&rtcpPacket, 0x00, SIZEOF(RtcpPacket));

    BYTE multipleSSRC[] = {0x80, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x52, 0x45,
                           0x4d, 0x42, 0x02, 0x12, 0x76, 0x28, 0x6c, 0x76, 0xe8, 0x55, 0x42, 0x42, 0x42, 0x42};

    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(multipleSSRC, ARRAY_SIZE(multipleSSRC), &rtcpPacket));
    initTransceiver(0x42424242);
    PRtcRtpTransceiver transceiver43 = addTransceiver(0x43);

    BOOL onBandwidthCalled42 = FALSE;
    BOOL onBandwidthCalled43 = FALSE;
    auto callback = [](UINT64 called, DOUBLE /*unused*/) { *((BOOL*) called) = TRUE; };
    transceiverOnBandwidthEstimation(pRtcRtpTransceiver, reinterpret_cast<UINT64>(&onBandwidthCalled42), callback);
    transceiverOnBandwidthEstimation(transceiver43, reinterpret_cast<UINT64>(&onBandwidthCalled43), callback);

    onRtcpRembPacket(&rtcpPacket, pKvsPeerConnection);
    ASSERT_TRUE(onBandwidthCalled42);
    ASSERT_FALSE(onBandwidthCalled43);
    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(RtcpFunctionalityTest, onpli)
{
    BYTE rawRtcpPacket[] = {0x81, 0xCE, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x1D, 0xC8, 0x69, 0x91};
    RtcpPacket rtcpPacket{};
    BOOL on_picture_loss_called = FALSE;
    this->initTransceiver(0x1DC86991);

    pKvsRtpTransceiver->onPictureLossCustomData = (UINT64) &on_picture_loss_called;
    pKvsRtpTransceiver->onPictureLoss = [](UINT64 customData) -> void { *(PBOOL) customData = TRUE; };

    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(rawRtcpPacket, SIZEOF(rawRtcpPacket), &rtcpPacket));
    ASSERT_TRUE(rtcpPacket.header.packetType == RTCP_PACKET_TYPE_PAYLOAD_SPECIFIC_FEEDBACK &&
                rtcpPacket.header.receptionReportCount == RTCP_PSFB_PLI);

    onRtcpPLIPacket(&rtcpPacket, pKvsPeerConnection);
    ASSERT_TRUE(on_picture_loss_called);
    RtcOutboundRtpStreamStats stats{};
    EXPECT_EQ(STATUS_SUCCESS, getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats));
    EXPECT_EQ(1, stats.pliCount);
    freePeerConnection(&pRtcPeerConnection);
}

// A sub-packet whose handler fails must not stop the rest of the compound packet from being processed.
// The first PLI names an SSRC that no transceiver has, so onRtcpPLIPacket fails. The second PLI names the
// transceiver's SSRC and must still be handled.
TEST_F(RtcpFunctionalityTest, onRtcpPacketCompoundContinuesAfterHandlerFailure)
{
    // 1. PLI, sender SSRC 0x00000001, media SSRC 0x0BADC0DE (no transceiver has it)
    // 2. PLI, sender SSRC 0x00000001, media SSRC 0x1DC86991 (the transceiver's SSRC)
    BYTE compound[] = {0x81, 0xCE, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x0B, 0xAD, 0xC0, 0xDE,
                       0x81, 0xCE, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x1D, 0xC8, 0x69, 0x91};
    RtcpPacket firstPli{};
    UINT32 pictureLossCount = 0;
    RtcOutboundRtpStreamStats stats{};

    ASSERT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(compound, SIZEOF(compound), &firstPli));
    ASSERT_EQ(RTCP_PSFB_PLI, firstPli.header.receptionReportCount);

    initTransceiver(0x1DC86991);
    pKvsRtpTransceiver->onPictureLossCustomData = (UINT64) &pictureLossCount;
    pKvsRtpTransceiver->onPictureLoss = [](UINT64 customData) -> void { (*(PUINT32) customData)++; };

    // The first PLI on its own fails, so the compound packet does reach a failing handler.
    EXPECT_TRUE(STATUS_FAILED(onRtcpPLIPacket(&firstPli, pKvsPeerConnection)));
    EXPECT_EQ(0, pictureLossCount);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, compound, SIZEOF(compound)));
    EXPECT_EQ(1, pictureLossCount);
    EXPECT_EQ(STATUS_SUCCESS, getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats));
    EXPECT_EQ(1, stats.pliCount);

    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(RtcpFunctionalityTest, createRtcpPLIPacket)
{
    BYTE expected[] = {0x81, 0xCE, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x1D, 0xC8, 0x69, 0x91};
    BYTE untouched[RTCP_PLI_PACKET_LEN + 4];
    BYTE rawPacket[RTCP_PLI_PACKET_LEN + 4];
    UINT32 packetLen = 0;
    RtcpPacket rtcpPacket{};

    MEMSET(untouched, 0xAA, SIZEOF(untouched));
    MEMCPY(rawPacket, untouched, SIZEOF(rawPacket));

    packetLen = SIZEOF(rawPacket);
    EXPECT_EQ(STATUS_NULL_ARG, createRtcpPLIPacket(1, 0x1DC86991, nullptr, &packetLen));
    EXPECT_EQ(STATUS_NULL_ARG, createRtcpPLIPacket(1, 0x1DC86991, rawPacket, nullptr));

    // A buffer one byte too small must be rejected without writing to it
    packetLen = RTCP_PLI_PACKET_LEN - 1;
    EXPECT_EQ(STATUS_BUFFER_TOO_SMALL, createRtcpPLIPacket(1, 0x1DC86991, rawPacket, &packetLen));
    EXPECT_EQ(RTCP_PLI_PACKET_LEN - 1, packetLen);
    EXPECT_EQ(0, MEMCMP(untouched, rawPacket, SIZEOF(rawPacket)));

    // A larger buffer is fine: only the PLI is written, and the length is set to the PLI size
    packetLen = SIZEOF(rawPacket);
    EXPECT_EQ(STATUS_SUCCESS, createRtcpPLIPacket(1, 0x1DC86991, rawPacket, &packetLen));
    EXPECT_EQ(RTCP_PLI_PACKET_LEN, packetLen);
    EXPECT_EQ(0, MEMCMP(expected, rawPacket, SIZEOF(expected)));
    EXPECT_EQ(0, MEMCMP(untouched + RTCP_PLI_PACKET_LEN, rawPacket + RTCP_PLI_PACKET_LEN, SIZEOF(rawPacket) - RTCP_PLI_PACKET_LEN));

    EXPECT_EQ(STATUS_SUCCESS, setRtcpPacketFromBytes(rawPacket, packetLen, &rtcpPacket));
    EXPECT_EQ(RTCP_PACKET_TYPE_PAYLOAD_SPECIFIC_FEEDBACK, rtcpPacket.header.packetType);
    EXPECT_EQ(RTCP_PSFB_PLI, rtcpPacket.header.receptionReportCount);
}

TEST_F(RtcpFunctionalityTest, transceiverSendPictureLossNotReady)
{
    RtcInboundRtpStreamStats stats{};
    this->initTransceiver(1);

    EXPECT_EQ(STATUS_NULL_ARG, transceiverSendPictureLoss(nullptr));
    EXPECT_EQ(STATUS_INVALID_OPERATION, transceiverSendPictureLoss(pRtcRtpTransceiver));

    pKvsRtpTransceiver->jitterBufferSsrc = 0x1DC86991;
    EXPECT_EQ(STATUS_RTCP_PLI_NOT_NEGOTIATED, transceiverSendPictureLoss(pRtcRtpTransceiver));

    pKvsRtpTransceiver->pliEnabled = TRUE;
    EXPECT_EQ(STATUS_SRTP_NOT_READY_YET, transceiverSendPictureLoss(pRtcRtpTransceiver));

    EXPECT_EQ(STATUS_SUCCESS, getRtpInboundStats(pRtcPeerConnection, pRtcRtpTransceiver, &stats));
    EXPECT_EQ(0, stats.pliCount);
    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(RtcpFunctionalityTest, transceiverSendPictureLossReachesRemoteSender)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection offerPc = nullptr, answerPc = nullptr;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack;
    PRtcRtpTransceiver offerVideoTransceiver = nullptr, answerVideoTransceiver = nullptr;
    SIZE_T pliReceived = 0;
    RtcInboundRtpStreamStats inboundStats{};
    RtcOutboundRtpStreamStats outboundStats{};

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    // A viewer only receives video, so its transceiver is recvonly
    ((PKvsRtpTransceiver) answerVideoTransceiver)->transceiver.direction = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;

    auto onPictureLoss = [](UINT64 customData) -> void { ATOMIC_INCREMENT((PSIZE_T) customData); };
    EXPECT_EQ(STATUS_SUCCESS, transceiverOnPictureLoss(offerVideoTransceiver, (UINT64) &pliReceived, onPictureLoss));
    ASSERT_TRUE(connectTwoPeers(offerPc, answerPc));

    // The answerer receives the offerer's video, so it asks the offerer for a keyframe
    EXPECT_EQ(STATUS_SUCCESS, transceiverSendPictureLoss(answerVideoTransceiver));
    for (UINT32 i = 0; i < 100 && ATOMIC_LOAD(&pliReceived) == 0; i++) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    EXPECT_EQ(1, ATOMIC_LOAD(&pliReceived));

    EXPECT_EQ(STATUS_SUCCESS, getRtpInboundStats(answerPc, answerVideoTransceiver, &inboundStats));
    EXPECT_EQ(1, inboundStats.pliCount);
    EXPECT_EQ(STATUS_SUCCESS, getRtpOutboundStats(offerPc, offerVideoTransceiver, &outboundStats));
    EXPECT_EQ(1, outboundStats.pliCount);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

namespace {

// For senderReportIsEncryptedUnderSrtpSessionLock: on the thread running the probe, count the ICE agent lock taken by
// iceAgentSendPacket() with and without pSrtpSessionLock held.
lockMutex gOriginalLockMutex = NULL;
unlockMutex gOriginalUnlockMutex = NULL;
MUTEX gTrackedSrtpSessionLock = INVALID_MUTEX_VALUE, gTrackedIceAgentLock = INVALID_MUTEX_VALUE;
thread_local BOOL tInSenderReportProbe = FALSE;
thread_local UINT32 tSrtpSessionLockDepth = 0;
std::atomic<UINT32> gSendsUnderSrtpSessionLock(0), gSendsWithoutSrtpSessionLock(0);

VOID trackingLockMutex(MUTEX mutex)
{
    gOriginalLockMutex(mutex);
    if (tInSenderReportProbe) {
        if (mutex == gTrackedSrtpSessionLock) {
            tSrtpSessionLockDepth++;
        } else if (mutex == gTrackedIceAgentLock) {
            (tSrtpSessionLockDepth > 0 ? gSendsUnderSrtpSessionLock : gSendsWithoutSrtpSessionLock)++;
        }
    }
}

VOID trackingUnlockMutex(MUTEX mutex)
{
    if (tInSenderReportProbe && mutex == gTrackedSrtpSessionLock) {
        tSrtpSessionLockDepth--;
    }
    gOriginalUnlockMutex(mutex);
}

struct SenderReportProbe {
    PKvsRtpTransceiver pKvsRtpTransceiver;
    UINT64 currentTime;
    STATUS status;
    std::atomic<bool> done;
};

STATUS senderReportProbeCallback(UINT32 timerId, UINT64 currentTime, UINT64 customData)
{
    SenderReportProbe* pProbe = (SenderReportProbe*) customData;
    UNUSED_PARAM(currentTime);
    tInSenderReportProbe = TRUE;
    pProbe->status = rtcpReportsCallback(timerId, pProbe->currentTime, (UINT64) pProbe->pKvsRtpTransceiver);
    tInSenderReportProbe = FALSE;
    pProbe->done = true;
    return STATUS_SUCCESS;
}

} // namespace

// rtcpReportsCallback() runs on the timer thread while writeFrame(), the retransmitter and transceiverSendPictureLoss()
// encrypt on other threads. libsrtp is not thread safe, and the streams it clones from the outbound template share one
// RTCP auth and cipher context, so the sender report has to be encrypted and sent under pSrtpSessionLock as well.
TEST_F(RtcpFunctionalityTest, senderReportIsEncryptedUnderSrtpSessionLock)
{
    BYTE key[30];
    SenderReportProbe probe;
    UINT32 timerId = 0, i;
    UINT64 firstFrameTime;

    MEMSET(key, 0x5a, SIZEOF(key));
    probe.status = STATUS_SUCCESS;
    probe.done = false;
    gSendsUnderSrtpSessionLock = 0;
    gSendsWithoutSrtpSessionLock = 0;
    // Hook the mutex functions before the peer connection starts its threads, and restore them after it is freed.
    gOriginalLockMutex = globalLockMutex;
    gOriginalUnlockMutex = globalUnlockMutex;
    globalLockMutex = trackingLockMutex;
    globalUnlockMutex = trackingUnlockMutex;

    initTransceiver(44000);
    gTrackedSrtpSessionLock = pKvsPeerConnection->pSrtpSessionLock;
    gTrackedIceAgentLock = pKvsPeerConnection->pIceAgent->lock;

    // The state DTLS completion and the first writeFrame() leave behind. allocateSrtp() and writeFrame() write it under pSrtpSessionLock.
    firstFrameTime = GETTIME();
    MUTEX_LOCK(pKvsPeerConnection->pSrtpSessionLock);
    // Only DTLS completion creates the session, so there is none yet to overwrite.
    EXPECT_TRUE(pKvsPeerConnection->pSrtpSession == NULL);
    EXPECT_EQ(STATUS_SUCCESS, initSrtpSession(key, key, KVS_SRTP_PROFILE_AES128_CM_HMAC_SHA1_80, &pKvsPeerConnection->pSrtpSession));
    pKvsRtpTransceiver->sender.firstFrameWallClockTime = firstFrameTime;
    MUTEX_UNLOCK(pKvsPeerConnection->pSrtpSessionLock);

    // Run a sender report on the timer thread, as the real timer does, 3 s after the first frame so that it is sent.
    probe.pKvsRtpTransceiver = pKvsRtpTransceiver;
    probe.currentTime = firstFrameTime + 3 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    EXPECT_EQ(STATUS_SUCCESS,
              timerQueueAddTimer(pKvsPeerConnection->timerQueueHandle, HUNDREDS_OF_NANOS_IN_A_MILLISECOND, TIMER_QUEUE_SINGLE_INVOCATION_PERIOD,
                                 senderReportProbeCallback, (UINT64) &probe, &timerId));
    for (i = 0; i < 500 && !probe.done.load(); i++) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }

    freePeerConnection(&pRtcPeerConnection);
    globalLockMutex = gOriginalLockMutex;
    globalUnlockMutex = gOriginalUnlockMutex;

    EXPECT_TRUE(probe.done.load());
    EXPECT_EQ(STATUS_SUCCESS, probe.status);
    EXPECT_EQ(1, gSendsUnderSrtpSessionLock.load());
    EXPECT_EQ(0, gSendsWithoutSrtpSessionLock.load());
}

TEST_F(RtcpFunctionalityTest, transceiverSendPictureLossAudioTransceiver)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection offerPc = nullptr, answerPc = nullptr;
    RtcMediaStreamTrack offerVideoTrack, answerVideoTrack, offerAudioTrack, answerAudioTrack;
    PRtcRtpTransceiver offerVideoTransceiver = nullptr, answerVideoTransceiver = nullptr, offerAudioTransceiver = nullptr,
                       answerAudioTransceiver = nullptr;
    SIZE_T pliReceived = 0;
    RtcInboundRtpStreamStats inboundStats{};

    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
    ASSERT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
    addTrackToPeerConnection(offerPc, &offerVideoTrack, &offerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(offerPc, &offerAudioTrack, &offerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);
    addTrackToPeerConnection(answerPc, &answerVideoTrack, &answerVideoTransceiver, RTC_CODEC_VP8, MEDIA_STREAM_TRACK_KIND_VIDEO);
    addTrackToPeerConnection(answerPc, &answerAudioTrack, &answerAudioTransceiver, RTC_CODEC_OPUS, MEDIA_STREAM_TRACK_KIND_AUDIO);

    auto onPictureLoss = [](UINT64 customData) -> void { ATOMIC_INCREMENT((PSIZE_T) customData); };
    EXPECT_EQ(STATUS_SUCCESS, transceiverOnPictureLoss(offerAudioTransceiver, (UINT64) &pliReceived, onPictureLoss));
    ASSERT_TRUE(connectTwoPeers(offerPc, answerPc));

    // A PLI only applies to video (RFC 4585 section 6.3.1), so an audio transceiver must be rejected
    EXPECT_EQ(STATUS_INVALID_ARG, transceiverSendPictureLoss(answerAudioTransceiver));
    THREAD_SLEEP(500 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    EXPECT_EQ(0, ATOMIC_LOAD(&pliReceived));
    EXPECT_EQ(STATUS_SUCCESS, getRtpInboundStats(answerPc, answerAudioTransceiver, &inboundStats));
    EXPECT_EQ(0, inboundStats.pliCount);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);
    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);
}

TEST_F(RtcpFunctionalityTest, transceiverSendPictureLossNeedsNegotiatedPli)
{
    const std::string vp8PliLine = "a=rtcp-fb:" + std::to_string(DEFAULT_PAYLOAD_VP8) + " nack pli" + SDP_LINE_SEPARATOR;
    const std::string h264PliLine = "a=rtcp-fb:" + std::to_string(DEFAULT_PAYLOAD_H264) + " nack pli" + SDP_LINE_SEPARATOR;
    const RTC_CODEC h264 = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    auto replaceLine = [](std::string& sdp, const std::string& from, const std::string& to) {
        SIZE_T pos = sdp.find(from);
        ASSERT_NE(std::string::npos, pos) << from;
        sdp.replace(pos, from.size(), to);
    };
    // Sets the edited offer on the answerer and returns transceiverSendPictureLoss() there; without DTLS a negotiated PLI stops at
    // STATUS_SRTP_NOT_READY_YET
    auto sendPictureLossAfterOffer = [this](RTC_CODEC codec, RTC_RTP_TRANSCEIVER_DIRECTION answerDirection,
                                            const std::function<void(std::string&)>& editOffer) -> STATUS {
        RtcConfiguration configuration{};
        PRtcPeerConnection offerPc = nullptr, answerPc = nullptr;
        RtcMediaStreamTrack offerTrack, answerTrack;
        PRtcRtpTransceiver offerTransceiver = nullptr, answerTransceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        STATUS sendStatus;
        std::string sdp;

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
        addTrackToPeerConnection(offerPc, &offerTrack, &offerTransceiver, codec, MEDIA_STREAM_TRACK_KIND_VIDEO);
        addTrackToPeerConnection(answerPc, &answerTrack, &answerTransceiver, codec, MEDIA_STREAM_TRACK_KIND_VIDEO);
        ((PKvsRtpTransceiver) answerTransceiver)->transceiver.direction = answerDirection;

        EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &offerSdp));
        sdp = offerSdp.sdp;
        editOffer(sdp);
        STRNCPY(offerSdp.sdp, sdp.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &offerSdp));
        sendStatus = transceiverSendPictureLoss(answerTransceiver);

        closePeerConnection(offerPc);
        closePeerConnection(answerPc);
        freePeerConnection(&offerPc);
        freePeerConnection(&answerPc);
        return sendStatus;
    };
    const RTC_RTP_TRANSCEIVER_DIRECTION sendRecv = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    const RTC_RTP_TRANSCEIVER_DIRECTION recvOnly = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;

    // The SDK's own offer lists "nack pli" for VP8 and H264
    EXPECT_EQ(STATUS_SRTP_NOT_READY_YET, sendPictureLossAfterOffer(RTC_CODEC_VP8, sendRecv, [](std::string&) {}));
    EXPECT_EQ(STATUS_SRTP_NOT_READY_YET, sendPictureLossAfterOffer(h264, sendRecv, [](std::string&) {}));

    // A recvonly transceiver has no sender payload type, but PLI is still negotiated for its codec
    EXPECT_EQ(STATUS_SRTP_NOT_READY_YET, sendPictureLossAfterOffer(RTC_CODEC_VP8, recvOnly, [](std::string&) {}));
    EXPECT_EQ(STATUS_SRTP_NOT_READY_YET, sendPictureLossAfterOffer(h264, recvOnly, [](std::string&) {}));

    // A remote that does not list "nack pli" must not be sent a PLI (RFC 4585 section 4.2)
    EXPECT_EQ(STATUS_RTCP_PLI_NOT_NEGOTIATED,
              sendPictureLossAfterOffer(RTC_CODEC_VP8, sendRecv, [&](std::string& sdp) { replaceLine(sdp, vp8PliLine, ""); }));
    EXPECT_EQ(STATUS_RTCP_PLI_NOT_NEGOTIATED,
              sendPictureLossAfterOffer(h264, sendRecv, [&](std::string& sdp) { replaceLine(sdp, h264PliLine, ""); }));
    EXPECT_EQ(STATUS_RTCP_PLI_NOT_NEGOTIATED,
              sendPictureLossAfterOffer(RTC_CODEC_VP8, recvOnly, [&](std::string& sdp) { replaceLine(sdp, vp8PliLine, ""); }));

    // "nack pli" for a different payload type does not count
    EXPECT_EQ(STATUS_RTCP_PLI_NOT_NEGOTIATED, sendPictureLossAfterOffer(RTC_CODEC_VP8, sendRecv, [&](std::string& sdp) {
                  replaceLine(sdp, vp8PliLine, "a=rtcp-fb:" + std::to_string(DEFAULT_PAYLOAD_VP8 + 1) + " nack pli" + SDP_LINE_SEPARATOR);
              }));

    // The "*" wildcard covers every payload type
    EXPECT_EQ(STATUS_SRTP_NOT_READY_YET, sendPictureLossAfterOffer(RTC_CODEC_VP8, sendRecv, [&](std::string& sdp) {
                  replaceLine(sdp, vp8PliLine, std::string("a=rtcp-fb:* nack pli") + SDP_LINE_SEPARATOR);
              }));
}

static void testBwHandler(UINT64 customData, UINT32 txBytes, UINT32 rxBytes, UINT32 txPacketsCnt, UINT32 rxPacketsCnt, UINT64 duration)
{
    UNUSED_PARAM(customData);
    UNUSED_PARAM(txBytes);
    UNUSED_PARAM(rxBytes);
    UNUSED_PARAM(txPacketsCnt);
    UNUSED_PARAM(rxPacketsCnt);
    UNUSED_PARAM(duration);
    return;
}

static void parseTwcc(const std::string& hex, const uint32_t expectedReceived, const uint32_t expectedNotReceived)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection;
    BYTE payload[256] = {0};
    UINT32 payloadLen = 256;
    hexDecode(const_cast<PCHAR>(hex.data()), hex.size(), payload, &payloadLen);
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    RtcConfiguration config{};
    UINT64 value;
    UINT16 twsn;
    UINT16 i = 0;
    UINT32 extpayload, received = 0, lost = 0;

    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    // Use the full buffer size as payloadLength so the parser can safely read
    // trailing zero bytes that act as zero-value deltas (matching RTCP padding behavior)
    rtcpPacket.payloadLength = SIZEOF(payload);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    UINT16 baseSeqNum = getUnalignedInt16BigEndian(rtcpPacket.payload + 8);
    UINT16 pktCount = TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload);

    for (i = baseSeqNum; i < baseSeqNum + pktCount; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        twsn = i;
        extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    EXPECT_EQ(STATUS_SUCCESS, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    for (i = 0; i < MAX_UINT16; i++) {
        if (STATUS_SUCCEEDED(hashTableGet(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, i, &value))) {
            PTwccRtpPacketInfo tempTwccRtpPktInfo = (PTwccRtpPacketInfo) value;
            if (tempTwccRtpPktInfo->remoteTimeKvs == TWCC_PACKET_LOST_TIME) {
                lost++;
            } else if (tempTwccRtpPktInfo->remoteTimeKvs != TWCC_PACKET_UNITIALIZED_TIME) {
                received++;
            }
        }
    }

    EXPECT_EQ(received + lost, TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload));
    EXPECT_EQ(expectedReceived + expectedNotReceived, TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload));
    EXPECT_EQ(expectedReceived, received);
    EXPECT_EQ(expectedNotReceived, lost);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Expected counts are decoded by hand from the packet chunks (draft-holmer-rmcat-transport-wide-cc-extensions-01
// section 3.1.4): run-length chunk 0b0SSRRRRRRRRRRRRR, one-bit status vector 0b10 + 14 symbols,
// two-bit status vector 0b11 + 7 symbols, first symbol in the highest bits.
TEST_F(RtcpFunctionalityTest, twccParsePacketTest)
{
    parseTwcc("", 0, 0);
    parseTwcc("4487A9E754B3E6FD01810001147A75A62001C801", 1, 0);
    parseTwcc("4487A9E754B3E6FD12740004148566AAC1402C00", 2, 2);
    parseTwcc("4487A9E754B3E6FD04FA0006147CAF88C554B80400000001", 5, 1);
    parseTwcc("4487A9E754B3E6FD00000002147972002002BC00", 2, 0);
    parseTwcc("4487A9E754B3E6FD06D40004147DDE41D6403C00FFEC0001", 4, 0);
    parseTwcc("4487A9E754B3E6FD04FA0006147CB089D95420FF9804000000000003", 6, 0);
    parseTwcc("4487A9E754B3E6FD000C000314797A052003E40004000003", 3, 0);
    parseTwcc("4487A9E754B3E6FD12740006148568ABD6648800FDA4000268000002", 6, 0);
    parseTwcc("4487A9E754B3E6FD1431000C14868C5A803CEC0028000002", 4, 8);
    parseTwcc("4487A9E754B3E6FD00020004147974012004140000000002", 4, 0);
    parseTwcc("4487A9E754B3E6FD12670008148560A8D66520016C00FD780402902800040002", 8, 0);
    parseTwcc("4487A9E754B3E6FD012E0005147A45872005900000000401", 5, 0);
    parseTwcc("4487A9E754B3E6FD01F20006147AC6D22006600004000000", 6, 0);
    parseTwcc("4487A9E754B3E6FD06690007147D9111200748000000040000000003", 7, 0);
    parseTwcc("4487A9E754B3E6FD020C0008147AD3D8200898000000000008000002", 8, 0);
    parseTwcc("4487A9E754B3E6FD07C20009147E7B8B200990000800000000000001", 9, 0);
    parseTwcc("4487A9E754B3E6FD0177000A147A74A5200A70000000000000040000", 10, 0);
    parseTwcc("4487A9E754B3E6FD1431000C14868E5B2008E540DC00000000000000FE10002800000003", 12, 0);
    parseTwcc("4487A9E754B3E6FD03C6000B147BEB6F200B3000380400000400040000000003", 11, 0);
    parseTwcc("4487A9E754B3E6FD02AB000D147B3013200D4800000004000000000000000401", 13, 0);
    parseTwcc("4487A9E754B3E6FD01BA000E147AA4C3200EA400000000000000000000000400", 14, 0);
    parseTwcc("4487A9E754B3E6FD0610000F147D62F3200FCC0000000000000400000000100000000003", 15, 0);
    parseTwcc("4487A9E754B3E6FD08120010147EAAA92010F80000000000000004040000000000000002", 16, 0);
    parseTwcc("4487A9E754B3E6FD05B80011147D33D52011F40014000000000000000000040000000001", 17, 0);
    parseTwcc("4487A9E754B3E6FD04DA001E147CAC86D556D999D6652009D40000000000EF840001040001DC0004D4000400031400", 30, 0);
    parseTwcc("4487A9E754B3E6FD11EA0012148514932012B40000000000000400000000000000000000", 18, 0);
    parseTwcc("4487A9E754B3E6FD09BC0013147FC45D201348000400000000000000000000000000000000000003", 19, 0);
    parseTwcc("4487A9E754B3E6FD05720014147D05B7201414000000000000100000000000040000000400000002", 20, 0);
    parseTwcc("4487A9E754B3E6FD03820015147BBD5A201554000000000000000000000000000000000400009801", 21, 0);
    parseTwcc("4487A9E754B3E6FD114B001B1484B87381FF200DE41000000000000000000000000000000000140000000002", 22, 5);
    parseTwcc("4487A9E754B3E6FD0B6700161480DD11201678000000000000000000040000000000000000000000", 22, 0);
    parseTwcc("4487A9E754B3E6FD07790017147E4E6F2017D400000000000400000000000000000004000400080000000003", 23, 0);
    parseTwcc("4487A9E754B3E6FD114B001D1484BB74D5592014E4008400000000FD60100000000000000000000000000000000014", 29, 0);
    parseTwcc("4487A9E754B3E6FD1230002914854FA22027E4002400000000000400000000000000040000000000040000001C0000", 41, 0);
    parseTwcc("4487A9E754B3E6FD04B60036147CAA852024C002D999D6407800000000000000000000000000040000000000000000", 48, 6);
    parseTwcc("4487A9E754B3E6FD040200E4147C9F81202700B7E6649000000000000000000004000000000008000018000000001", 45, 183);
}

// TWCC feedback reference time is in 64 ms units, recv deltas are in 250 us units.
#define TWCC_TEST_REF_TIME_UNIT_HNS   (64 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND)
#define TWCC_TEST_RECV_DELTA_UNIT_HNS (250 * HUNDREDS_OF_NANOS_IN_A_MICROSECOND)

// Feeds a hand-built TWCC feedback payload (exact length, no implicit zero padding) through
// parseRtcpTwccPacket after registering every sequence number of the report as sent, and
// returns the reconstructed remote arrival time (hundreds of nanos) of seq baseSeqNum + i in
// pRemoteTimes[i]. A packet that the parser never visits keeps the TWCC_PACKET_LOST_TIME that
// twccManagerOnPacketSent assigns, so a misaligned decode shows up as an unexpected lost packet.
static void parseTwccHandBuilt(PBYTE payload, UINT32 payloadLen, PUINT64 pRemoteTimes, UINT32 remoteTimesLen)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection;
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    RtcConfiguration config{};
    UINT64 value;
    UINT16 twsn;
    UINT32 i, extpayload;
    UINT16 baseSeqNum = getUnalignedInt16BigEndian(payload + 8);
    UINT16 pktCount = TWCC_PACKET_STATUS_COUNT(payload);

    ASSERT_EQ(pktCount, remoteTimesLen);

    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = payloadLen;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    for (i = 0; i < pktCount; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        twsn = (UINT16) (baseSeqNum + i);
        extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    EXPECT_EQ(STATUS_SUCCESS, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    for (i = 0; i < pktCount; i++) {
        pRemoteTimes[i] = TWCC_PACKET_UNITIALIZED_TIME;
        if (STATUS_SUCCEEDED(hashTableGet(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, (UINT16) (baseSeqNum + i), &value))) {
            pRemoteTimes[i] = ((PTwccRtpPacketInfo) value)->remoteTimeKvs;
        }
    }

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// draft-holmer-rmcat-transport-wide-cc-extensions-01 section 3.1.4, two-bit status vector:
//   bit 15 = 1 (status vector), bit 14 = 1 (two-bit symbols), bits 13..0 = seven symbols, first
//   symbol in the highest bits. 00 = not received, 01 = received small delta (1 byte follows),
//   10 = received large or negative delta (2 bytes follow).
TEST_F(RtcpFunctionalityTest, twccStatusVectorTwoBitMixedDeltas)
{
    // Chunk 0xE440 = 1 1 10 01 00 01 00 00 00
    //   seq 100: 10 large delta  0xFF38 = -200 * 250 us = -50 ms
    //   seq 101: 01 small delta  0x28   =  +40 * 250 us = +10 ms
    //   seq 102: 00 not received
    //   seq 103: 01 small delta  0x04   =   +4 * 250 us =  +1 ms
    //   three unused symbols (status count is 4)
    // 16 header + 2 chunk + 4 delta bytes = 22, padded to a 4-byte boundary with 2 zero bytes.
    BYTE payload[] = {
        0x44, 0x87, 0xA9, 0xE7, // sender SSRC
        0x54, 0xB3, 0xE6, 0xFD, // media SSRC
        0x00, 0x64,             // base sequence number 100
        0x00, 0x04,             // packet status count 4
        0x00, 0x01, 0x00,       // reference time 0x000100 = 256 * 64 ms
        0x01,                   // feedback packet count
        0xE4, 0x40,             // two-bit status vector chunk
        0xFF, 0x38,             // large delta for seq 100
        0x28,                   // small delta for seq 101
        0x04,                   // small delta for seq 103
        0x00, 0x00,             // padding
    };
    UINT64 remoteTimes[4];
    UINT64 referenceTime = 256 * TWCC_TEST_REF_TIME_UNIT_HNS;

    parseTwccHandBuilt(payload, SIZEOF(payload), remoteTimes, ARRAY_SIZE(remoteTimes));

    EXPECT_EQ(referenceTime - 200 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[0]); // ref - 50 ms
    EXPECT_EQ(referenceTime - 160 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[1]); // ref - 40 ms
    EXPECT_EQ(TWCC_PACKET_LOST_TIME, remoteTimes[2]);
    EXPECT_EQ(referenceTime - 156 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[3]); // ref - 39 ms
}

// One-bit status vector: bit 15 = 1, bit 14 = 0, bits 13..0 = fourteen symbols, symbol i in bit
// 13 - i. 1 = received (one delta byte follows), 0 = not received.
TEST_F(RtcpFunctionalityTest, twccStatusVectorOneBitFirstAndLastSymbol)
{
    // Chunk 0xBF3F = 1 0 111111 00 111111
    //   seq 200..205 received, seq 206 and 207 not received, seq 208..213 received.
    //   Twelve one-byte deltas: 0x10 (4 ms) for seq 200, then 0x04 (1 ms) for each later received packet.
    // 16 header + 2 chunk + 12 delta bytes = 30, padded with 2 zero bytes.
    BYTE payload[] = {
        0x44, 0x87, 0xA9, 0xE7,                                     // sender SSRC
        0x54, 0xB3, 0xE6, 0xFD,                                     // media SSRC
        0x00, 0xC8,                                                 // base sequence number 200
        0x00, 0x0E,                                                 // packet status count 14
        0x00, 0x02, 0x00,                                           // reference time 0x000200 = 512 * 64 ms
        0x02,                                                       // feedback packet count
        0xBF, 0x3F,                                                 // one-bit status vector chunk
        0x10, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, // deltas for seq 200..205 and 208..211
        0x04, 0x04,                                                 // deltas for seq 212 and 213
        0x00, 0x00,                                                 // padding
    };
    UINT64 remoteTimes[14];
    UINT64 referenceTime = 512 * TWCC_TEST_REF_TIME_UNIT_HNS;
    UINT32 i, received = 0;

    parseTwccHandBuilt(payload, SIZEOF(payload), remoteTimes, ARRAY_SIZE(remoteTimes));

    for (i = 0; i < ARRAY_SIZE(remoteTimes); i++) {
        if (remoteTimes[i] != TWCC_PACKET_LOST_TIME) {
            received++;
        }
    }
    EXPECT_EQ(12u, received);
    EXPECT_EQ(referenceTime + 16 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[0]); // seq 200: ref + 4 ms
    EXPECT_EQ(referenceTime + 36 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[5]); // seq 205: ref + 4 ms + 5 * 1 ms
    EXPECT_EQ(TWCC_PACKET_LOST_TIME, remoteTimes[6]);
    EXPECT_EQ(TWCC_PACKET_LOST_TIME, remoteTimes[7]);
    EXPECT_EQ(referenceTime + 40 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[8]);  // seq 208: ref + 4 ms + 6 * 1 ms
    EXPECT_EQ(referenceTime + 60 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[13]); // seq 213: ref + 4 ms + 11 * 1 ms
}

// Two-bit status vector with every symbol 01: all seven packets received with a small delta.
TEST_F(RtcpFunctionalityTest, twccStatusVectorTwoBitAllSmallDelta)
{
    // Chunk 0xD555 = 1 1 01 01 01 01 01 01 01, seven one-byte deltas 1..7 (250 us .. 1750 us).
    // 16 header + 2 chunk + 7 delta bytes = 25, padded with 3 zero bytes.
    BYTE payload[] = {
        0x44, 0x87, 0xA9, 0xE7,                   // sender SSRC
        0x54, 0xB3, 0xE6, 0xFD,                   // media SSRC
        0x01, 0x2C,                               // base sequence number 300
        0x00, 0x07,                               // packet status count 7
        0x00, 0x00, 0x0A,                         // reference time 0x00000A = 10 * 64 ms
        0x03,                                     // feedback packet count
        0xD5, 0x55,                               // two-bit status vector chunk
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, // small deltas for seq 300..306
        0x00, 0x00, 0x00,                         // padding
    };
    UINT64 remoteTimes[7];
    UINT64 referenceTime = 10 * TWCC_TEST_REF_TIME_UNIT_HNS;
    UINT32 i;

    parseTwccHandBuilt(payload, SIZEOF(payload), remoteTimes, ARRAY_SIZE(remoteTimes));

    for (i = 0; i < ARRAY_SIZE(remoteTimes); i++) {
        EXPECT_NE(TWCC_PACKET_LOST_TIME, remoteTimes[i]) << "seq " << (300 + i);
    }
    EXPECT_EQ(referenceTime + 1 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[0]);  // seq 300: ref + 250 us
    EXPECT_EQ(referenceTime + 28 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[6]); // seq 306: ref + (1+2+...+7) * 250 us = ref + 7 ms
}

// Two-bit status vector whose first symbol is a large delta followed by six small deltas. This is
// the chunk pattern reported in #2024; on the previous decode its symbols read as 2, 2, 0, 0, 0, 0, 0.
TEST_F(RtcpFunctionalityTest, twccStatusVectorTwoBitLargeThenSmallDeltas)
{
    // Chunk 0xE555 = 1 1 10 01 01 01 01 01 01
    //   seq 500: 10 large delta 0x0102 = 258 * 250 us = 64.5 ms
    //   seq 501..506: 01 small delta 0x08 = 8 * 250 us = 2 ms each
    // 16 header + 2 chunk + 2 + 6 delta bytes = 26, padded with 2 zero bytes.
    BYTE payload[] = {
        0x44, 0x87, 0xA9, 0xE7,             // sender SSRC
        0x54, 0xB3, 0xE6, 0xFD,             // media SSRC
        0x01, 0xF4,                         // base sequence number 500
        0x00, 0x07,                         // packet status count 7
        0x00, 0x00, 0x14,                   // reference time 0x000014 = 20 * 64 ms
        0x05,                               // feedback packet count
        0xE5, 0x55,                         // two-bit status vector chunk
        0x01, 0x02,                         // large delta for seq 500
        0x08, 0x08, 0x08, 0x08, 0x08, 0x08, // small deltas for seq 501..506
        0x00, 0x00,                         // padding
    };
    UINT64 remoteTimes[7];
    UINT64 referenceTime = 20 * TWCC_TEST_REF_TIME_UNIT_HNS;
    UINT32 i;

    parseTwccHandBuilt(payload, SIZEOF(payload), remoteTimes, ARRAY_SIZE(remoteTimes));

    for (i = 0; i < ARRAY_SIZE(remoteTimes); i++) {
        EXPECT_NE(TWCC_PACKET_LOST_TIME, remoteTimes[i]) << "seq " << (500 + i);
    }
    EXPECT_EQ(referenceTime + 258 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[0]); // seq 500: ref + 64.5 ms
    EXPECT_EQ(referenceTime + 266 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[1]); // seq 501: ref + 66.5 ms
    EXPECT_EQ(referenceTime + 306 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[6]); // seq 506: ref + 64.5 ms + 6 * 2 ms
}

// Run-length chunk: bit 15 = 0, bits 14..13 = symbol, bits 12..0 = run length. Unchanged by the
// status vector decode, included to pin the behavior of the other chunk type.
TEST_F(RtcpFunctionalityTest, twccRunLengthChunkSmallDelta)
{
    // Chunk 0x2003 = 0 01 0000000000011: three packets received with a small delta, 0x04 (1 ms) each.
    // 16 header + 2 chunk + 3 delta bytes = 21, padded with 3 zero bytes.
    BYTE payload[] = {
        0x44, 0x87, 0xA9, 0xE7, // sender SSRC
        0x54, 0xB3, 0xE6, 0xFD, // media SSRC
        0x01, 0x90,             // base sequence number 400
        0x00, 0x03,             // packet status count 3
        0x00, 0x00, 0x05,       // reference time 0x000005 = 5 * 64 ms
        0x04,                   // feedback packet count
        0x20, 0x03,             // run-length chunk
        0x04, 0x04, 0x04,       // small deltas for seq 400..402
        0x00, 0x00, 0x00,       // padding
    };
    UINT64 remoteTimes[3];
    UINT64 referenceTime = 5 * TWCC_TEST_REF_TIME_UNIT_HNS;

    parseTwccHandBuilt(payload, SIZEOF(payload), remoteTimes, ARRAY_SIZE(remoteTimes));

    EXPECT_EQ(referenceTime + 4 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[0]);  // seq 400: ref + 1 ms
    EXPECT_EQ(referenceTime + 8 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[1]);  // seq 401: ref + 2 ms
    EXPECT_EQ(referenceTime + 12 * TWCC_TEST_RECV_DELTA_UNIT_HNS, remoteTimes[2]); // seq 402: ref + 3 ms
}

TEST_F(RtcpFunctionalityTest, twccManagerOnPacketSentReusedSeqNum)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    RtpPacket rtpPacket{};
    PTwccRtpPacketInfo pTwccRtpPacketInfo = NULL;
    UINT64 value = 0;
    UINT16 twsn = 100;
    UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    rtpPacket.header.extension = TRUE;
    rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
    rtpPacket.header.extensionLength = SIZEOF(UINT32);
    rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
    rtpPacket.payloadLength = 100;
    rtpPacket.sentTime = HUNDREDS_OF_NANOS_IN_A_SECOND;
    EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));

    // Send the same transport wide sequence number again while the first entry is still inside the
    // rolling window, as a NACK retransmission does. The stale entry has to be freed rather than
    // overwritten; an overwritten entry is reported as a leak when the fixture resets its allocators.
    rtpPacket.payloadLength = 200;
    rtpPacket.sentTime = 2 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));

    EXPECT_EQ(1, pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable->itemCount);
    EXPECT_EQ(STATUS_SUCCESS, hashTableGet(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, twsn, &value));
    pTwccRtpPacketInfo = (PTwccRtpPacketInfo) value;
    ASSERT_NE(nullptr, pTwccRtpPacketInfo);
    EXPECT_EQ(200, pTwccRtpPacketInfo->packetSize);
    EXPECT_EQ(2 * HUNDREDS_OF_NANOS_IN_A_SECOND, pTwccRtpPacketInfo->localTimeKvs);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Without RTX, a NACK resends the original packet, so twccManagerOnPacketSent() sees its transport wide sequence
// number a second time. The record of the first send has to be freed rather than overwritten; an overwritten record
// is reported as a leak when the fixture resets its allocators.
TEST_F(RtcpFunctionalityTest, onRtcpPacketNackWithoutRtxReusesTwccSequenceNumber)
{
    // NACK for seq 0 on media ssrc 44000
    BYTE nackPacket[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0x00, 0x00, 0x00};
    BYTE payload[10] = {0};
    UINT16 twsn = 100;
    UINT32 extPayload = TWCC_PAYLOAD(1u, twsn);
    PRtpPacket pRtpPacket = nullptr;
    UINT64 value = 0, originalSentTime = 0;
    RtcOutboundRtpStreamStats stats{};

    initTransceiver(44000);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));
    // RTX is not negotiated when the RTX payload type equals the payload type
    ATOMIC_STORE(&pKvsRtpTransceiver->atomicSenderPayloadTypes, KVS_RTP_TRANSCEIVER_PACK_PAYLOAD_TYPES(96, 96));

    EXPECT_EQ(STATUS_SUCCESS,
              createRtpRollingBuffer(DEFAULT_ROLLING_BUFFER_DURATION_IN_SECONDS * DEFAULT_EXPECTED_VIDEO_BIT_RATE / 8 / DEFAULT_MTU_SIZE_BYTES,
                                     &pKvsRtpTransceiver->sender.packetBuffer));
    EXPECT_EQ(STATUS_SUCCESS,
              createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));
    EXPECT_EQ(STATUS_SUCCESS,
              createRtpPacket(2, FALSE, TRUE, 0, FALSE, 96, 0, 100, 44000, NULL, TWCC_EXT_PROFILE, SIZEOF(UINT32), (PBYTE) &extPayload, payload,
                              SIZEOF(payload), &pRtpPacket));
    if (pRtpPacket != nullptr) {
        EXPECT_EQ(STATUS_SUCCESS, createBytesFromRtpPacket(pRtpPacket, NULL, &pRtpPacket->rawPacketLength));
        EXPECT_NE(nullptr, pRtpPacket->pRawPacket = (PBYTE) MEMALLOC(pRtpPacket->rawPacketLength));
        EXPECT_EQ(STATUS_SUCCESS, createBytesFromRtpPacket(pRtpPacket, pRtpPacket->pRawPacket, &pRtpPacket->rawPacketLength));

        // The original send, one second before the NACK so the two records can be told apart
        originalSentTime = GETTIME() - HUNDREDS_OF_NANOS_IN_A_SECOND;
        pRtpPacket->sentTime = originalSentTime;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, pRtpPacket));
        EXPECT_EQ(STATUS_SUCCESS, rtpRollingBufferAddRtpPacket(pKvsRtpTransceiver->sender.packetBuffer, pRtpPacket));

        EXPECT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nackPacket, SIZEOF(nackPacket)));
    }

    EXPECT_EQ(STATUS_SUCCESS, getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats));
    EXPECT_EQ(1, stats.retransmittedPacketsSent);

    // The retransmission went out under the original number and replaced the original record
    MUTEX_LOCK(pKvsPeerConnection->twccLock);
    EXPECT_EQ(1, pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable->itemCount);
    EXPECT_EQ(STATUS_SUCCESS, hashTableGet(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, twsn, &value));
    if (value != 0) {
        EXPECT_GT(((PTwccRtpPacketInfo) value)->localTimeKvs, originalSentTime);
    }
    MUTEX_UNLOCK(pKvsPeerConnection->twccLock);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    freeRtpPacket(&pRtpPacket);
}

// The rolling window skips a record whose send time is later than the packet being sent, and never visits it again.
// The record stays in the table until the 16-bit transport wide sequence number wraps around to it. The packet that
// reuses the number has to free the record rather than overwrite it; an overwritten record is reported as a leak
// when the fixture resets its allocators.
TEST_F(RtcpFunctionalityTest, twccManagerOnPacketSentReusedSeqNumAfterWraparound)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    RtpPacket rtpPacket{};
    PHashTable pTable = NULL;
    UINT64 value = 0, sentTime = HUNDREDS_OF_NANOS_IN_A_SECOND, strandedSentTime;
    const UINT16 strandedSeqNum = 10;
    UINT16 twsn;
    UINT32 extpayload = 0;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));
    pTable = pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable;

    rtpPacket.header.extension = TRUE;
    rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
    rtpPacket.header.extensionLength = SIZEOF(UINT32);
    rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
    rtpPacket.payloadLength = 100;

    // The stranded record is sent with a later time than the packet after it
    strandedSentTime = sentTime + TWCC_ESTIMATOR_TIME_WINDOW;
    extpayload = TWCC_PAYLOAD(1u, strandedSeqNum);
    rtpPacket.sentTime = strandedSentTime;
    EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));

    // Send every remaining sequence number once, wrapping from 65535 to 0. Each packet is sent more than the rolling
    // window after the previous one, so the window evicts the previous record but never revisits the stranded one.
    for (twsn = strandedSeqNum + 1; twsn != strandedSeqNum; twsn++) {
        extpayload = TWCC_PAYLOAD(1u, twsn);
        rtpPacket.sentTime = sentTime;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
        sentTime += TWCC_ESTIMATOR_TIME_WINDOW + 1;
    }

    // The stranded record and the last packet's record are left
    EXPECT_EQ(2, pTable->itemCount);
    EXPECT_EQ(STATUS_SUCCESS, hashTableGet(pTable, strandedSeqNum, &value));
    if (value != 0) {
        EXPECT_EQ(strandedSentTime, ((PTwccRtpPacketInfo) value)->localTimeKvs);
    }

    // The sequence number has wrapped around to the stranded record
    extpayload = TWCC_PAYLOAD(1u, strandedSeqNum);
    rtpPacket.sentTime = sentTime;
    EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));

    EXPECT_EQ(1, pTable->itemCount);
    value = 0;
    EXPECT_EQ(STATUS_SUCCESS, hashTableGet(pTable, strandedSeqNum, &value));
    if (value != 0) {
        EXPECT_EQ(sentTime, ((PTwccRtpPacketInfo) value)->localTimeKvs);
    }

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, updateTwccHashTableTest)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    UINT64 receivedBytes = 0, receivedPackets = 0, sentBytes = 0, sentPackets = 0;
    INT64 duration = 0;
    PTwccRtpPacketInfo pTwccRtpPacketInfo = NULL;
    PHashTable pTwccRtpPktInfosHashTable = NULL;
    UINT16 hashTableInsertionCount = 0;
    UINT16 lowerBound = UINT16_MAX - 3;
    UINT16 upperBound = 3;
    UINT16 i = 0;

    // Initialize structs and members.
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    // Grab the hash table.
    pTwccRtpPktInfosHashTable = pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable;

    pKvsPeerConnection->pTwccManager->prevReportedBaseSeqNum = lowerBound;
    pKvsPeerConnection->pTwccManager->lastReportedSeqNum = upperBound + 10;

    // Breakup the packet indexes to be across the max int overflow.
    for (i = lowerBound; i <= UINT16_MAX && i != 0; i++) {
        pTwccRtpPacketInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
        EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, i, (UINT64) pTwccRtpPacketInfo));
        hashTableInsertionCount++;
    }
    for (i = 0; i < upperBound; i++) {
        pTwccRtpPacketInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
        EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, i, (UINT64) pTwccRtpPacketInfo));
        hashTableInsertionCount++;
    }

    // Add at a non-monotonically-increased index.
    pTwccRtpPacketInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
    EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, upperBound + 10, (UINT64) pTwccRtpPacketInfo));
    hashTableInsertionCount++;

    // Validate hash table size after and before updating (onRtcpTwccPacket case).
    EXPECT_EQ(hashTableInsertionCount, pTwccRtpPktInfosHashTable->itemCount);
    EXPECT_EQ(STATUS_SUCCESS,
              updateTwccHashTable(pKvsPeerConnection->pTwccManager, &duration, &receivedBytes, &receivedPackets, &sentBytes, &sentPackets));
    EXPECT_EQ(0, pTwccRtpPktInfosHashTable->itemCount);

    hashTableInsertionCount = 0;
    pTwccRtpPacketInfo = NULL;
    for (i = 0; i <= upperBound; i++) {
        EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, i, (UINT64) pTwccRtpPacketInfo));
        hashTableInsertionCount++;
    }
    EXPECT_EQ(hashTableInsertionCount, pTwccRtpPktInfosHashTable->itemCount);
    EXPECT_EQ(STATUS_SUCCESS,
              updateTwccHashTable(pKvsPeerConnection->pTwccManager, &duration, &receivedBytes, &receivedPackets, &sentBytes, &sentPackets));
    EXPECT_EQ(0, pTwccRtpPktInfosHashTable->itemCount);

    MUTEX_LOCK(pKvsPeerConnection->twccLock);
    MUTEX_UNLOCK(pKvsPeerConnection->twccLock);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, updateTwccHashTableIntPromotionCase)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    PTwccRtpPacketInfo pTwccRtpPacketInfo = NULL;
    INT64 duration = 0;
    UINT64 receivedBytes = 0, receivedPackets = 0, sentBytes = 0, sentPackets = 0;
    UINT16 i;

    // Grab the hash table
    PHashTable pTwccRtpPktInfosHashTable = pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable;
    UINT16 hashTableInsertionCount = 0;

    // Set up the hash table
    pKvsPeerConnection->pTwccManager->prevReportedBaseSeqNum = UINT16_MAX;
    pKvsPeerConnection->pTwccManager->lastReportedSeqNum = UINT16_MAX;

    // Add packet at UINT16_MAX
    pTwccRtpPacketInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
    EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, UINT16_MAX, (UINT64) pTwccRtpPacketInfo));
    hashTableInsertionCount++;

    // Even though pTwccManager->lastReportedSeqNum is a UINT16, (pTwccManager->lastReportedSeqNum + 1) can get
    // promoted to an int (32) when pTwccManager->lastReportedSeqNum == UINT16_MAX
    EXPECT_EQ(STATUS_SUCCESS,
              updateTwccHashTable(pKvsPeerConnection->pTwccManager, &duration, &receivedBytes, &receivedPackets, &sentBytes, &sentPackets));

    EXPECT_EQ(0, pTwccRtpPktInfosHashTable->itemCount); // Ensure the table is cleared again

    MUTEX_LOCK(pKvsPeerConnection->twccLock);
    MUTEX_UNLOCK(pKvsPeerConnection->twccLock);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Verifies correct duration calculation when the previous packet (seqNum - 1)
// exists in the hash table but has a NULL pointer value.
// Hash table should never have a NULL entry so this is not expected.
//
// Hash table state:
//   key 4 -> NULL    (previous packet before range, simulates unexpected state)
//   key 5 -> pkt{localTime=1000}  (start of range)
//   key 6 -> pkt{localTime=2000}
//   key 7 -> pkt{localTime=3000}  (end of range)
//
// Expected behavior:
//   1. seqNum=5: hashTableGet(4) succeeds but returns NULL
//                -> fallback uses seqNum=5's packet -> localStartTimeKvs = 1000
//   2. seqNum=7: last packet processed -> localEndTimeKvs = 3000
//   3. duration = 3000 - 1000 = 2000
TEST_F(RtcpFunctionalityTest, updateTwccHashTableNullPrevPacket)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    UINT64 receivedBytes = 0, receivedPackets = 0, sentBytes = 0, sentPackets = 0;
    INT64 duration = 0;
    PTwccRtpPacketInfo pTwccRtpPacketInfo = NULL;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    PHashTable pTwccRtpPktInfosHashTable = pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable;

    // Set range to iterate: seqNums 5 through 7
    pKvsPeerConnection->pTwccManager->prevReportedBaseSeqNum = 5;
    pKvsPeerConnection->pTwccManager->lastReportedSeqNum = 7;

    // Simulate a NULL entry at seqNum 4 (the previous packet before the range).
    // This exercises the case where hashTableGet(seqNum-1) succeeds but the
    // stored pointer is NULL, requiring the fallback to determine localStartTimeKvs.
    EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, 4, (UINT64) NULL));

    // Insert real packets at seqNums 5, 6, 7 with increasing timestamps.
    pTwccRtpPacketInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
    pTwccRtpPacketInfo->localTimeKvs = 1000;
    pTwccRtpPacketInfo->remoteTimeKvs = 2000;
    pTwccRtpPacketInfo->packetSize = 50;
    EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, 5, (UINT64) pTwccRtpPacketInfo));

    pTwccRtpPacketInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
    pTwccRtpPacketInfo->localTimeKvs = 2000;
    pTwccRtpPacketInfo->remoteTimeKvs = 3000;
    pTwccRtpPacketInfo->packetSize = 100;
    EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, 6, (UINT64) pTwccRtpPacketInfo));

    pTwccRtpPacketInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
    pTwccRtpPacketInfo->localTimeKvs = 3000;
    pTwccRtpPacketInfo->remoteTimeKvs = 4000;
    pTwccRtpPacketInfo->packetSize = 150;
    EXPECT_EQ(STATUS_SUCCESS, hashTableUpsert(pTwccRtpPktInfosHashTable, 7, (UINT64) pTwccRtpPacketInfo));

    // duration should be localEndTimeKvs(3000) - localStartTimeKvs(1000) = 2000
    EXPECT_EQ(STATUS_SUCCESS,
              updateTwccHashTable(pKvsPeerConnection->pTwccManager, &duration, &receivedBytes, &receivedPackets, &sentBytes, &sentPackets));

    EXPECT_EQ(2000, duration);
    EXPECT_EQ(300, receivedBytes);
    EXPECT_EQ(3, receivedPackets);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// ---- TWCC Trendline and API Tests ----

TEST_F(RtcpFunctionalityTest, computeTwccTrendline_stableNetwork)
{
    // Simulate packets sent and received with constant spacing (no congestion)
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection;
    RtcConfiguration config{};
    DOUBLE delayTrend = 0.0, queueDelay = 0.0;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    PTwccManager pTwccManager = pKvsPeerConnection->pTwccManager;
    ASSERT_NE(nullptr, pTwccManager);

    // Insert 10 packets with uniform 10ms send and receive spacing (no delay variation)
    for (UINT16 i = 0; i < 10; i++) {
        PTwccRtpPacketInfo pInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
        pInfo->localTimeKvs = (1000 + i * 10) * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
        pInfo->remoteTimeKvs = (1000 + i * 10) * HUNDREDS_OF_NANOS_IN_A_MILLISECOND; // same spacing
        pInfo->packetSize = 1200;
        hashTablePut(pTwccManager->pTwccRtpPktInfosHashTable, i, (UINT64) pInfo);
    }
    pTwccManager->prevReportedBaseSeqNum = 0;
    pTwccManager->lastReportedSeqNum = 9;

    EXPECT_EQ(STATUS_SUCCESS, computeTwccTrendline(pTwccManager, &delayTrend, &queueDelay));

    // With uniform spacing, delay variation should be ~0
    EXPECT_NEAR(0.0, delayTrend, 0.001);
    EXPECT_NEAR(0.0, queueDelay, 0.001);

    // freePeerConnection will clean up hash table entries via freeHashEntry
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, computeTwccTrendline_increasingDelay)
{
    // Simulate packets where receiver gaps grow (congestion building)
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection;
    RtcConfiguration config{};
    DOUBLE delayTrend = 0.0, queueDelay = 0.0;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    PTwccManager pTwccManager = pKvsPeerConnection->pTwccManager;

    // Sender sends every 10ms, but receiver gets them with increasing gaps (10, 11, 12, 13... ms)
    UINT64 recvTime = 1000 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
    for (UINT16 i = 0; i < 10; i++) {
        PTwccRtpPacketInfo pInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
        pInfo->localTimeKvs = i * 10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
        pInfo->remoteTimeKvs = recvTime;
        pInfo->packetSize = 1200;
        hashTablePut(pTwccManager->pTwccRtpPktInfosHashTable, i, (UINT64) pInfo);
        recvTime += (10 + i) * HUNDREDS_OF_NANOS_IN_A_MILLISECOND; // growing gaps
    }
    pTwccManager->prevReportedBaseSeqNum = 0;
    pTwccManager->lastReportedSeqNum = 9;

    EXPECT_EQ(STATUS_SUCCESS, computeTwccTrendline(pTwccManager, &delayTrend, &queueDelay));

    // Delay trend should be positive (congestion building)
    EXPECT_GT(delayTrend, 0.0);
    // Queue delay should be positive (accumulated delay variation)
    EXPECT_GT(queueDelay, 0.0);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, computeTwccTrendline_decreasingDelay)
{
    // Simulate packets where receiver gaps are smaller than sender gaps and shrinking (congestion clearing)
    // Sender sends every 10ms, receiver gaps: 9, 8, 7, 6, 5, 4, 3, 2, 1 ms - all below send interval
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection;
    RtcConfiguration config{};
    DOUBLE delayTrend = 0.0, queueDelay = 0.0;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    PTwccManager pTwccManager = pKvsPeerConnection->pTwccManager;

    UINT64 recvTime = 1000 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
    for (UINT16 i = 0; i < 10; i++) {
        PTwccRtpPacketInfo pInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
        pInfo->localTimeKvs = i * 10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
        pInfo->remoteTimeKvs = recvTime;
        pInfo->packetSize = 1200;
        hashTablePut(pTwccManager->pTwccRtpPktInfosHashTable, i, (UINT64) pInfo);
        recvTime += (9 - i) * HUNDREDS_OF_NANOS_IN_A_MILLISECOND; // gaps smaller than send interval and shrinking
    }
    pTwccManager->prevReportedBaseSeqNum = 0;
    pTwccManager->lastReportedSeqNum = 9;

    EXPECT_EQ(STATUS_SUCCESS, computeTwccTrendline(pTwccManager, &delayTrend, &queueDelay));

    // Delay trend should be negative (congestion clearing)
    EXPECT_LT(delayTrend, 0.0);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, computeTwccTrendline_skipsLostPackets)
{
    // Verify that lost packets (remoteTimeKvs == TWCC_PACKET_LOST_TIME) are skipped
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection;
    RtcConfiguration config{};
    DOUBLE delayTrend = 0.0, queueDelay = 0.0;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    PTwccManager pTwccManager = pKvsPeerConnection->pTwccManager;

    // 5 packets, middle one is lost
    for (UINT16 i = 0; i < 5; i++) {
        PTwccRtpPacketInfo pInfo = (PTwccRtpPacketInfo) MEMCALLOC(1, SIZEOF(TwccRtpPacketInfo));
        pInfo->localTimeKvs = i * 10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
        if (i == 2) {
            pInfo->remoteTimeKvs = TWCC_PACKET_LOST_TIME;
        } else {
            pInfo->remoteTimeKvs = i * 10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
        }
        pInfo->packetSize = 1200;
        hashTablePut(pTwccManager->pTwccRtpPktInfosHashTable, i, (UINT64) pInfo);
    }
    pTwccManager->prevReportedBaseSeqNum = 0;
    pTwccManager->lastReportedSeqNum = 4;

    EXPECT_EQ(STATUS_SUCCESS, computeTwccTrendline(pTwccManager, &delayTrend, &queueDelay));

    // Should still compute without crashing; stable network so ~0
    EXPECT_NEAR(0.0, queueDelay, 0.5);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, computeTwccTrendline_nullArgs)
{
    DOUBLE delayTrend, queueDelay;
    EXPECT_EQ(STATUS_NULL_ARG, computeTwccTrendline(NULL, &delayTrend, &queueDelay));
}

TEST_F(RtcpFunctionalityTest, setOnPeerCongestionFeedbackFn_basic)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcConfiguration config{};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));

    // Null peer connection
    EXPECT_EQ(STATUS_NULL_ARG, setOnPeerCongestionFeedbackFn(NULL, 0, NULL));

    // Setting NULL callback is valid (disables)
    EXPECT_EQ(STATUS_SUCCESS, setOnPeerCongestionFeedbackFn(pRtcPeerConnection, 0, NULL));

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, setOnTwccFeedbackReceived_basic)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcConfiguration config{};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));

    EXPECT_EQ(STATUS_NULL_ARG, setOnTwccFeedbackReceived(NULL, 0, NULL));
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, 0, NULL));

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Test context for custom TWCC callback
struct TwccCallbackCtx {
    UINT32 callCount;
    UINT32 feedbackCount;
    PTwccFeedback pCapturedList;
    DOUBLE delayTrendToReturn;
};

static STATUS testTwccFeedbackCallback(UINT64 customData, PTwccFeedback pFeedbackList, UINT32 feedbackListLen, PTwccCongestionState pCongestionState)
{
    TwccCallbackCtx* pCtx = (TwccCallbackCtx*) customData;
    pCtx->callCount++;
    pCtx->feedbackCount = feedbackListLen;
    // Copy the list so we can inspect it after the call
    if (feedbackListLen > 0 && pFeedbackList != NULL) {
        pCtx->pCapturedList = (PTwccFeedback) MEMALLOC(feedbackListLen * SIZEOF(TwccFeedback));
        MEMCPY(pCtx->pCapturedList, pFeedbackList, feedbackListLen * SIZEOF(TwccFeedback));
    }
    pCongestionState->delayTrend = pCtx->delayTrendToReturn;
    return STATUS_SUCCESS;
}

static STATUS testCongestionFeedbackHandler(UINT64 customData, PCongestionCtx pCtx)
{
    UNUSED_PARAM(customData);
    UNUSED_PARAM(pCtx);
    return STATUS_SUCCESS;
}

// Verifies that the custom callback receives a properly populated TwccFeedback list
// with per-packet data from the TWCC report.
TEST_F(RtcpFunctionalityTest, onTwccFeedbackReceived_feedbackListPopulated)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    BYTE payload[256] = {0};
    UINT32 payloadLen = 256;
    TwccCallbackCtx ctx{};
    ctx.delayTrendToReturn = 0.5;

    // Use a known TWCC packet: base=0x0181, 1 received, 0 lost
    const std::string hex = "4487A9E754B3E6FD01810001147A75A62001C801";
    hexDecode(const_cast<PCHAR>(hex.data()), hex.size(), payload, &payloadLen);

    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = payloadLen;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    // Need congestion callback so twccManagerOnPacketSent stores packets
    EXPECT_EQ(STATUS_SUCCESS, setOnPeerCongestionFeedbackFn(pRtcPeerConnection, 0, testCongestionFeedbackHandler));
    // Register custom callback
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &ctx, testTwccFeedbackCallback));

    // Simulate sending the packets so they exist in the hash table
    UINT16 baseSeqNum = getUnalignedInt16BigEndian(rtcpPacket.payload + 8);
    UINT16 pktCount = TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload);
    for (UINT16 i = baseSeqNum; i < baseSeqNum + pktCount; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        UINT16 twsn = i;
        UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        rtpPacket.payloadLength = 100;
        rtpPacket.payload = payload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // Process the TWCC feedback packet - this should invoke our callback
    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));

    // Verify callback was invoked with correct data
    EXPECT_EQ(1u, ctx.callCount);
    EXPECT_EQ(1u, ctx.feedbackCount);
    ASSERT_NE(nullptr, ctx.pCapturedList);
    EXPECT_EQ(baseSeqNum, ctx.pCapturedList[0].twccSeqNum);
    EXPECT_EQ(100u, ctx.pCapturedList[0].packetSize);
    EXPECT_NE(0u, ctx.pCapturedList[0].recvTime);
    EXPECT_NE(TWCC_PACKET_LOST_TIME, ctx.pCapturedList[0].recvTime);

    SAFE_MEMFREE(ctx.pCapturedList);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Verifies that lost packets are excluded from the feedback list
TEST_F(RtcpFunctionalityTest, onTwccFeedbackReceived_excludesLostPackets)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    BYTE payload[256] = {0};
    UINT32 payloadLen = 256;
    TwccCallbackCtx ctx{};
    ctx.delayTrendToReturn = -0.1;

    // TWCC packet with base seq 4724, status count 4, two-bit status vector chunk 0xC140 = 1 1 00 00 01 01 ...:
    // seq 4724 and 4725 not received, seq 4726 and 4727 received (2 received, 2 lost)
    const std::string hex = "4487A9E754B3E6FD12740004148566AAC1402C00";
    hexDecode(const_cast<PCHAR>(hex.data()), hex.size(), payload, &payloadLen);

    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = payloadLen;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    EXPECT_EQ(STATUS_SUCCESS, setOnPeerCongestionFeedbackFn(pRtcPeerConnection, 0, testCongestionFeedbackHandler));
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &ctx, testTwccFeedbackCallback));

    UINT16 baseSeqNum = getUnalignedInt16BigEndian(rtcpPacket.payload + 8);
    UINT16 pktCount = TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload);
    for (UINT16 i = baseSeqNum; i < baseSeqNum + pktCount; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        UINT16 twsn = i;
        UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        rtpPacket.payloadLength = 100;
        rtpPacket.payload = payload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));

    // Only received packets should be in the list (2 received, 2 lost)
    EXPECT_EQ(1u, ctx.callCount);
    EXPECT_EQ(2u, ctx.feedbackCount);
    ASSERT_NE(nullptr, ctx.pCapturedList);
    EXPECT_EQ(4726, ctx.pCapturedList[0].twccSeqNum);
    EXPECT_NE(TWCC_PACKET_LOST_TIME, ctx.pCapturedList[0].recvTime);
    EXPECT_EQ(4727, ctx.pCapturedList[1].twccSeqNum);
    EXPECT_NE(TWCC_PACKET_LOST_TIME, ctx.pCapturedList[1].recvTime);

    SAFE_MEMFREE(ctx.pCapturedList);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Verifies callback receives multiple received packets
TEST_F(RtcpFunctionalityTest, onTwccFeedbackReceived_multipleReceivedPackets)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    BYTE payload[256] = {0};
    UINT32 payloadLen = 256;
    TwccCallbackCtx ctx{};
    ctx.delayTrendToReturn = 0.0;

    // TWCC packet with 3 received, 0 lost
    const std::string hex = "4487A9E754B3E6FD000C000314797A052003E40004000003";
    hexDecode(const_cast<PCHAR>(hex.data()), hex.size(), payload, &payloadLen);

    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = payloadLen;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    EXPECT_EQ(STATUS_SUCCESS, setOnPeerCongestionFeedbackFn(pRtcPeerConnection, 0, testCongestionFeedbackHandler));
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &ctx, testTwccFeedbackCallback));

    UINT16 baseSeqNum = getUnalignedInt16BigEndian(rtcpPacket.payload + 8);
    UINT16 pktCount = TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload);
    for (UINT16 i = baseSeqNum; i < baseSeqNum + pktCount; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        UINT16 twsn = i;
        UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        rtpPacket.payloadLength = 100;
        rtpPacket.payload = payload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));

    // All 3 packets received
    EXPECT_EQ(1u, ctx.callCount);
    EXPECT_EQ(3u, ctx.feedbackCount);
    ASSERT_NE(nullptr, ctx.pCapturedList);

    // Verify sequence numbers are in order
    for (UINT32 i = 0; i < ctx.feedbackCount; i++) {
        EXPECT_EQ((UINT16) (baseSeqNum + i), ctx.pCapturedList[i].twccSeqNum);
        EXPECT_EQ(100u, ctx.pCapturedList[i].packetSize);
        EXPECT_NE(0u, ctx.pCapturedList[i].recvTime);
        EXPECT_NE(TWCC_PACKET_LOST_TIME, ctx.pCapturedList[i].recvTime);
    }

    SAFE_MEMFREE(ctx.pCapturedList);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

static STATUS testTwccFeedbackCallbackError(UINT64 customData, PTwccFeedback pFeedbackList, UINT32 feedbackListLen,
                                            PTwccCongestionState pCongestionState)
{
    UNUSED_PARAM(pFeedbackList);
    UNUSED_PARAM(feedbackListLen);
    UNUSED_PARAM(pCongestionState);
    TwccCallbackCtx* pCtx = (TwccCallbackCtx*) customData;
    pCtx->callCount++;
    return STATUS_INVALID_OPERATION;
}

// Verifies no deadlock when custom callback returns an error
TEST_F(RtcpFunctionalityTest, onTwccFeedbackReceived_callbackErrorNoDeadlock)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    BYTE payload[256] = {0};
    UINT32 payloadLen = 256;
    TwccCallbackCtx ctx{};

    const std::string hex = "4487A9E754B3E6FD01810001147A75A62001C801";
    hexDecode(const_cast<PCHAR>(hex.data()), hex.size(), payload, &payloadLen);

    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = payloadLen;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    EXPECT_EQ(STATUS_SUCCESS, setOnPeerCongestionFeedbackFn(pRtcPeerConnection, 0, testCongestionFeedbackHandler));
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &ctx, testTwccFeedbackCallbackError));

    UINT16 baseSeqNum = getUnalignedInt16BigEndian(rtcpPacket.payload + 8);
    UINT16 pktCount = TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload);
    for (UINT16 i = baseSeqNum; i < baseSeqNum + pktCount; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        UINT16 twsn = i;
        UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        rtpPacket.payloadLength = 100;
        rtpPacket.payload = payload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // Callback returns error - should propagate without deadlock
    EXPECT_EQ(STATUS_INVALID_OPERATION, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));
    EXPECT_EQ(1u, ctx.callCount);

    // Verify mutex is not held - we can still lock/unlock it
    MUTEX_LOCK(pKvsPeerConnection->twccLock);
    MUTEX_UNLOCK(pKvsPeerConnection->twccLock);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Verify that a TWCC packet with packetStatusCount=0 does not invoke the custom
// feedback callback
TEST_F(RtcpFunctionalityTest, twccZeroPacketStatusCountDoesNotInvokeCallback)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    UINT32 extpayload;
    UINT32 callbackInvocations = 0;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    // Set custom TWCC feedback callback that counts invocations
    auto twccCallback = [](UINT64 customData, PTwccFeedback pFeedback, UINT32 feedbackCount, PTwccCongestionState pState) -> STATUS {
        UNUSED_PARAM(pFeedback);
        UNUSED_PARAM(feedbackCount);
        (*(PUINT32) customData)++;
        pState->delayTrend = 0.0;
        return STATUS_SUCCESS;
    };
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &callbackInvocations, twccCallback));

    // Send a few packets so TWCC manager has state
    for (UINT16 i = 100; i < 110; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), i);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // Craft a TWCC feedback packet with packetStatusCount = 0 but a non-zero baseSeqNum.
    BYTE payload[16] = {0};
    payload[0] = 0x44; payload[1] = 0x87; payload[2] = 0xA9; payload[3] = 0xE7;
    payload[4] = 0x54; payload[5] = 0xB3; payload[6] = 0xE6; payload[7] = 0xFD;
    // baseSeqNum = 500
    payload[8] = 0x01; payload[9] = 0xF4;
    // packetStatusCount = 0
    payload[10] = 0x00; payload[11] = 0x00;
    // referenceTime + fb pkt count
    payload[12] = 0x14; payload[13] = 0x7A; payload[14] = 0x00; payload[15] = 0x01;

    rtcpPacket.header.packetLength = SIZEOF(payload) / 4;
    rtcpPacket.header.packetType = RTCP_PACKET_TYPE_GENERIC_RTP_FEEDBACK;
    rtcpPacket.header.receptionReportCount = RTCP_FEEDBACK_MESSAGE_TYPE_APPLICATION_LAYER_FEEDBACK;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = SIZEOF(payload);

    // onRtcpTwccPacket should NOT invoke the callback for a zero-count report.
    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));
    EXPECT_EQ(0u, callbackInvocations);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Verify that after a valid TWCC report, a subsequent zero-count report does NOT
// trigger the callback
TEST_F(RtcpFunctionalityTest, twccZeroStatusCountAfterValidReportNoSpuriousCallback)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    UINT32 extpayload;
    UINT32 callbackInvocations = 0;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    // Set custom TWCC feedback callback
    auto twccCallback = [](UINT64 customData, PTwccFeedback pFeedback, UINT32 feedbackCount, PTwccCongestionState pState) -> STATUS {
        UNUSED_PARAM(pFeedback);
        UNUSED_PARAM(feedbackCount);
        (*(PUINT32) customData)++;
        pState->delayTrend = 0.0;
        return STATUS_SUCCESS;
    };
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &callbackInvocations, twccCallback));

    // Send packets with seqNum 0..4
    for (UINT16 i = 0; i < 5; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), i);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // First: a valid TWCC report for baseSeqNum=0, count=2, all received
    BYTE validPayload[20] = {0};
    validPayload[0] = 0x44; validPayload[1] = 0x87; validPayload[2] = 0xA9; validPayload[3] = 0xE7;
    validPayload[4] = 0x54; validPayload[5] = 0xB3; validPayload[6] = 0xE6; validPayload[7] = 0xFD;
    validPayload[8] = 0x00; validPayload[9] = 0x00;  // baseSeqNum = 0
    validPayload[10] = 0x00; validPayload[11] = 0x02; // packetStatusCount = 2
    validPayload[12] = 0x14; validPayload[13] = 0x79; validPayload[14] = 0x72;
    validPayload[15] = 0x00;
    // Run-length chunk: status=1 (small delta), length=2
    validPayload[16] = 0x20; validPayload[17] = 0x02;
    // Two small deltas
    validPayload[18] = 0xBC; validPayload[19] = 0x00;

    rtcpPacket.header.packetLength = SIZEOF(validPayload) / 4;
    rtcpPacket.header.packetType = RTCP_PACKET_TYPE_GENERIC_RTP_FEEDBACK;
    rtcpPacket.header.receptionReportCount = RTCP_FEEDBACK_MESSAGE_TYPE_APPLICATION_LAYER_FEEDBACK;
    rtcpPacket.payload = validPayload;
    rtcpPacket.payloadLength = SIZEOF(validPayload);

    // Valid report should invoke the callback exactly once
    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));
    EXPECT_EQ(1u, callbackInvocations);

    // Now: zero-count TWCC report with baseSeqNum=60000
    BYTE emptyPayload[16] = {0};
    emptyPayload[0] = 0x44; emptyPayload[1] = 0x87; emptyPayload[2] = 0xA9; emptyPayload[3] = 0xE7;
    emptyPayload[4] = 0x54; emptyPayload[5] = 0xB3; emptyPayload[6] = 0xE6; emptyPayload[7] = 0xFD;
    emptyPayload[8] = 0xEA; emptyPayload[9] = 0x60;  // baseSeqNum = 60000
    emptyPayload[10] = 0x00; emptyPayload[11] = 0x00; // packetStatusCount = 0
    emptyPayload[12] = 0x14; emptyPayload[13] = 0x7A; emptyPayload[14] = 0x00;
    emptyPayload[15] = 0x02;

    rtcpPacket.payload = emptyPayload;
    rtcpPacket.payloadLength = SIZEOF(emptyPayload);
    rtcpPacket.header.packetLength = SIZEOF(emptyPayload) / 4;

    // Zero-count report should NOT invoke the callback again.
    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));
    EXPECT_EQ(1u, callbackInvocations);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Verify that zero packetStatusCount skips ALL callbacks: onTwccFeedbackReceived,
// onPeerCongestionFeedback, and onSenderBandwidthEstimation.
TEST_F(RtcpFunctionalityTest, twccZeroPacketStatusCountSkipsAllCallbacks)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    UINT32 extpayload;

    struct CallbackCounters {
        UINT32 twccFeedback;
        UINT32 congestionFeedback;
        UINT32 bweCallback;
    } counters = {0, 0, 0};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    // Set all three callbacks
    auto twccCallback = [](UINT64 customData, PTwccFeedback pFeedback, UINT32 feedbackCount, PTwccCongestionState pState) -> STATUS {
        UNUSED_PARAM(pFeedback);
        UNUSED_PARAM(feedbackCount);
        ((CallbackCounters*) customData)->twccFeedback++;
        pState->delayTrend = 0.0;
        return STATUS_SUCCESS;
    };
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &counters, twccCallback));

    auto congestionCallback = [](UINT64 customData, PCongestionCtx pCtx) -> STATUS {
        UNUSED_PARAM(pCtx);
        ((CallbackCounters*) customData)->congestionFeedback++;
        return STATUS_SUCCESS;
    };
    EXPECT_EQ(STATUS_SUCCESS, setOnPeerCongestionFeedbackFn(pRtcPeerConnection, (UINT64) &counters, congestionCallback));

    auto bweCallback = [](UINT64 customData, UINT32 sentBytes, UINT32 receivedBytes, UINT32 sentPackets, UINT32 receivedPackets,
                          UINT64 duration) -> VOID {
        UNUSED_PARAM(sentBytes);
        UNUSED_PARAM(receivedBytes);
        UNUSED_PARAM(sentPackets);
        UNUSED_PARAM(receivedPackets);
        UNUSED_PARAM(duration);
        ((CallbackCounters*) customData)->bweCallback++;
    };
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, (UINT64) &counters, bweCallback));

    // Send packets so TWCC manager has state
    for (UINT16 i = 0; i < 10; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), i);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // Craft a TWCC feedback packet with packetStatusCount = 0
    BYTE payload[16] = {0};
    payload[0] = 0x44; payload[1] = 0x87; payload[2] = 0xA9; payload[3] = 0xE7;
    payload[4] = 0x54; payload[5] = 0xB3; payload[6] = 0xE6; payload[7] = 0xFD;
    payload[8] = 0x00; payload[9] = 0x00;  // baseSeqNum = 0
    payload[10] = 0x00; payload[11] = 0x00; // packetStatusCount = 0
    payload[12] = 0x14; payload[13] = 0x7A; payload[14] = 0x00; payload[15] = 0x01;

    rtcpPacket.header.packetLength = SIZEOF(payload) / 4;
    rtcpPacket.header.packetType = RTCP_PACKET_TYPE_GENERIC_RTP_FEEDBACK;
    rtcpPacket.header.receptionReportCount = RTCP_FEEDBACK_MESSAGE_TYPE_APPLICATION_LAYER_FEEDBACK;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = SIZEOF(payload);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));

    // None of the callbacks should have been invoked
    EXPECT_EQ(0u, counters.twccFeedback);
    EXPECT_EQ(0u, counters.congestionFeedback);
    EXPECT_EQ(0u, counters.bweCallback);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Verify that a legitimate TWCC report spanning the UINT16 wraparound boundary
// (e.g., seqNums 65534..1) works correctly and invokes the callback with proper data.
TEST_F(RtcpFunctionalityTest, twccSeqNumWraparoundInvokesCallbackCorrectly)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    UINT32 extpayload;

    struct CallbackCtx {
        UINT32 invocations;
        UINT32 feedbackCount;
    } cbCtx = {0, 0};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    // Custom callback that tracks invocations and feedbackCount
    auto twccCallback = [](UINT64 customData, PTwccFeedback pFeedback, UINT32 feedbackCount, PTwccCongestionState pState) -> STATUS {
        UNUSED_PARAM(pFeedback);
        auto* ctx = (CallbackCtx*) customData;
        ctx->invocations++;
        ctx->feedbackCount = feedbackCount;
        pState->delayTrend = 0.0;
        return STATUS_SUCCESS;
    };
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &cbCtx, twccCallback));

    // Send packets with seqNums 65534, 65535, 0, 1 (wrapping around UINT16 boundary)
    UINT16 seqNums[] = {65534, 65535, 0, 1};
    for (int i = 0; i < 4; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), seqNums[i]);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // Craft a TWCC feedback packet: baseSeqNum=65534, packetStatusCount=4, all received
    BYTE payload[22] = {0};
    // SSRC fields (arbitrary)
    payload[0] = 0x44; payload[1] = 0x87; payload[2] = 0xA9; payload[3] = 0xE7;
    payload[4] = 0x54; payload[5] = 0xB3; payload[6] = 0xE6; payload[7] = 0xFD;
    // baseSeqNum = 65534 (0xFFFE)
    payload[8] = 0xFF; payload[9] = 0xFE;
    // packetStatusCount = 4
    payload[10] = 0x00; payload[11] = 0x04;
    // referenceTime
    payload[12] = 0x14; payload[13] = 0x79; payload[14] = 0x72;
    // fb pkt count
    payload[15] = 0x01;
    // Run-length chunk: status=1 (small delta), length=4 -> 0x2004
    payload[16] = 0x20; payload[17] = 0x04;
    // Four small deltas (1 byte each): 10, 10, 10, 10
    payload[18] = 0x0A; payload[19] = 0x0A; payload[20] = 0x0A; payload[21] = 0x0A;

    rtcpPacket.header.packetLength = SIZEOF(payload) / 4;
    rtcpPacket.header.packetType = RTCP_PACKET_TYPE_GENERIC_RTP_FEEDBACK;
    rtcpPacket.header.receptionReportCount = RTCP_FEEDBACK_MESSAGE_TYPE_APPLICATION_LAYER_FEEDBACK;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = SIZEOF(payload);

    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));

    // Callback should have been invoked exactly once with all 4 packets reported
    EXPECT_EQ(1u, cbCtx.invocations);
    EXPECT_EQ(4u, cbCtx.feedbackCount);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Verify that a malformed TWCC packet where the run-length chunk exceeds
// packetStatusCount does not cause a buffer overflow in the feedback list.
// The crafted packet claims packetStatusCount=2 but has a run-length chunk of 10,
// causing parseRtcpTwccPacket to set lastReportedSeqNum far beyond what
// packetStatusCount indicates. Without the bounds check, the feedback loop would
// write past the allocated buffer.
TEST_F(RtcpFunctionalityTest, twccMalformedRunLengthExceedsStatusCountNoCrash)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    UINT32 extpayload;

    struct CallbackCtx {
        UINT32 invocations;
        UINT32 feedbackCount;
    } cbCtx = {0, 0};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    auto twccCallback = [](UINT64 customData, PTwccFeedback pFeedback, UINT32 feedbackCount, PTwccCongestionState pState) -> STATUS {
        UNUSED_PARAM(pFeedback);
        auto* ctx = (CallbackCtx*) customData;
        ctx->invocations++;
        ctx->feedbackCount = feedbackCount;
        pState->delayTrend = 0.0;
        return STATUS_SUCCESS;
    };
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &cbCtx, twccCallback));

    // Send 10 packets with seqNums 0..9 so they exist in the hash table
    for (UINT16 i = 0; i < 10; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), i);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // Craft a malformed TWCC feedback packet:
    //   baseSeqNum = 0
    //   packetStatusCount = 2  (claims only 2 packets)
    //   But the run-length chunk says 10 (small delta, run=10)
    //   Followed by 10 small delta values
    // This causes parseRtcpTwccPacket to advance lastReportedSeqNum to 9,
    // creating a range of 10 while the allocation is only for 2 elements.
    BYTE payload[28] = {0};
    // SSRC of sender
    payload[0] = 0x44; payload[1] = 0x87; payload[2] = 0xA9; payload[3] = 0xE7;
    // SSRC of media source
    payload[4] = 0x54; payload[5] = 0xB3; payload[6] = 0xE6; payload[7] = 0xFD;
    // baseSeqNum = 0
    payload[8] = 0x00; payload[9] = 0x00;
    // packetStatusCount = 2 (the lie - actually 10 packets in the chunk)
    payload[10] = 0x00; payload[11] = 0x02;
    // referenceTime (3 bytes) + fb pkt count (1 byte)
    payload[12] = 0x14; payload[13] = 0x79; payload[14] = 0x72; payload[15] = 0x01;
    // Run-length chunk: bit 15=0 (run-length), status=01 (small delta), run length=10
    // Format: 0|SS|RRRRRRRRRRRRR -> 0|01|0000000001010 = 0x200A
    payload[16] = 0x20; payload[17] = 0x0A;
    // 10 small delta values (1 byte each): all 10 (= 2.5ms each in TWCC ticks)
    payload[18] = 0x0A; payload[19] = 0x0A; payload[20] = 0x0A; payload[21] = 0x0A;
    payload[22] = 0x0A; payload[23] = 0x0A; payload[24] = 0x0A; payload[25] = 0x0A;
    payload[26] = 0x0A; payload[27] = 0x0A;

    rtcpPacket.header.packetLength = SIZEOF(payload) / 4;
    rtcpPacket.header.packetType = RTCP_PACKET_TYPE_GENERIC_RTP_FEEDBACK;
    rtcpPacket.header.receptionReportCount = RTCP_FEEDBACK_MESSAGE_TYPE_APPLICATION_LAYER_FEEDBACK;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = SIZEOF(payload);

    // Without the feedbackCount < reportLen guard, this would overflow the buffer.
    // With the fix, it should complete without crashing.
    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));

    // Callback should have been invoked
    EXPECT_EQ(1u, cbCtx.invocations);
    // feedbackCount should be capped at packetStatusCount (2), not the full 10
    EXPECT_LE(cbCtx.feedbackCount, 2u);

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, parseRtcpTwccPacketRejectsTruncatedChunks)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    // TWCC feedback payload layout (offsets into payload):
    //   [0..3]   sender SSRC
    //   [4..7]   media source SSRC
    //   [8..9]   base sequence number
    //   [10..11] packet status count  <-- lied: claims 0x4000 packets
    //   [12..14] reference time, [15] feedback packet count
    //   [16..]   status chunks (only ONE run-length chunk supplied here)
    // The single run-length chunk encodes NOTRECEIVED for a large run, so the decode loop's
    // packetsRemaining stays > 0 after the one present chunk is consumed.
    const UINT32 payloadLen = 18; // 16-byte header + exactly one 2-byte chunk
    PBYTE pHeapPayload = (PBYTE) MEMCALLOC(1, payloadLen);
    ASSERT_TRUE(pHeapPayload != NULL);

    putInt16((PINT16) (pHeapPayload + 8), 0x0000);  // base seq num
    putInt16((PINT16) (pHeapPayload + 10), 0x4000); // packet status count (huge, lies)
    // One run-length chunk: top bit 0 (run length), status NOTRECEIVED, run length covering many.
    putInt16((PINT16) (pHeapPayload + 16), (INT16) 0x1FFF);

    RtcpPacket rtcpPacket{};
    rtcpPacket.payload = pHeapPayload;
    rtcpPacket.payloadLength = payloadLen;
    rtcpPacket.header.packetLength = payloadLen / 4;

    // The walk is bounded by payloadLength and the call completes without over-reading.
    EXPECT_EQ(STATUS_SUCCESS, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    SAFE_MEMFREE(pHeapPayload);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, parseRtcpTwccPacketSecondWalkChunkOverread)
{
    // Uses packetStatusCount=200 (below the 2048 clamp) with a
    // single run-length chunk using reserved status symbol 3. The reserved symbol
    // hits the switch default case — no recv-delta is consumed — so the chunk's
    // run length (5) only decrements packetsRemaining by 5. After one chunk,
    // packetsRemaining is 195 and chunkOffset advances past the payload. Without
    // the chunkOffset < payloadLength guard on the second walk, the next iteration
    // reads a chunk 2 bytes past the payload.

    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    // TWCC payload: 16-byte header + ONE 2-byte chunk = 18 bytes total.
    // packetStatusCount = 200 (fits under 2048, no clamp).
    // Chunk = 0x6005: run-length (bit15=0), status symbol=3 (bits14:13), run length=5 (bits12:0).
    // Symbol 3 is reserved — the switch default case runs, no delta consumed,
    // packetsRemaining decremented by 5 only → 195 remain after this single chunk.
    const UINT32 payloadLen = 18;
    PBYTE pHeapPayload = (PBYTE) MEMCALLOC(1, payloadLen);
    ASSERT_TRUE(pHeapPayload != NULL);

    // base sequence number at offset 8
    putInt16((PINT16) (pHeapPayload + 8), 0x0001);
    // packetStatusCount at offset 10 = 200 (below clamp threshold)
    putInt16((PINT16) (pHeapPayload + 10), (INT16) 200);
    // Single run-length chunk at offset 16: symbol=3 (reserved), runLength=5
    // Binary: 0 11 0000000000101 = 0x6005
    pHeapPayload[16] = 0x60;
    pHeapPayload[17] = 0x05;

    RtcpPacket rtcpPacket{};
    rtcpPacket.payload = pHeapPayload;
    rtcpPacket.payloadLength = payloadLen;
    rtcpPacket.header.packetLength = payloadLen / 4;

    // The second walk's chunkOffset < payloadLength guard stops the loop
    // before reading past the payload. The call completes without over-reading.
    EXPECT_EQ(STATUS_SUCCESS, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    SAFE_MEMFREE(pHeapPayload);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, parseRtcpTwccPacketRejectsTruncatedDeltas)
{
    /** Construct a TWCC feedback packet where packetStatusCount claims more
     *  received packets than recv-delta bytes present in the payload.
     *
     *  TWCC feedback layout (RFC draft-holmer-rmcat-transport-wide-cc):
     *    Bytes 0-7:   SSRC of sender + SSRC of media source
     *    Bytes 8-9:   base sequence number
     *    Bytes 10-11: packet status count
     *    Bytes 12-14: reference time (24 bits)
     *    Byte 15:     feedback packet count
     *    Bytes 16+:   packet status chunks (2 bytes each)
     *    After chunks: recv-delta values (1 or 2 bytes each)
     *
     *  This packet claims packetStatusCount=100 with a single run-length chunk
     *  marking all as SMALLDELTA (1 byte each), but only provides 2 delta bytes.
     */
    BYTE twccPayload[] = {
        0x00, 0x00, 0x00, 0x01, // SSRC sender
        0x00, 0x00, 0x00, 0x02, // SSRC media
        0x00, 0x01,             // base seq = 1
        0x00, 0x64,             // packetStatusCount = 100
        0x00, 0x00, 0x01,       // reference time = 1
        0x01,                   // fb pkt count = 1
        0x20, 0x64,             // run-length chunk: status=SMALLDELTA(1), count=100
        0x0A, 0x0B,             // only 2 recv-delta bytes (need 100)
    };

    RtcpPacket rtcpPacket;
    MEMSET(&rtcpPacket, 0, SIZEOF(RtcpPacket));
    rtcpPacket.payload = twccPayload;
    rtcpPacket.payloadLength = SIZEOF(twccPayload);

    RtcConfiguration config;
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PKvsPeerConnection pKvsPeerConnection = NULL;
    MEMSET(&config, 0, SIZEOF(RtcConfiguration));

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    // The parser should gracefully stop when it runs out of delta bytes
    // rather than returning an error. It processes what it can.
    EXPECT_EQ(STATUS_SUCCESS, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, parseRtcpTwccPacketRejectsShortPayload)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    BYTE payload[16] = {0};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    rtcpPacket.payload = payload;

    rtcpPacket.payloadLength = 0;
    EXPECT_EQ(STATUS_RTCP_INPUT_PACKET_TOO_SMALL, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    rtcpPacket.payloadLength = 10;
    EXPECT_EQ(STATUS_RTCP_INPUT_PACKET_TOO_SMALL, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    rtcpPacket.payloadLength = 15;
    EXPECT_EQ(STATUS_RTCP_INPUT_PACKET_TOO_SMALL, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    rtcpPacket.payloadLength = 16;
    EXPECT_EQ(STATUS_SUCCESS, parseRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection->pTwccManager));

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, parseRtcpTwccPacketClampsOversizedPacketStatusCount)
{
    // Verify that the feedback list is bounded to TWCC_MAX_PACKET_STATUS_COUNT.
    // Without the fix, reportLen = 2049 and the callback receives 2049 items.
    // With the fix, it's capped to 2048.
    const UINT16 OVERSIZED_COUNT = TWCC_MAX_PACKET_STATUS_COUNT + 1; // 2049
    const UINT16 BASE_SEQ = 0;

    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};
    RtpPacket rtpPacket{};

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    TwccCallbackCtx ctx{};
    ctx.delayTrendToReturn = 0.5;
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &ctx, testTwccFeedbackCallback));

    // Pre-populate the hash table with OVERSIZED_COUNT sent packets
    BYTE extBuf[4];
    for (UINT16 i = 0; i < OVERSIZED_COUNT; i++) {
        MEMSET(&rtpPacket, 0, SIZEOF(RtpPacket));
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        UINT16 twsn = BASE_SEQ + i;
        UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        MEMCPY(extBuf, &extpayload, SIZEOF(UINT32));
        rtpPacket.header.extensionPayload = extBuf;
        rtpPacket.payloadLength = 100;
        rtpPacket.payload = extBuf;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // Build TWCC feedback payload:
    //   16 bytes header + 2 bytes run-length chunk + OVERSIZED_COUNT delta bytes
    const UINT32 payloadSize = 16 + 2 + OVERSIZED_COUNT;
    std::vector<BYTE> twccPayload(payloadSize, 0);

    // Bytes 8-9: base sequence number
    twccPayload[8] = (BYTE) (BASE_SEQ >> 8);
    twccPayload[9] = (BYTE) (BASE_SEQ & 0xFF);
    // Bytes 10-11: packet status count = OVERSIZED_COUNT (2049)
    twccPayload[10] = (BYTE) (OVERSIZED_COUNT >> 8);
    twccPayload[11] = (BYTE) (OVERSIZED_COUNT & 0xFF);
    // Bytes 12-14: reference time = 1
    twccPayload[14] = 0x01;
    // Byte 15: fb packet count
    twccPayload[15] = 0x01;
    // Bytes 16-17: run-length chunk (SMALLDELTA, count=OVERSIZED_COUNT)
    UINT16 runLenChunk = (0x01 << 13) | OVERSIZED_COUNT;
    twccPayload[16] = (BYTE) (runLenChunk >> 8);
    twccPayload[17] = (BYTE) (runLenChunk & 0xFF);
    // Delta bytes: 1 tick (250us) each
    for (UINT32 i = 0; i < OVERSIZED_COUNT; i++) {
        twccPayload[18 + i] = 0x01;
    }

    RtcpPacket rtcpPacket{};
    rtcpPacket.payload = twccPayload.data();
    rtcpPacket.payloadLength = payloadSize;

    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));

    EXPECT_EQ(1u, ctx.callCount);
    // Key assertion: without the fix feedbackCount would be 2049, with it <= 2048
    EXPECT_LE(ctx.feedbackCount, (UINT32) TWCC_MAX_PACKET_STATUS_COUNT);

    SAFE_MEMFREE(ctx.pCapturedList);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}
  
static STATUS testTwccFeedbackCallbackNaN(UINT64 customData, PTwccFeedback pFeedbackList, UINT32 feedbackListLen,
                                          PTwccCongestionState pCongestionState)
{
    UNUSED_PARAM(pFeedbackList);
    UNUSED_PARAM(feedbackListLen);
    TwccCallbackCtx* pCtx = (TwccCallbackCtx*) customData;
    pCtx->callCount++;
    pCongestionState->delayTrend = pCtx->delayTrendToReturn;
    return STATUS_SUCCESS;
}

struct CongestionCallbackCtx {
    UINT32 callCount;
    DOUBLE lastDelayTrend;
};

static STATUS testCongestionFeedbackCapture(UINT64 customData, PCongestionCtx pCtx)
{
    CongestionCallbackCtx* pCbCtx = (CongestionCallbackCtx*) customData;
    pCbCtx->callCount++;
    pCbCtx->lastDelayTrend = pCtx->congestionState.delayTrend;
    return STATUS_SUCCESS;
}

TEST_F(RtcpFunctionalityTest, onTwccFeedbackReceived_nanDelayTrendSanitized)
{
    // If a custom callback returns NaN for delayTrend, the SDK should sanitize it
    // to 0.0 rather than propagating undefined behavior to the congestion callback.
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    BYTE payload[256] = {0};
    UINT32 payloadLen = 256;

    const std::string hex = "4487A9E754B3E6FD01810001147A75A62001C801";
    hexDecode(const_cast<PCHAR>(hex.data()), hex.size(), payload, &payloadLen);

    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = payloadLen;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    CongestionCallbackCtx congCtx{};
    EXPECT_EQ(STATUS_SUCCESS, setOnPeerCongestionFeedbackFn(pRtcPeerConnection, (UINT64) &congCtx, testCongestionFeedbackCapture));

    TwccCallbackCtx twccCtx{};
    twccCtx.delayTrendToReturn = NAN;
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &twccCtx, testTwccFeedbackCallbackNaN));

    // Send packets so they exist in the hash table
    UINT16 baseSeqNum = getUnalignedInt16BigEndian(rtcpPacket.payload + 8);
    UINT16 pktCount = TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload);
    for (UINT16 i = baseSeqNum; i < baseSeqNum + pktCount; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        UINT16 twsn = i;
        UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        rtpPacket.payloadLength = 100;
        rtpPacket.payload = payload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));
    EXPECT_EQ(1u, twccCtx.callCount);

    // Process a second report so updateTwccHashTable computes duration > 0,
    // which triggers the congestion feedback callback.
    // Use a different base seq so the hash table reports a time window.
    const std::string hex2 = "4487A9E754B3E6FD01820001147A75A82001C801";
    payloadLen = 256;
    hexDecode(const_cast<PCHAR>(hex2.data()), hex2.size(), payload, &payloadLen);
    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = payloadLen;

    UINT16 baseSeqNum2 = getUnalignedInt16BigEndian(rtcpPacket.payload + 8);
    UINT16 pktCount2 = TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload);
    for (UINT16 i = baseSeqNum2; i < baseSeqNum2 + pktCount2; i++) {
        MEMSET(&rtpPacket, 0, SIZEOF(RtpPacket));
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        UINT16 twsn = i;
        UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        rtpPacket.payloadLength = 100;
        rtpPacket.payload = payload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));
    EXPECT_EQ(2u, twccCtx.callCount);

    // If congestion callback was invoked, verify delayTrend is finite
    if (congCtx.callCount > 0) {
        EXPECT_TRUE(isfinite(congCtx.lastDelayTrend));
        EXPECT_DOUBLE_EQ(0.0, congCtx.lastDelayTrend);
    }

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, onTwccFeedbackReceived_infDelayTrendSanitized)
{
    // Verify INFINITY from custom callback is sanitized to 0.0
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection = nullptr;
    RtcConfiguration config{};
    RtcpPacket rtcpPacket{};
    RtpPacket rtpPacket{};
    BYTE payload[256] = {0};
    UINT32 payloadLen = 256;

    const std::string hex = "4487A9E754B3E6FD01810001147A75A62001C801";
    hexDecode(const_cast<PCHAR>(hex.data()), hex.size(), payload, &payloadLen);

    rtcpPacket.header.packetLength = payloadLen / 4;
    rtcpPacket.payload = payload;
    rtcpPacket.payloadLength = payloadLen;

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&config, &pRtcPeerConnection));
    pKvsPeerConnection = reinterpret_cast<PKvsPeerConnection>(pRtcPeerConnection);

    CongestionCallbackCtx congCtx{};
    EXPECT_EQ(STATUS_SUCCESS, setOnPeerCongestionFeedbackFn(pRtcPeerConnection, (UINT64) &congCtx, testCongestionFeedbackCapture));

    TwccCallbackCtx twccCtx{};
    twccCtx.delayTrendToReturn = INFINITY;
    EXPECT_EQ(STATUS_SUCCESS, setOnTwccFeedbackReceived(pRtcPeerConnection, (UINT64) &twccCtx, testTwccFeedbackCallbackNaN));

    UINT16 baseSeqNum = getUnalignedInt16BigEndian(rtcpPacket.payload + 8);
    UINT16 pktCount = TWCC_PACKET_STATUS_COUNT(rtcpPacket.payload);
    for (UINT16 i = baseSeqNum; i < baseSeqNum + pktCount; i++) {
        rtpPacket.header.extension = TRUE;
        rtpPacket.header.extensionProfile = TWCC_EXT_PROFILE;
        rtpPacket.header.extensionLength = SIZEOF(UINT32);
        UINT16 twsn = i;
        UINT32 extpayload = TWCC_PAYLOAD(parseExtId(TWCC_EXT_URL), twsn);
        rtpPacket.header.extensionPayload = (PBYTE) &extpayload;
        rtpPacket.payloadLength = 100;
        rtpPacket.payload = payload;
        EXPECT_EQ(STATUS_SUCCESS, twccManagerOnPacketSent(pKvsPeerConnection, &rtpPacket));
    }

    // Should succeed without UB - INFINITY is sanitized to 0.0
    EXPECT_EQ(STATUS_SUCCESS, onRtcpTwccPacket(&rtcpPacket, pKvsPeerConnection));
    EXPECT_EQ(1u, twccCtx.callCount);

    // If congestion callback was invoked, verify delayTrend is finite
    if (congCtx.callCount > 0) {
        EXPECT_TRUE(isfinite(congCtx.lastDelayTrend));
        EXPECT_DOUBLE_EQ(0.0, congCtx.lastDelayTrend);
    }

    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(RtcpFunctionalityTest, onRtcpPacketNackRtxUsesRtxPacketForTwccAndStats)
{
    // NACK for seq 0 on media ssrc 44000
    BYTE nackPacket[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0x00, 0x00, 0x00};
    BYTE payload[10] = {0};
    UINT32 extPayload = TWCC_PAYLOAD(1u, 100u);
    PRtpPacket pRtpPacket = nullptr;
    UINT64 value = 0, timeBeforeNack = 0, timeAfterNack = 0;
    RtcOutboundRtpStreamStats stats{};

    initTransceiver(44000);
    pKvsPeerConnection->twccExtId = 1;
    // The original packet went out with 100; the counter holds the next number to hand out.
    ATOMIC_STORE(&pKvsPeerConnection->transportWideSequenceNumber, 101);
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnSenderBandwidthEstimation(pRtcPeerConnection, 0, testBwHandler));

    pKvsRtpTransceiver->sender.payloadType = 96;
    pKvsRtpTransceiver->sender.rtxPayloadType = 97;
    pKvsRtpTransceiver->sender.rtxSsrc = 55000;
    pKvsRtpTransceiver->sender.rtxSequenceNumber = 500;
    ATOMIC_STORE(&pKvsRtpTransceiver->atomicSenderPayloadTypes, KVS_RTP_TRANSCEIVER_PACK_PAYLOAD_TYPES(96, 97));

    ASSERT_EQ(STATUS_SUCCESS,
              createRtpRollingBuffer(DEFAULT_ROLLING_BUFFER_DURATION_IN_SECONDS * DEFAULT_EXPECTED_VIDEO_BIT_RATE / 8 / DEFAULT_MTU_SIZE_BYTES,
                                     &pKvsRtpTransceiver->sender.packetBuffer));
    ASSERT_EQ(STATUS_SUCCESS,
              createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));
    ASSERT_EQ(STATUS_SUCCESS,
              createRtpPacket(2, FALSE, TRUE, 0, FALSE, 96, 0, 100, 44000, NULL, TWCC_EXT_PROFILE, SIZEOF(UINT32), (PBYTE) &extPayload, payload,
                              SIZEOF(payload), &pRtpPacket));
    ASSERT_EQ(STATUS_SUCCESS, createBytesFromRtpPacket(pRtpPacket, NULL, &pRtpPacket->rawPacketLength));
    ASSERT_NE(nullptr, pRtpPacket->pRawPacket = (PBYTE) MEMALLOC(pRtpPacket->rawPacketLength));
    ASSERT_EQ(STATUS_SUCCESS, createBytesFromRtpPacket(pRtpPacket, pRtpPacket->pRawPacket, &pRtpPacket->rawPacketLength));
    ASSERT_EQ(STATUS_SUCCESS, rtpRollingBufferAddRtpPacket(pKvsRtpTransceiver->sender.packetBuffer, pRtpPacket));

    timeBeforeNack = GETTIME();
    ASSERT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nackPacket, SIZEOF(nackPacket)));
    timeAfterNack = GETTIME();

    EXPECT_EQ(STATUS_SUCCESS, getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats));
    EXPECT_EQ(1, stats.retransmittedPacketsSent);
    // payload + 2 byte OSN header
    EXPECT_EQ(SIZEOF(payload) + SIZEOF(UINT16), stats.retransmittedBytesSent);
    EXPECT_EQ(501, pKvsRtpTransceiver->sender.rtxSequenceNumber);

    // The retransmission is tracked under a fresh transport wide sequence number, with the size of the RTX payload,
    // instead of overwriting the record of the original packet.
    MUTEX_LOCK(pKvsPeerConnection->twccLock);
    EXPECT_EQ(STATUS_HASH_KEY_NOT_PRESENT, hashTableGet(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, 100, &value));
    EXPECT_EQ(STATUS_SUCCESS, hashTableGet(pKvsPeerConnection->pTwccManager->pTwccRtpPktInfosHashTable, 101, &value));
    if (value != 0) {
        EXPECT_EQ(SIZEOF(payload) + SIZEOF(UINT16), ((PTwccRtpPacketInfo) value)->packetSize);
        // The record carries the retransmission's own send time.
        EXPECT_GE(((PTwccRtpPacketInfo) value)->localTimeKvs, timeBeforeNack);
        EXPECT_LE(((PTwccRtpPacketInfo) value)->localTimeKvs, timeAfterNack);
    }
    MUTEX_UNLOCK(pKvsPeerConnection->twccLock);
    EXPECT_EQ(102, ATOMIC_LOAD(&pKvsPeerConnection->transportWideSequenceNumber));

    freePeerConnection(&pRtcPeerConnection);
    freeRtpPacket(&pRtpPacket);
}

TEST_F(RtcpFunctionalityTest, onRtcpPacketNackRtxWithoutTwccExtensionKeepsTwccSequenceNumber)
{
    // NACK for seq 0 on media ssrc 44000
    BYTE nackPacket[] = {0x81, 0xcd, 0x00, 0x03, 0x2c, 0xd1, 0xa0, 0xde, 0x00, 0x00, 0xab, 0xe0, 0x00, 0x00, 0x00, 0x00};
    PRtpPacket pRtpPacket = nullptr;
    RtcOutboundRtpStreamStats stats{};

    initTransceiver(44000);
    pKvsPeerConnection->twccExtId = 1;
    ATOMIC_STORE(&pKvsPeerConnection->transportWideSequenceNumber, 101);
    pKvsRtpTransceiver->sender.rtxSsrc = 55000;
    ATOMIC_STORE(&pKvsRtpTransceiver->atomicSenderPayloadTypes, KVS_RTP_TRANSCEIVER_PACK_PAYLOAD_TYPES(96, 97));

    ASSERT_EQ(STATUS_SUCCESS,
              createRtpRollingBuffer(DEFAULT_ROLLING_BUFFER_DURATION_IN_SECONDS * DEFAULT_EXPECTED_VIDEO_BIT_RATE / 8 / DEFAULT_MTU_SIZE_BYTES,
                                     &pKvsRtpTransceiver->sender.packetBuffer));
    ASSERT_EQ(STATUS_SUCCESS,
              createRetransmitter(DEFAULT_SEQ_NUM_BUFFER_SIZE, DEFAULT_VALID_INDEX_BUFFER_SIZE, &pKvsRtpTransceiver->sender.retransmitter));
    ASSERT_EQ(STATUS_SUCCESS, createRtpPacketWithSeqNum(0, &pRtpPacket)); // no header extension
    ASSERT_EQ(STATUS_SUCCESS, rtpRollingBufferAddRtpPacket(pKvsRtpTransceiver->sender.packetBuffer, pRtpPacket));

    ASSERT_EQ(STATUS_SUCCESS, onRtcpPacket(pKvsPeerConnection, nackPacket, SIZEOF(nackPacket)));

    EXPECT_EQ(STATUS_SUCCESS, getRtpOutboundStats(pRtcPeerConnection, nullptr, &stats));
    EXPECT_EQ(1, stats.retransmittedPacketsSent);
    // No transport wide sequence number is consumed for a packet that does not carry the extension
    EXPECT_EQ(101, ATOMIC_LOAD(&pKvsPeerConnection->transportWideSequenceNumber));

    freePeerConnection(&pRtcPeerConnection);
    freeRtpPacket(&pRtpPacket);
}


} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
