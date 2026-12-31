#include <atomic>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <functional>
#include <map>
#include <tuple>
#include <regex>
#include <vector>

#include "WebRTCClientTestFixture.h"

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class SdpApiTest : public WebRtcClientTestBase {
  public:
    const std::string m_rtcp_h264_nack_line = "a=rtcp-fb:" + std::to_string(DEFAULT_PAYLOAD_H264) + " nack" + SDP_LINE_SEPARATOR;
    const std::string m_rtcp_h264_nack_pli_line = "a=rtcp-fb:" + std::to_string(DEFAULT_PAYLOAD_H264) + " nack pli" + SDP_LINE_SEPARATOR;
    const std::string m_rtcp_h265_nack_line = "a=rtcp-fb:" + std::to_string(DEFAULT_PAYLOAD_H265) + " nack" + SDP_LINE_SEPARATOR;
    const std::string m_rtcp_h265_nack_pli_line = "a=rtcp-fb:" + std::to_string(DEFAULT_PAYLOAD_H265) + " nack pli" + SDP_LINE_SEPARATOR;
};

/*
 * Parameter expected in certain SDP API tests. First parameter is a filename.
 * Second parameter is a string that is expected to match in the SDP answer.
 */
using SdpMatch = std::tuple<CHAR const*, CHAR const*>;

/*
 * Processes SDP API entries from file.
 */
class SdpApiTest_SdpMatch : public WebRtcClientTestBase, public ::testing::WithParamInterface<SdpMatch> {
  protected:
    CHAR const* sdp()
    {
        return std::get<0>(GetParam());
    }
    CHAR const* match()
    {
        return std::get<1>(GetParam());
    }
};

auto lfToCRLF = [](PCHAR sdp, INT32 sdpLen) -> std::string {
    std::string newSDP;
    INT32 i;
    CHAR c;

    for (i = 0; i < sdpLen; i++) {
        c = sdp[i];
        if (c == '\n') {
            newSDP += "\r\n";
        } else {
            newSDP += c;
        }
    }

    return newSDP;
};

template <typename Func> void assertLFAndCRLF(PCHAR sdp, INT32 sdpLen, Func&& assertFn)
{
    assertFn(sdp);
    auto converted = lfToCRLF(sdp, sdpLen);
    assertFn((PCHAR) converted.c_str());
};

TEST_F(SdpApiTest, deserializeSessionDescription_NoMedia)
{
    CHAR sessionDescriptionNoMedia[] = R"(v=2
o=- 1904080082932320671 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1
a=ice-options:trickle
a=msid-semantic: WMS f327e13b-3518-47fc-8b53-9cf74d22d03e
)";

    assertLFAndCRLF(sessionDescriptionNoMedia, ARRAY_SIZE(sessionDescriptionNoMedia) - 1, [](PCHAR sdp) {
        SessionDescription sessionDescription;
        MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
        EXPECT_EQ(deserializeSessionDescription(&sessionDescription, sdp), STATUS_SUCCESS);

        EXPECT_EQ(sessionDescription.sessionAttributesCount, 3);

        EXPECT_STREQ(sessionDescription.sdpAttributes[0].attributeName, "group");
        EXPECT_STREQ(sessionDescription.sdpAttributes[0].attributeValue, "BUNDLE 0 1");

        EXPECT_STREQ(sessionDescription.sdpAttributes[1].attributeName, "ice-options");
        EXPECT_STREQ(sessionDescription.sdpAttributes[1].attributeValue, "trickle");

        EXPECT_STREQ(sessionDescription.sdpAttributes[2].attributeName, "msid-semantic");
        EXPECT_STREQ(sessionDescription.sdpAttributes[2].attributeValue, " WMS f327e13b-3518-47fc-8b53-9cf74d22d03e");
    });
}

TEST_F(SdpApiTest, deserializeSessionDescription_Media)
{
    CHAR sessionDescriptionMedia[] = R"(v=2
o=- 1904080082932320671 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1
a=msid-semantic: WMS f327e13b-3518-47fc-8b53-9cf74d22d03e
m=audio 3554 UDP/TLS/RTP/SAVPF 111 103 9 102 0 8 105 13 110 113 126
a=candidate:1682923840 1 udp 2113937151 10.111.144.78 63135 typ host generation 0 network-cost 999
a=ssrc:1030548471 cname:AZdzrek14WN2tYrw
m=video 15632 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 127 125 104
a=ssrc:45567500 cname:AZdzrek14WN2tYrw
a=candidate:842163049 1 udp 1677729535 54.240.196.188 15632 typ srflx raddr 10.111.144.78 rport 53846 generation 0 network-cost 999
)";

    assertLFAndCRLF(sessionDescriptionMedia, ARRAY_SIZE(sessionDescriptionMedia) - 1, [](PCHAR sdp) {
        SessionDescription sessionDescription;
        MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
        EXPECT_EQ(deserializeSessionDescription(&sessionDescription, sdp), STATUS_SUCCESS);

        EXPECT_EQ(sessionDescription.mediaCount, 2);

        EXPECT_STREQ(sessionDescription.mediaDescriptions[0].mediaName, "audio 3554 UDP/TLS/RTP/SAVPF 111 103 9 102 0 8 105 13 110 113 126");
        EXPECT_EQ(sessionDescription.mediaDescriptions[0].mediaAttributesCount, 2);
        EXPECT_STREQ(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeName, "candidate");
        EXPECT_STREQ(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeValue,
                     "1682923840 1 udp 2113937151 10.111.144.78 63135 typ host generation 0 network-cost 999");

        EXPECT_STREQ(sessionDescription.mediaDescriptions[1].mediaName, "video 15632 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 127 125 104");
        EXPECT_EQ(sessionDescription.mediaDescriptions[1].mediaAttributesCount, 2);
        EXPECT_STREQ(sessionDescription.mediaDescriptions[1].sdpAttributes[0].attributeName, "ssrc");
        EXPECT_STREQ(sessionDescription.mediaDescriptions[1].sdpAttributes[0].attributeValue, "45567500 cname:AZdzrek14WN2tYrw");
    });
}

TEST_F(SdpApiTest, deserializeSessionDescription_SessionNameTruncatedAtMaxLength)
{
    std::string longName(MAX_SDP_SESSION_NAME_LENGTH + 50, 'A');
    std::string sdpStr = "v=0\ns=" + longName + "\n";

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, (PCHAR) sdpStr.c_str()));
    EXPECT_EQ(STRLEN(sessionDescription.sessionName), (UINT32) MAX_SDP_SESSION_NAME_LENGTH);
}

TEST_F(SdpApiTest, deserializeSessionDescription_UriTruncatedAtMaxLength)
{
    std::string longUri(MAX_SDP_SESSION_URI_LENGTH + 50, 'A');
    std::string sdpStr = "v=0\nu=" + longUri + "\n";

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, (PCHAR) sdpStr.c_str()));
    EXPECT_EQ(STRLEN(sessionDescription.uri), (UINT32) MAX_SDP_SESSION_URI_LENGTH);
}

TEST_F(SdpApiTest, deserializeSessionDescription_EmailAddressTruncatedAtMaxLength)
{
    std::string longEmail(MAX_SDP_SESSION_EMAIL_ADDRESS_LENGTH + 50, 'A');
    std::string sdpStr = "v=0\ne=" + longEmail + "\n";

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, (PCHAR) sdpStr.c_str()));
    EXPECT_EQ(STRLEN(sessionDescription.emailAddress), (UINT32) MAX_SDP_SESSION_EMAIL_ADDRESS_LENGTH);
}

TEST_F(SdpApiTest, deserializeSessionDescription_PhoneNumberTruncatedAtMaxLength)
{
    std::string longPhone(MAX_SDP_SESSION_PHONE_NUMBER_LENGTH + 50, 'A');
    std::string sdpStr = "v=0\np=" + longPhone + "\n";

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, (PCHAR) sdpStr.c_str()));
    EXPECT_EQ(STRLEN(sessionDescription.phoneNumber), (UINT32) MAX_SDP_SESSION_PHONE_NUMBER_LENGTH);
}

TEST_F(SdpApiTest, deserializeSessionDescription_MediaAttributesAtMaxCount)
{
    // "a=mid" plus (MAX_SDP_ATTRIBUTES_COUNT - 1) filler attributes fills the media section exactly to capacity.
    std::string sdpStr = "v=0\nm=video 9 UDP/TLS/RTP/SAVPF 96\na=mid:1\n";
    for (UINT32 i = 1; i < MAX_SDP_ATTRIBUTES_COUNT; i++) {
        sdpStr += "a=rtcp-fb:" + std::to_string(i) + " rrtr\n";
    }

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, (PCHAR) sdpStr.c_str()));
    EXPECT_EQ(sessionDescription.mediaDescriptions[0].mediaAttributesCount, (UINT32) MAX_SDP_ATTRIBUTES_COUNT);
    EXPECT_STREQ(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeName, "mid");
}

TEST_F(SdpApiTest, deserializeSessionDescription_MediaAttributesExceedingMaxCountIsRejected)
{
    // One attribute more than the media section can hold must be reported instead of wrapping the counter back onto index 0.
    std::string sdpStr = "v=0\nm=video 9 UDP/TLS/RTP/SAVPF 96\na=mid:1\n";
    for (UINT32 i = 1; i <= MAX_SDP_ATTRIBUTES_COUNT; i++) {
        sdpStr += "a=rtcp-fb:" + std::to_string(i) + " rrtr\n";
    }

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SDP_ATTRIBUTE_MAX_EXCEEDED, deserializeSessionDescription(&sessionDescription, (PCHAR) sdpStr.c_str()));
    EXPECT_STREQ(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeName, "mid");
}

auto populate_session_description = [](PSessionDescription pSessionDescription) {
    MEMSET(pSessionDescription, 0x00, SIZEOF(SessionDescription));

    pSessionDescription->version = 2;

    STRCPY(pSessionDescription->sdpOrigin.userName, "-");
    pSessionDescription->sdpOrigin.sessionId = 1904080082932320671;
    pSessionDescription->sdpOrigin.sessionVersion = 2;
    STRCPY(pSessionDescription->sdpOrigin.sdpConnectionInformation.networkType, "IN");
    STRCPY(pSessionDescription->sdpOrigin.sdpConnectionInformation.addressType, "IP4");
    STRCPY(pSessionDescription->sdpOrigin.sdpConnectionInformation.connectionAddress, "127.0.0.1");

    STRCPY(pSessionDescription->sessionName, "-");

    pSessionDescription->timeDescriptionCount = 1;
    pSessionDescription->sdpTimeDescription[0].startTime = 0;
    pSessionDescription->sdpTimeDescription[0].stopTime = 0;

    pSessionDescription->sessionAttributesCount = 2;
    STRCPY(pSessionDescription->sdpAttributes[0].attributeName, "group");
    STRCPY(pSessionDescription->sdpAttributes[0].attributeValue, "BUNDLE 0 1");

    STRCPY(pSessionDescription->sdpAttributes[1].attributeName, "msid-semantic");
    STRCPY(pSessionDescription->sdpAttributes[1].attributeValue, " WMS f327e13b-3518-47fc-8b53-9cf74d22d03e");
};

TEST_F(SdpApiTest, serializeSessionDescription_NoMedia)
{
    CHAR sessionDescriptionNoMedia[] = R"(v=2
o=- 1904080082932320671 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1
a=msid-semantic: WMS f327e13b-3518-47fc-8b53-9cf74d22d03e
)";

    SessionDescription sessionDescription;
    UINT32 buff_len = 0, invalid_buffer_len = 5;
    const UINT32 expectedLen = ARRAY_SIZE(sessionDescriptionNoMedia) + 6;
    std::unique_ptr<CHAR[]> buff(new CHAR[expectedLen]);

    populate_session_description(&sessionDescription);

    EXPECT_EQ(serializeSessionDescription(&sessionDescription, NULL, &buff_len), STATUS_SUCCESS);
    EXPECT_EQ(buff_len, expectedLen);

    std::fill_n(buff.get(), buff_len, '\0');

    EXPECT_EQ(serializeSessionDescription(&sessionDescription, buff.get(), &invalid_buffer_len), STATUS_BUFFER_TOO_SMALL);

    EXPECT_EQ(serializeSessionDescription(&sessionDescription, buff.get(), &buff_len), STATUS_SUCCESS);
    EXPECT_STREQ(buff.get(), (PCHAR)(lfToCRLF(sessionDescriptionNoMedia, ARRAY_SIZE(sessionDescriptionNoMedia) - 1).c_str()));
}

TEST_F(SdpApiTest, serializeSessionDescription_Media)
{
    CHAR sessionDescriptionNoMedia[] = R"(v=2
o=- 1904080082932320671 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1
a=msid-semantic: WMS f327e13b-3518-47fc-8b53-9cf74d22d03e
m=audio 3554 UDP/TLS/RTP/SAVPF 111 103 9 102 0 8 105 13 110 113 126
a=candidate:1682923840 1 udp 2113937151 10.111.144.78 63135 typ host generation 0 network-cost 999
m=video 15632 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 127 125 104
a=ssrc:45567500 cname:AZdzrek14WN2tYrw
)";

    SessionDescription sessionDescription;
    UINT32 buff_len = 0, invalid_buffer_len = 5;
    const UINT32 expectedLen = ARRAY_SIZE(sessionDescriptionNoMedia) + 10;
    std::unique_ptr<CHAR[]> buff(new CHAR[expectedLen]);

    populate_session_description(&sessionDescription);

    sessionDescription.mediaCount = 2;

    STRCPY(sessionDescription.mediaDescriptions[0].mediaName, "audio 3554 UDP/TLS/RTP/SAVPF 111 103 9 102 0 8 105 13 110 113 126");
    sessionDescription.mediaDescriptions[0].mediaAttributesCount = 1;

    STRCPY(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeName, "candidate");
    STRCPY(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeValue,
           "1682923840 1 udp 2113937151 10.111.144.78 63135 typ host generation 0 network-cost 999");

    STRCPY(sessionDescription.mediaDescriptions[1].mediaName, "video 15632 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 127 125 104");
    sessionDescription.mediaDescriptions[1].mediaAttributesCount = 1;

    STRCPY(sessionDescription.mediaDescriptions[1].sdpAttributes[0].attributeName, "ssrc");
    STRCPY(sessionDescription.mediaDescriptions[1].sdpAttributes[0].attributeValue, "45567500 cname:AZdzrek14WN2tYrw");

    EXPECT_EQ(serializeSessionDescription(&sessionDescription, NULL, &buff_len), STATUS_SUCCESS);
    EXPECT_EQ(buff_len, expectedLen);

    std::fill_n(buff.get(), buff_len, '\0');

    EXPECT_EQ(serializeSessionDescription(&sessionDescription, buff.get(), &invalid_buffer_len), STATUS_BUFFER_TOO_SMALL);

    EXPECT_EQ(serializeSessionDescription(&sessionDescription, buff.get(), &buff_len), STATUS_SUCCESS);
    EXPECT_STREQ(buff.get(), (PCHAR) lfToCRLF(sessionDescriptionNoMedia, ARRAY_SIZE(sessionDescriptionNoMedia) - 1).c_str());
}

TEST_F(SdpApiTest, serializeSessionDescription_AttributeOverflow)
{
    std::string sessionDescriptionNoMedia = R"(v=2
o=- 1904080082932320671 2 IN IP4 127.0.0.1
s=-
t=0 0
)";

    for (auto i = 0; i <= MAX_SDP_ATTRIBUTES_COUNT + 1; i++) {
        sessionDescriptionNoMedia += "a=b\n";
    }

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    auto converted = lfToCRLF((PCHAR) sessionDescriptionNoMedia.c_str(), sessionDescriptionNoMedia.size());
    EXPECT_EQ(deserializeSessionDescription(&sessionDescription, (PCHAR) converted.c_str()), STATUS_SDP_ATTRIBUTE_MAX_EXCEEDED);
}

TEST_F(SdpApiTest, setTransceiverPayloadTypes_NoRtxType)
{
    PHashTable pCodecTable;
    PHashTable pRtxTable;
    PDoubleList pTransceivers;
    KvsRtpTransceiver transceiver;
    MEMSET(&transceiver, 0x00, SIZEOF(KvsRtpTransceiver));
    transceiver.sender.track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    transceiver.sender.track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    transceiver.transceiver.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    transceiver.sender.packetBuffer = NULL;
    transceiver.sender.retransmitter = NULL;
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pCodecTable));
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pCodecTable, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, 1));
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pRtxTable));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&pTransceivers));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(pTransceivers, (UINT64)(&transceiver)));
    EXPECT_EQ(STATUS_SUCCESS, setTransceiverPayloadTypes(pCodecTable, pRtxTable, pTransceivers));
    EXPECT_EQ(transceiver.pRollingBufferConfig->rollingBufferDurationSec, DEFAULT_ROLLING_BUFFER_DURATION_IN_SECONDS);
    EXPECT_EQ(transceiver.pRollingBufferConfig->rollingBufferBitratebps, DEFAULT_EXPECTED_VIDEO_BIT_RATE);
    EXPECT_EQ(1, transceiver.sender.payloadType);
    EXPECT_NE((PRtpRollingBuffer) NULL, transceiver.sender.packetBuffer);
    EXPECT_NE((PRetransmitter) NULL, transceiver.sender.retransmitter);
    hashTableFree(pCodecTable);
    hashTableFree(pRtxTable);

    freeRollingBufferConfig(transceiver.pRollingBufferConfig);
    freeRtpRollingBuffer(&transceiver.sender.packetBuffer);
    freeRetransmitter(&transceiver.sender.retransmitter);
    doubleListFree(pTransceivers);
}

TEST_F(SdpApiTest, setTransceiverPayloadTypes_HasRtxType)
{
    PHashTable pCodecTable;
    PHashTable pRtxTable;
    PDoubleList pTransceivers;
    KvsRtpTransceiver transceiver;
    MEMSET(&transceiver, 0x00, SIZEOF(KvsRtpTransceiver));
    transceiver.sender.track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    transceiver.sender.track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    transceiver.transceiver.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    transceiver.sender.packetBuffer = NULL;
    transceiver.sender.retransmitter = NULL;
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pCodecTable));
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pCodecTable, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, 1));
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pRtxTable));
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pRtxTable, RTC_RTX_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, 2));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&pTransceivers));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(pTransceivers, (UINT64)(&transceiver)));
    EXPECT_EQ(STATUS_SUCCESS, setTransceiverPayloadTypes(pCodecTable, pRtxTable, pTransceivers));
    EXPECT_EQ(1, transceiver.sender.payloadType);
    EXPECT_EQ(2, transceiver.sender.rtxPayloadType);
    EXPECT_NE((PRtpRollingBuffer) NULL, transceiver.sender.packetBuffer);
    EXPECT_NE((PRetransmitter) NULL, transceiver.sender.retransmitter);
    hashTableFree(pCodecTable);
    hashTableFree(pRtxTable);
    freeRollingBufferConfig(transceiver.pRollingBufferConfig);
    freeRtpRollingBuffer(&transceiver.sender.packetBuffer);
    freeRetransmitter(&transceiver.sender.retransmitter);
    doubleListFree(pTransceivers);
}

// A renegotiation runs setTransceiverPayloadTypes() again. The RTX stream keeps its SSRC, so its
// sequence number must continue (RFC 4588 section 4).
TEST_F(SdpApiTest, setTransceiverPayloadTypes_KeepsRtxSequenceNumber)
{
    PHashTable pCodecTable;
    PHashTable pRtxTable;
    PDoubleList pTransceivers;
    KvsRtpTransceiver transceiver;
    MEMSET(&transceiver, 0x00, SIZEOF(KvsRtpTransceiver));
    transceiver.sender.track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    transceiver.sender.track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    transceiver.transceiver.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    transceiver.sender.rtxSequenceNumber = 1234;
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pCodecTable));
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pCodecTable, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, 1));
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pRtxTable));
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pRtxTable, RTC_RTX_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, 2));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&pTransceivers));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(pTransceivers, (UINT64) (&transceiver)));

    EXPECT_EQ(STATUS_SUCCESS, setTransceiverPayloadTypes(pCodecTable, pRtxTable, pTransceivers));
    EXPECT_EQ(1234, transceiver.sender.rtxSequenceNumber);
    EXPECT_EQ(STATUS_SUCCESS, setTransceiverPayloadTypes(pCodecTable, pRtxTable, pTransceivers));
    EXPECT_EQ(1234, transceiver.sender.rtxSequenceNumber);

    hashTableFree(pCodecTable);
    hashTableFree(pRtxTable);
    freeRollingBufferConfig(transceiver.pRollingBufferConfig);
    freeRtpRollingBuffer(&transceiver.sender.packetBuffer);
    freeRetransmitter(&transceiver.sender.retransmitter);
    doubleListFree(pTransceivers);
}

// VP8 is affected by the same media-codec vs RTX-codec enum mismatch (RTC_CODEC_VP8 = 3, RTC_RTX_CODEC_VP8 = 2).
// The rtxTable is keyed by RTC_RTX_CODEC_VP8; setTransceiverPayloadTypes() must map to it and resolve rtxPayloadType.
TEST_F(SdpApiTest, setTransceiverPayloadTypes_HasRtxType_VP8)
{
    PHashTable pCodecTable;
    PHashTable pRtxTable;
    PDoubleList pTransceivers;
    KvsRtpTransceiver transceiver;
    MEMSET(&transceiver, 0x00, SIZEOF(KvsRtpTransceiver));
    transceiver.sender.track.codec = RTC_CODEC_VP8;
    transceiver.sender.track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    transceiver.transceiver.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    transceiver.sender.packetBuffer = NULL;
    transceiver.sender.retransmitter = NULL;
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pCodecTable));
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pCodecTable, RTC_CODEC_VP8, 1));
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pRtxTable));
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pRtxTable, RTC_RTX_CODEC_VP8, 2));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&pTransceivers));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(pTransceivers, (UINT64)(&transceiver)));
    EXPECT_EQ(STATUS_SUCCESS, setTransceiverPayloadTypes(pCodecTable, pRtxTable, pTransceivers));
    EXPECT_EQ(1, transceiver.sender.payloadType);
    // rtxPayloadType must resolve to the distinct value (2), not stay equal to payloadType (which would mean plain resend).
    EXPECT_EQ(2, transceiver.sender.rtxPayloadType);
    EXPECT_NE((PRtpRollingBuffer) NULL, transceiver.sender.packetBuffer);
    EXPECT_NE((PRetransmitter) NULL, transceiver.sender.retransmitter);
    hashTableFree(pCodecTable);
    hashTableFree(pRtxTable);
    freeRollingBufferConfig(transceiver.pRollingBufferConfig);
    freeRtpRollingBuffer(&transceiver.sender.packetBuffer);
    freeRetransmitter(&transceiver.sender.retransmitter);
    doubleListFree(pTransceivers);
}

TEST_F(SdpApiTest, setTransceiverPayloadTypes_HasRtxType_H265)
{
    PHashTable pCodecTable;
    PHashTable pRtxTable;
    PDoubleList pTransceivers;
    KvsRtpTransceiver transceiver;
    MEMSET(&transceiver, 0x00, SIZEOF(KvsRtpTransceiver));
    transceiver.sender.track.codec = RTC_CODEC_H265;
    transceiver.sender.track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    transceiver.transceiver.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
    transceiver.sender.packetBuffer = NULL;
    transceiver.sender.retransmitter = NULL;
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pCodecTable));
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pCodecTable, RTC_CODEC_H265, 1));
    EXPECT_EQ(STATUS_SUCCESS, hashTableCreate(&pRtxTable));
    // The rtxTable must be keyed by the RTX-codec enum (RTC_RTX_CODEC_H265), NOT the media-codec enum
    // (RTC_CODEC_H265) — the two enums have different numbering (H265: 7 vs 3). This mirrors how the
    // production code populates the table in setPayloadTypesFromOffer(). A prior version of this test
    // seeded RTC_CODEC_H265 here, which masked a bug where setTransceiverPayloadTypes() looked the table
    // up with the wrong key and silently fell back to plain resend for H265.
    EXPECT_EQ(STATUS_SUCCESS, hashTablePut(pRtxTable, RTC_RTX_CODEC_H265, 2));
    EXPECT_EQ(STATUS_SUCCESS, doubleListCreate(&pTransceivers));
    EXPECT_EQ(STATUS_SUCCESS, doubleListInsertItemHead(pTransceivers, (UINT64)(&transceiver)));
    EXPECT_EQ(STATUS_SUCCESS, setTransceiverPayloadTypes(pCodecTable, pRtxTable, pTransceivers));
    EXPECT_EQ(1, transceiver.sender.payloadType);
    // RTX must resolve to the distinct payload type (2), i.e. rtxPayloadType != payloadType.
    EXPECT_EQ(2, transceiver.sender.rtxPayloadType);
    EXPECT_NE((PRtpRollingBuffer) NULL, transceiver.sender.packetBuffer);
    EXPECT_NE((PRetransmitter) NULL, transceiver.sender.retransmitter);
    hashTableFree(pCodecTable);
    hashTableFree(pRtxTable);
    freeRollingBufferConfig(transceiver.pRollingBufferConfig);
    freeRtpRollingBuffer(&transceiver.sender.packetBuffer);
    freeRetransmitter(&transceiver.sender.retransmitter);
    doubleListFree(pTransceivers);
}

TEST_F(SdpApiTest, populateSingleMediaSection_TestTxSendRecv)
{
    PRtcPeerConnection offerPc = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);

    RtcMediaStreamTrack track;
    PRtcRtpTransceiver pTransceiver;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;

    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));

    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInit));
    EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendrecv", sessionDescriptionInit.sdp);

    std::string offerSdp(sessionDescriptionInit.sdp);

    // check nack and nack pli lines
    std::string::size_type posPliOnly = offerSdp.find(m_rtcp_h264_nack_line);
    std::string::size_type posPliNack = offerSdp.find(m_rtcp_h264_nack_pli_line);
    EXPECT_NE(posPliOnly, posPliNack);
    EXPECT_NE(posPliOnly, std::string::npos);
    EXPECT_NE(posPliNack, std::string::npos);

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}

TEST_F(SdpApiTest, populateSingleMediaSection_TestTxSendRecvMaxTransceivers)
{
    PRtcPeerConnection offerPc = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);

    RtcMediaStreamTrack track;
    PRtcRtpTransceiver pTransceiver;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;

    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));

    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    // Max transceivers
    for (UINT32 i = 0; i < MAX_SDP_SESSION_MEDIA_COUNT - 1; i++) {
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));
    }

    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInit));
    EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendrecv", sessionDescriptionInit.sdp);

    // Adding one more should fail
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));
    EXPECT_EQ(STATUS_SESSION_DESCRIPTION_MAX_MEDIA_COUNT, createOffer(offerPc, &sessionDescriptionInit));

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}

#ifdef ENABLE_DATA_CHANNEL
// Validates that (MAX_SDP_SESSION_MEDIA_COUNT - 1) transceivers succeed with data channel enabled,
// since data channel consumes 1 slot. Adding one more should exceed the limit.
TEST_F(SdpApiTest, populateSingleMediaSection_MaxTransceiversWithDataChannel)
{
    PRtcPeerConnection offerPc = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);

    RtcMediaStreamTrack track;
    PRtcRtpTransceiver pTransceiver;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;

    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));
    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsStream");
    STRCPY(track.trackId, "videoTrack");

    // Fill all slots except one reserved for data channel
    for (UINT32 i = 0; i < MAX_SDP_SESSION_MEDIA_COUNT - 1; i++) {
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));
    }

    // (MAX_SDP_SESSION_MEDIA_COUNT - 1) transceivers + 1 data channel = MAX_SDP_SESSION_MEDIA_COUNT
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInit));
    EXPECT_PRED_FORMAT2(testing::IsSubstring, "m=video", sessionDescriptionInit.sdp);
    EXPECT_PRED_FORMAT2(testing::IsSubstring, "m=application", sessionDescriptionInit.sdp);

    // Adding one more transceiver should exceed the limit
    STRCPY(track.trackId, "extraTrack");
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));
    EXPECT_EQ(STATUS_SESSION_DESCRIPTION_MAX_MEDIA_COUNT, createOffer(offerPc, &sessionDescriptionInit));

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}
#endif

TEST_F(SdpApiTest, populateSingleMediaSection_TestTxSendOnly)
{
    PRtcPeerConnection offerPc = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);

    RtcMediaStreamTrack track;
    PRtcRtpTransceiver pTransceiver;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY;

    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));

    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInit));
    EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendonly", sessionDescriptionInit.sdp);

    std::string offerSdp(sessionDescriptionInit.sdp);

    // check nack and nack pli lines
    std::string::size_type posPliOnly = offerSdp.find(m_rtcp_h264_nack_line);
    std::string::size_type posPliNack = offerSdp.find(m_rtcp_h264_nack_pli_line);
    EXPECT_NE(posPliOnly, posPliNack);
    EXPECT_NE(posPliOnly, std::string::npos);
    EXPECT_NE(posPliNack, std::string::npos);

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}

TEST_F(SdpApiTest, populateSingleMediaSection_TestTxSendOnly_H265)
{
    PRtcPeerConnection offerPc = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);

    RtcMediaStreamTrack track;
    PRtcRtpTransceiver pTransceiver;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY;

    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));

    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H265;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInit));
    EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendonly", sessionDescriptionInit.sdp);

    std::string offerSdp(sessionDescriptionInit.sdp);

    // check nack and nack pli lines
    std::string::size_type posPliOnly = offerSdp.find(m_rtcp_h265_nack_line);
    std::string::size_type posPliNack = offerSdp.find(m_rtcp_h265_nack_pli_line);
    EXPECT_NE(posPliOnly, posPliNack);
    EXPECT_NE(posPliOnly, std::string::npos);
    EXPECT_NE(posPliNack, std::string::npos);

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}

TEST_F(SdpApiTest, populateSingleMediaSection_TestTxRecvOnly)
{
    PRtcPeerConnection offerPc = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);

    RtcMediaStreamTrack track;
    PRtcRtpTransceiver pTransceiver;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;

    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));

    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInit));
    EXPECT_PRED_FORMAT2(testing::IsSubstring, "recvonly", sessionDescriptionInit.sdp);

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}

TEST_F(SdpApiTest, populateSingleMediaSection_TestTxRecvOnlyStreamNull)
{
    PRtcPeerConnection offerPc = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    PRtcRtpTransceiver pTransceiver;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;

    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(offerPc, NULL, &rtcRtpTransceiverInit, &pTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInit));
    EXPECT_PRED_FORMAT2(testing::IsSubstring, "recvonly", sessionDescriptionInit.sdp);

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}

TEST_F(SdpApiTest, populateSingleMediaSection_TestPayloadNoFmtp)
{
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96 102
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:1
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtpmap:102 H264/90000
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        PRtcRtpTransceiver pRtcRtpTransceiver = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack rtcMediaStreamTrack;
        RtcRtpTransceiverInit rtcRtpTransceiverInit;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&rtcMediaStreamTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
        MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;
        rtcMediaStreamTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        rtcMediaStreamTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(rtcMediaStreamTrack.streamId, "myKvsVideoStream");
        STRCPY(rtcMediaStreamTrack.trackId, "myTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &rtcMediaStreamTrack, &rtcRtpTransceiverInit, &pRtcRtpTransceiver), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, (PCHAR) sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(TRUE, canTrickleIceCandidates(pRtcPeerConnection).value);
        EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        // SDK now advertises its own H264 fmtp on offer and answer regardless of what the peer sent.
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
                            rtcSessionDescriptionInit.sdp);

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

const auto sdpdata = R"(m=application 9 DTLS/SCTP 5000
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:0
a=sendrecv
a=sctpmap:5000 webrtc-datachannel 1024
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=candidate:foundation 1 udp 16777215 10.128.132.55 54118 typ relay raddr 0.0.0.0 rport 56317 generation 0
a=candidate:foundation 2 udp 16777215 10.128.132.55 54118 typ relay raddr 0.0.0.0 rport 56317 generation 0
a=end-of-candidates
a=candidate:foundation 1 udp 16777215 10.128.132.55 54118 typ relay raddr 0.0.0.0 rport 56317 generation 0
a=candidate:foundation 2 udp 16777215 10.128.132.55 54118 typ relay raddr 0.0.0.0 rport 56317 generation 0
a=end-of-candidates)";

const auto sdpvideo = R"(m=video 9 UDP/TLS/RTP/SAVPF 96
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:1
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=recvonly
a=candidate:foundation 1 udp 16777215 10.128.132.55 54118 typ relay raddr 0.0.0.0 rport 56317 generation 0
a=candidate:foundation 2 udp 16777215 10.128.132.55 54118 typ relay raddr 0.0.0.0 rport 56317 generation 0
a=end-of-candidates
a=candidate:foundation 1 udp 16777215 10.128.132.55 54118 typ relay raddr 0.0.0.0 rport 56317 generation 0
a=candidate:foundation 2 udp 16777215 10.128.132.55 54118 typ relay raddr 0.0.0.0 rport 56317 generation 0
a=end-of-candidates)";

const auto sdpaudio_sendrecv_mid0 = R"(m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 127.0.0.1
a=msid:myKvsVideoStream myAudioTrack
a=ssrc:1743019002 cname:4PhjhRU0oaDlWmxI
a=ssrc:1743019002 msid:myKvsVideoStream myAudioTrack
a=ssrc:1743019002 mslabel:myKvsVideoStream
a=ssrc:1743019002 label:myAudioTrack
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:10Po
a=ice-pwd:nwaL7P3ZiD6LKf/f2NRkvE+M
a=ice-options:trickle
a=setup:active
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:111 opus/48000/2
a=fmtp:111 minptime=10;useinbandfec=1
a=rtcp-fb:111 nack)";

static std::string buildSdpWithMediaCount(UINT32 mediaCount)
{
    auto sdp = std::string("v=0\r\n"
                           "o=- 481034601 1588366671 IN IP4 0.0.0.0\r\n"
                           "s=-\r\n"
                           "t=0 0\r\n"
                           "a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5\r\n"
                           "a=group:BUNDLE");
    for (UINT32 i = 0; i < mediaCount; i++) {
        sdp += " " + std::to_string(i);
    }
    sdp += "\r\n";
    for (UINT32 i = 0; i < mediaCount; i++) {
        sdp += sdpvideo;
        sdp += "\r\n";
    }
    return sdp;
}

TEST_F(SdpApiTest, maxVideoTracksWithSameCodec_AtLimit)
{
    auto offer = buildSdpWithMediaCount(MAX_SDP_SESSION_MEDIA_COUNT);
    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, (PCHAR) offer.c_str()));
    EXPECT_EQ(sessionDescription.mediaCount, MAX_SDP_SESSION_MEDIA_COUNT);
}

TEST_F(SdpApiTest, maxVideoTracksWithSameCodec_OverLimit)
{
    auto offer = buildSdpWithMediaCount(MAX_SDP_SESSION_MEDIA_COUNT + 1);
    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SESSION_DESCRIPTION_MAX_MEDIA_COUNT, deserializeSessionDescription(&sessionDescription, (PCHAR) offer.c_str()));
}

// if offer is recvonly answer must be sendonly
TEST_F(SdpApiTest, oneVideoTrack_ValidateDirectionInAnswer)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0
)");

    offer += sdpvideo;
    offer += "\n";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track1{};
        PRtcRtpTransceiver transceiver1 = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track1.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track1.codec = RTC_CODEC_VP8;
        STRNCPY(track1.streamId, "stream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track1.trackId, "track1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track1, nullptr, &transceiver1));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendonly", answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsNotSubstring, "sendrecv", answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsNotSubstring, "recvonly", answerSdp.sdp);

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// uses words "audio video data" instead of "0 1 2" for session attributes. Sends an offer, expects the answer sdp 
// to contain "audio video data" as sent in the offer
TEST_F(SdpApiTest, offerWithMediaNameInBundle)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE audio video data
)");

    offer += sdpaudio_sendrecv_mid0;
    offer += "\n";
    offer += sdpvideo;
    offer += "\n";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track1{};
        RtcMediaStreamTrack track2{};
        PRtcRtpTransceiver transceiver1 = nullptr;
        PRtcRtpTransceiver transceiver2 = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track1.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track1.codec = RTC_CODEC_VP8;
        STRNCPY(track1.streamId, "videoStream", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track1.trackId, "videoTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        track2.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        track2.codec = RTC_CODEC_OPUS;
        STRNCPY(track2.streamId, "audioStream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track2.trackId, "audioTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));

        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track1, nullptr, &transceiver1));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track2, nullptr, &transceiver2));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendonly", answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendrecv", answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "group:BUNDLE audio video data", answerSdp.sdp);

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// Test out unknown codec, unknown rtpmap and seen tranceiver hash map for correct sizing
TEST_F(SdpApiTest, fakeTransceiverTest)
{
    auto offerBase = std::string(R"(v=0
o=- 2414510623331460048 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1
a=extmap-allow-mixed
a=msid-semantic: WMS 2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84)");

    auto audioSdp = std::string(R"(m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=setup:actpass
a=mid:0
a=extmap:1 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=sendrecv
a=msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 757d07a0-892a-46e7-a13d-b43fc3ef68c7
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=rtcp-fb:111 transport-cc
a=fmtp:111 minptime=10;useinbandfec=1
a=ssrc:331864867 cname:jyxeGEm09Qe6m8dq
a=ssrc:331864867 msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 757d07a0-892a-46e7-a13d-b43fc3ef68c7
    )");

    auto videoSdp = std::string(R"(m=video 9 UDP/TLS/RTP/SAVPF 96 97 102 103 104 105
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:1
a=sendrecv
a=msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 8c1b020b-e6ab-4002-8450-b816ebff0219
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtpmap:97 rtx/90000
a=fmtp:97 apt=96
a=rtpmap:102 H264/90000
a=fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42001f
a=rtpmap:103 rtx/90000
a=fmtp:103 apt=102
a=rtpmap:104 H264/90000
a=fmtp:104 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42001f
a=rtpmap:105 rtx/90000
a=fmtp:105 apt=104
a=ssrc-group:FID 2039979579 916070044
a=ssrc:2039979579 cname:jyxeGEm09Qe6m8dq
a=ssrc:2039979579 msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 8c1b020b-e6ab-4002-8450-b816ebff0219
a=ssrc:916070044 cname:jyxeGEm09Qe6m8dq
a=ssrc:916070044 msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 8c1b020b-e6ab-4002-8450-b816ebff0219
    )");

    auto unsupportedVideoSdp = std::string(R"(m=video 9 UDP/TLS/RTP/SAVPF 200 230 250 270
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:1
a=sendrecv
a=msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 8c1b020b-e6ab-4002-8450-b816ebff0219
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:200 abc/90000
a=rtpmap:230 abc/90000
a=fmtp:230 apt=0
a=rtpmap:250 xyz/90000
a=rtpmap:270 xyz/90000
a=fmtp:270 apt=100
a=ssrc:916070099 msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 8c1b020b-e6ab-4002-8450-b816ebff0219
    )");

    auto unsupportedAudioSdp = std::string(R"(m=audio 9 UDP/TLS/RTP/SAVPF 500
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=setup:actpass
a=mid:0
a=extmap:1 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=sendrecv
a=msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 757d07a0-892a-46e7-a13d-b43fc3ef68c7
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=rtcp-fb:111 transport-cc
a=fmtp:111 minptime=10;useinbandfec=1
a=ssrc:331864867 cname:jyxeGEm09Qe6m8dq
a=ssrc:331864867 msid:2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84 757d07a0-892a-46e7-a13d-b43fc3ef68c7
    )");

    offerBase += "\n";
    offerBase += audioSdp;
    offerBase += "\n";
    offerBase += videoSdp;
    offerBase += "\n";
    offerBase += unsupportedVideoSdp;
    offerBase += "\n";
    offerBase += unsupportedVideoSdp;
    offerBase += "\n";
    offerBase += unsupportedAudioSdp;
    offerBase += "\n";

    assertLFAndCRLF((PCHAR) offerBase.c_str(), offerBase.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track1{};
        RtcMediaStreamTrack track2{};
        PRtcRtpTransceiver transceiver1 = nullptr;
        PRtcRtpTransceiver transceiver2 = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track1.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        track1.codec = RTC_CODEC_OPUS;
        STRNCPY(track1.streamId, "audioStream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track1.trackId, "audioTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        track2.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        track2.codec = RTC_CODEC_OPUS;
        STRNCPY(track2.streamId, "videoStream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track2.trackId, "videoTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));

        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track1, nullptr, &transceiver1));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track2, nullptr, &transceiver2));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::regex pattern("m=[^\\s]*");
        std::string answerSdpString = std::string(answerSdp.sdp);
        auto words_begin = std::sregex_iterator(answerSdpString.begin(), answerSdpString.end(), pattern);
        auto words_end = std::sregex_iterator();

        int count = std::distance(words_begin, words_end);
        EXPECT_EQ(count, 5);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "fakeStream", answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "fakeTrack", answerSdp.sdp);
        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });

    // Add more media lines to exceed MAX_SDP_SESSION_MEDIA_COUNT
    offerBase += unsupportedAudioSdp;
    offerBase += "\n";
    offerBase += unsupportedAudioSdp;
    offerBase += "\n";

    assertLFAndCRLF((PCHAR) offerBase.c_str(), offerBase.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcSessionDescriptionInit offerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));

        EXPECT_EQ(STATUS_SESSION_DESCRIPTION_MAX_MEDIA_COUNT, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}


// When multiple remote media sections map to fake transceivers, each should get a unique
// stream/track ID (e.g. fakeStream0/fakeTrack0, fakeStream1/fakeTrack1), no collisions.
TEST_F(SdpApiTest, fakeTransceiverUniqueIds_noDuplicateStreamTrackIds)
{
    auto offer = std::string(R"(v=0
o=- 2414510623331460048 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1
a=extmap-allow-mixed
a=msid-semantic: WMS 2e3ca9ff-0c7e-4b9d-9471-2ce80de74b84
m=video 9 UDP/TLS/RTP/SAVPF 200
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:200 unsupportedCodec/90000
a=ssrc:111111111 cname:test
a=ssrc:111111111 msid:stream1 track1
m=audio 9 UDP/TLS/RTP/SAVPF 201
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:1
a=sendrecv
a=rtcp-mux
a=rtpmap:201 unsupportedAudioCodec/48000/2
a=ssrc:222222222 cname:test
a=ssrc:222222222 msid:stream2 track2
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answerStr(answerSdp.sdp);

        // Each fake transceiver should get a unique index-suffixed ID.
        // Media section 0 -> fakeStream0/fakeTrack0, media section 1 -> fakeStream1/fakeTrack1
        EXPECT_NE(std::string::npos, answerStr.find("fakeStream0"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeTrack0"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeStream1"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeTrack1"));

        // Verify there's no un-indexed "fakeStream " (without a digit suffix) which would indicate collision
        // The pattern "fakeStream " (with trailing space) would be the msid format: "fakeStream fakeTrack"
        EXPECT_EQ(std::string::npos, answerStr.find("fakeStream fakeTrack"));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// 4 unsupported video m-lines + 1 supported audio m-line (matched by a local transceiver).
// Only the 4 video sections should produce fake transceivers with unique indexed IDs.
// The audio section should match normally and not produce a fake transceiver.
TEST_F(SdpApiTest, fakeTransceiverUniqueIds_fourVideoOneSupportedAudio)
{
    auto offer = std::string(R"(v=0
o=- 2414510623331460048 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1 2 3 4
a=extmap-allow-mixed
a=msid-semantic: WMS teststream
m=video 9 UDP/TLS/RTP/SAVPF 200
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:200 unsupportedVideoCodecA/90000
a=ssrc:111111111 cname:test
a=ssrc:111111111 msid:teststream track0
m=video 9 UDP/TLS/RTP/SAVPF 201
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:1
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:201 unsupportedVideoCodecB/90000
a=ssrc:222222222 cname:test
a=ssrc:222222222 msid:teststream track1
m=video 9 UDP/TLS/RTP/SAVPF 202
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:2
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:202 unsupportedVideoCodecC/90000
a=ssrc:333333333 cname:test
a=ssrc:333333333 msid:teststream track2
m=video 9 UDP/TLS/RTP/SAVPF 203
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:3
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:203 unsupportedVideoCodecD/90000
a=ssrc:444444444 cname:test
a=ssrc:444444444 msid:teststream track3
m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:4
a=sendrecv
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=ssrc:555555555 cname:test
a=ssrc:555555555 msid:teststream track4
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack audioTrack{};
        PRtcRtpTransceiver transceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        audioTrack.codec = RTC_CODEC_OPUS;
        STRNCPY(audioTrack.streamId, "myAudioStream", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(audioTrack.trackId, "myAudioTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &audioTrack, nullptr, &transceiver));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answerStr(answerSdp.sdp);

        // The 4 unsupported video m-lines (indices 0-3) should each produce a unique fake transceiver
        EXPECT_NE(std::string::npos, answerStr.find("fakeStream0"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeTrack0"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeStream1"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeTrack1"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeStream2"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeTrack2"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeStream3"));
        EXPECT_NE(std::string::npos, answerStr.find("fakeTrack3"));

        // The audio m-line (index 4) matched a real transceiver, so no fakeStream4/fakeTrack4
        EXPECT_EQ(std::string::npos, answerStr.find("fakeStream4"));
        EXPECT_EQ(std::string::npos, answerStr.find("fakeTrack4"));

        // The real audio transceiver's stream ID should be present
        EXPECT_NE(std::string::npos, answerStr.find("myAudioStream"));

        // No un-indexed collision
        EXPECT_EQ(std::string::npos, answerStr.find("fakeStream fakeTrack"));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// if offer (remote) contains video m-line only then answer (local) should contain video m-line only
// even if local side has other transceivers, i.e. audio
TEST_F(SdpApiTest, offerMediaMultipleDirections_validateAnswerCorrectMatchingDirections)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0
)");

    offer += sdpaudio_sendrecv_mid0;
    offer += "\n";
    offer += sdpvideo;
    offer += "\n";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track1{};
        RtcMediaStreamTrack track2{};
        PRtcRtpTransceiver transceiver1 = nullptr;
        PRtcRtpTransceiver transceiver2 = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track1.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track1.codec = RTC_CODEC_VP8;
        STRNCPY(track1.streamId, "videoStream", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track1.trackId, "videoTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        track2.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        track2.codec = RTC_CODEC_OPUS;
        STRNCPY(track2.streamId, "audioStream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track2.trackId, "audioTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));

        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track1, nullptr, &transceiver1));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track2, nullptr, &transceiver2));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendonly", answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "sendrecv", answerSdp.sdp);

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// scenario: zero-initialize the struct and don't set the direction property
TEST_F(SdpApiTest, addTransceiverNoDirection_thenDefaultToSendRecv)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0 1
m=video 9 UDP/TLS/RTP/SAVPF 96
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:0
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=sendrecv
m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:1
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=sendrecv
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack videoTrack{}, audioTrack{};
        PRtcRtpTransceiver videoTransceiver = nullptr, audioTransceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{}, answerSdp{};
        RtcRtpTransceiverInit videoInit{}, audioInit{};

        MEMSET(&videoInit, 0x00, SIZEOF(videoInit));
        MEMSET(&audioInit, 0x00, SIZEOF(videoInit));

        videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(videoTrack.streamId, "videoStream");
        STRCPY(videoTrack.trackId, "videoTrack");
        // no direction (leave as 0)

        audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        audioTrack.codec = RTC_CODEC_OPUS;
        STRCPY(audioTrack.streamId, "audioStream");
        STRCPY(audioTrack.trackId, "audioTrack");
        audioInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_MAX;

        offerSdp.type = SDP_TYPE_OFFER;
        STRCPY(offerSdp.sdp, sdp);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &videoTrack, &videoInit, &videoTransceiver));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &audioTrack, &audioInit, &audioTransceiver));
        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer(answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "m=video", answer);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "m=audio", answer);

        // Find positions of media sections
        size_t videoPos = answer.find("m=video");
        size_t audioPos = answer.find("m=audio");

        // Find direction attributes, searching from each media section start
        size_t videoSendonly = answer.find("a=sendrecv", videoPos);
        size_t audioSendrecv = answer.find("a=sendrecv", audioPos);

        // Verify video has sendrecv (offer sendrecv + answer sendrecv = sendrecv)
        EXPECT_NE(videoSendonly, std::string::npos);
        EXPECT_LT(videoSendonly, audioPos); // sendrecv must be before audio section (i.e., in video section)

        // Verify audio has sendrecv (offer sendrecv + answer sendrecv = sendrecv)
        EXPECT_NE(audioSendrecv, std::string::npos);
        EXPECT_GT(audioSendrecv, audioPos); // sendrecv must be after audio section start (i.e., in audio section)

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

// if offer (remote) contains video m-line only then answer (local) should contain video m-line only
// even if local side has other transceivers, i.e. audio
TEST_F(SdpApiTest, videoOnlyOffer_validateNoAudioInAnswer)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0
)");

    offer += sdpvideo;
    offer += "\n";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track1{};
        RtcMediaStreamTrack track2{};
        PRtcRtpTransceiver transceiver1 = nullptr;
        PRtcRtpTransceiver transceiver2 = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track1.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track1.codec = RTC_CODEC_VP8;
        STRNCPY(track1.streamId, "videoStream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track1.trackId, "videoTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        track2.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        track2.codec = RTC_CODEC_OPUS;
        STRNCPY(track2.streamId, "audioStream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track2.trackId, "audioTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));

        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track1, nullptr, &transceiver1));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track2, nullptr, &transceiver2));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        EXPECT_PRED_FORMAT2(testing::IsSubstring, "video", answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsNotSubstring, "audio", answerSdp.sdp);

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// i receive offer for two video tracks with the same codec
// i add two transceivers with VP8 tracks
// expected answer MUST contain two different ssrc
TEST_F(SdpApiTest, twoVideoTracksWithSameCodec)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0 1 2
a=ice-options:trickle
)");
    offer += sdpdata;
    offer += "\n";
    offer += sdpvideo;
    offer += "\n";
    offer += sdpvideo;
    offer += "\n";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track1{};
        RtcMediaStreamTrack track2{};
        PRtcRtpTransceiver transceiver1 = nullptr;
        PRtcRtpTransceiver transceiver2 = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track1.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track1.codec = RTC_CODEC_VP8;
        STRNCPY(track1.streamId, "stream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track1.trackId, "track1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        track2.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track2.codec = RTC_CODEC_VP8;
        STRNCPY(track2.streamId, "stream2", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track2.trackId, "track2", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track1, nullptr, &transceiver1));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track2, nullptr, &transceiver2));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(TRUE, canTrickleIceCandidates(pRtcPeerConnection).value);
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer = answerSdp.sdp;
        std::set<std::string> ssrcLines;

        std::size_t current, previous = 0;
        current = answer.find("a=ssrc:");
        while (current != std::string::npos) {
            const auto pos = answer.find_first_of(' ', current);
            const auto& ssrc = answer.substr(current, pos - current);
            ssrcLines.insert(ssrc);
            previous = current + 1;
            current = answer.find("a=ssrc:", previous);
        }

        ASSERT_EQ(2, ssrcLines.size());

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// Returns the msid track id of every m=video section of an SDP, in m-line order.
static std::vector<std::string> videoMlineTrackIds(const std::string& sdp)
{
    std::vector<std::string> trackIds;
    std::istringstream lines(sdp);
    std::string line;
    BOOL inVideo = FALSE;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.rfind("m=", 0) == 0) {
            inVideo = line.rfind("m=video", 0) == 0;
            if (inVideo) {
                trackIds.emplace_back();
            }
        } else if (inVideo && line.rfind("a=msid:", 0) == 0) {
            trackIds.back() = line.substr(line.find(' ') + 1);
        }
    }
    return trackIds;
}

static std::string buildVideoOfferWithMlineCount(UINT32 mlineCount)
{
    std::string offer = "v=0\n"
                        "o=- 481034601 1588366671 IN IP4 0.0.0.0\n"
                        "s=-\n"
                        "t=0 0\n"
                        "a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5\n"
                        "a=group:BUNDLE";
    for (UINT32 i = 0; i < mlineCount; i++) {
        offer += " " + std::to_string(i);
    }
    offer += "\n";
    for (UINT32 i = 0; i < mlineCount; i++) {
        offer += "m=video 9 UDP/TLS/RTP/SAVPF 96\n"
                 "c=IN IP4 0.0.0.0\n"
                 "a=setup:actpass\n"
                 "a=mid:" +
            std::to_string(i) +
            "\n"
            "a=ice-ufrag:WWlXtoHfeAVCwqHc\n"
            "a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp\n"
            "a=rtcp-mux\n"
            "a=rtcp-rsize\n"
            "a=rtpmap:96 VP8/90000\n"
            "a=recvonly\n";
    }
    return offer;
}

static VOID addVp8Transceivers(PRtcPeerConnection pRtcPeerConnection, UINT32 count, std::vector<PRtcRtpTransceiver>& transceivers)
{
    for (UINT32 i = 0; i < count; i++) {
        RtcMediaStreamTrack track{};
        PRtcRtpTransceiver pTransceiver = nullptr;
        track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track.codec = RTC_CODEC_VP8;
        SNPRINTF(track.streamId, MAX_MEDIA_STREAM_ID_LEN, "stream%" PRIu32, i);
        SNPRINTF(track.trackId, MAX_MEDIA_STREAM_TRACK_ID_LEN, "track%" PRIu32, i);
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &pTransceiver));
        transceivers.push_back(pTransceiver);
    }
}

// Creates a peer connection with three VP8 transceivers track0..2 and returns its offer's video m-line track ids.
static std::vector<std::string> offerVideoTrackIds(BOOL keepTransceiverAddOrder)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcSessionDescriptionInit offerSdp{};
    std::vector<PRtcRtpTransceiver> transceivers;

    configuration.kvsRtcConfiguration.keepTransceiverAddOrder = keepTransceiverAddOrder;
    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
    addVp8Transceivers(pRtcPeerConnection, 3, transceivers);

    EXPECT_EQ(STATUS_SUCCESS, createOffer(pRtcPeerConnection, &offerSdp));

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    return videoMlineTrackIds(offerSdp.sdp);
}

// Answers a video offer from a peer connection with three VP8 transceivers track0..2, then calls check with the answer's
// video m-line track ids and the transceivers in add order, before the peer connection is freed.
static VOID answerVideoOffer(PCHAR sdp, BOOL keepTransceiverAddOrder,
                             const std::function<VOID(const std::vector<std::string>&, const std::vector<PRtcRtpTransceiver>&)>& check)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcSessionDescriptionInit offerSdp{};
    RtcSessionDescriptionInit answerSdp{};
    std::vector<PRtcRtpTransceiver> transceivers;

    configuration.kvsRtcConfiguration.keepTransceiverAddOrder = keepTransceiverAddOrder;
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
    addVp8Transceivers(pRtcPeerConnection, 3, transceivers);

    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));
    check(videoMlineTrackIds(answerSdp.sdp), transceivers);

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// JSEP (RFC 8829) section 5.2.1: with keepTransceiverAddOrder, the offer has one m-line per transceiver, in the order the
// transceivers were added.
TEST_F(SdpApiTest, createOffer_keepTransceiverAddOrder_sameCodecVideoMlinesFollowAddOrder)
{
    EXPECT_EQ((std::vector<std::string>{"track0", "track1", "track2"}), offerVideoTrackIds(TRUE));
}

// By default the offer keeps the legacy reverse add order.
TEST_F(SdpApiTest, createOffer_default_sameCodecVideoMlinesFollowReverseAddOrder)
{
    EXPECT_EQ((std::vector<std::string>{"track2", "track1", "track0"}), offerVideoTrackIds(FALSE));
}

// JSEP (RFC 8829) section 5.10: with keepTransceiverAddOrder, each offered m-line binds to the first unbound transceiver of
// that kind, in the order the transceivers were added, so answer m-line i carries the i-th added track.
TEST_F(SdpApiTest, createAnswer_keepTransceiverAddOrder_sameCodecOfferMlinesBindInAddOrder)
{
    auto offer = buildVideoOfferWithMlineCount(3);

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        answerVideoOffer(sdp, TRUE, [](const std::vector<std::string>& trackIds, const std::vector<PRtcRtpTransceiver>&) {
            EXPECT_EQ((std::vector<std::string>{"track0", "track1", "track2"}), trackIds);
        });
    });
}

// By default offered m-lines bind in the legacy reverse add order.
TEST_F(SdpApiTest, createAnswer_default_sameCodecOfferMlinesBindInReverseAddOrder)
{
    auto offer = buildVideoOfferWithMlineCount(3);

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        answerVideoOffer(sdp, FALSE, [](const std::vector<std::string>& trackIds, const std::vector<PRtcRtpTransceiver>&) {
            EXPECT_EQ((std::vector<std::string>{"track2", "track1", "track0"}), trackIds);
        });
    });
}

// With keepTransceiverAddOrder and fewer offered m-lines than local transceivers, the transceivers added last are the ones
// left unnegotiated.
TEST_F(SdpApiTest, createAnswer_keepTransceiverAddOrder_fewerOfferMlinesLeavesLastAddedInactive)
{
    auto offer = buildVideoOfferWithMlineCount(2);

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        answerVideoOffer(sdp, TRUE, [](const std::vector<std::string>& trackIds, const std::vector<PRtcRtpTransceiver>& transceivers) {
            EXPECT_EQ((std::vector<std::string>{"track0", "track1"}), trackIds);
            EXPECT_NE(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, transceivers[0]->direction);
            EXPECT_NE(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, transceivers[1]->direction);
            EXPECT_EQ(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, transceivers[2]->direction);
        });
    });
}

// By default, with fewer offered m-lines than local transceivers, the transceivers added first are left unnegotiated.
TEST_F(SdpApiTest, createAnswer_default_fewerOfferMlinesLeavesFirstAddedInactive)
{
    auto offer = buildVideoOfferWithMlineCount(2);

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        answerVideoOffer(sdp, FALSE, [](const std::vector<std::string>& trackIds, const std::vector<PRtcRtpTransceiver>& transceivers) {
            EXPECT_EQ((std::vector<std::string>{"track2", "track1"}), trackIds);
            EXPECT_EQ(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, transceivers[0]->direction);
            EXPECT_NE(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, transceivers[1]->direction);
            EXPECT_NE(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, transceivers[2]->direction);
        });
    });
}

static PRtcRtpTransceiver addTrack(PRtcPeerConnection pRtcPeerConnection, MEDIA_STREAM_TRACK_KIND kind, RTC_CODEC codec, const char* name)
{
    RtcMediaStreamTrack track{};
    PRtcRtpTransceiver pTransceiver = nullptr;
    track.kind = kind;
    track.codec = codec;
    STRNCPY(track.streamId, "stream", MAX_MEDIA_STREAM_ID_LEN);
    STRNCPY(track.trackId, name, MAX_MEDIA_STREAM_TRACK_ID_LEN);
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &pTransceiver));
    return pTransceiver;
}

// The remote SSRC a transceiver receives, or 0 if none was assigned.
static UINT32 remoteSsrc(PRtcRtpTransceiver pTransceiver)
{
    return ((PKvsRtpTransceiver) pTransceiver)->jitterBufferSsrc;
}

// One remote video m-line. ssrc 0 means the m-line carries no a=ssrc, as for an m-line the remote peer does not send on.
struct RemoteVideoMline {
    const char* codec; // "VP8" or "H264"
    const char* direction;
    UINT32 ssrc;
};

static std::string buildVideoOffer(const std::vector<RemoteVideoMline>& mlines)
{
    std::string offer = "v=0\n"
                        "o=- 481034601 1588366671 IN IP4 0.0.0.0\n"
                        "s=-\n"
                        "t=0 0\n"
                        "a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5\n"
                        "a=group:BUNDLE";
    for (size_t i = 0; i < mlines.size(); i++) {
        offer += " " + std::to_string(i);
    }
    offer += "\n";
    for (size_t i = 0; i < mlines.size(); i++) {
        BOOL isH264 = STRCMP(mlines[i].codec, "H264") == 0;
        offer += std::string("m=video 9 UDP/TLS/RTP/SAVPF ") + (isH264 ? "102" : "96") +
            "\n"
            "c=IN IP4 0.0.0.0\n"
            "a=setup:actpass\n"
            "a=mid:" +
            std::to_string(i) +
            "\n"
            "a=ice-ufrag:WWlXtoHfeAVCwqHc\n"
            "a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp\n"
            "a=rtcp-mux\n"
            "a=rtcp-rsize\n";
        if (isH264) {
            offer += "a=rtpmap:102 H264/90000\n"
                     "a=fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f\n";
        } else {
            offer += "a=rtpmap:96 VP8/90000\n";
        }
        offer += std::string("a=") + mlines[i].direction + "\n";
        if (mlines[i].ssrc != 0) {
            offer += "a=ssrc:" + std::to_string(mlines[i].ssrc) + " cname:remote" + std::to_string(i) + "\n";
        }
    }
    return offer;
}

// Answers offer from a peer connection with an H.264 and a VP8 transceiver, added in the given order, and returns the remote
// SSRC each received as {H.264, VP8}.
static std::pair<UINT32, UINT32> answerMixedCodecOffer(const std::string& offer, BOOL keepTransceiverAddOrder, BOOL addH264First)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcSessionDescriptionInit offerSdp{};
    RtcSessionDescriptionInit answerSdp{};
    PRtcRtpTransceiver pH264 = nullptr, pVp8 = nullptr;

    configuration.kvsRtcConfiguration.keepTransceiverAddOrder = keepTransceiverAddOrder;
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, offer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
    if (addH264First) {
        pH264 = addTrack(pRtcPeerConnection, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE,
                         "h264");
        pVp8 = addTrack(pRtcPeerConnection, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, "vp8");
    } else {
        pVp8 = addTrack(pRtcPeerConnection, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, "vp8");
        pH264 = addTrack(pRtcPeerConnection, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE,
                         "h264");
    }

    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));
    auto ssrcs = std::make_pair(remoteSsrc(pH264), remoteSsrc(pVp8));

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    return ssrcs;
}

// Each offered SSRC reaches the transceiver bound to its m-line, which for mixed codecs is the one with the m-line's codec,
// whatever the add order and keepTransceiverAddOrder.
TEST_F(SdpApiTest, setRemoteDescription_mixedCodecOffer_eachSsrcReachesTransceiverOfItsCodec)
{
    auto offer = buildVideoOffer({{"VP8", "sendrecv", 1111}, {"H264", "sendrecv", 2222}});

    for (BOOL keepTransceiverAddOrder : {FALSE, TRUE}) {
        for (BOOL addH264First : {TRUE, FALSE}) {
            SCOPED_TRACE(std::string("keepTransceiverAddOrder=") + (keepTransceiverAddOrder ? "TRUE" : "FALSE") +
                         ", addH264First=" + (addH264First ? "TRUE" : "FALSE"));
            auto ssrcs = answerMixedCodecOffer(offer, keepTransceiverAddOrder, addH264First);
            EXPECT_EQ(2222u, ssrcs.first);
            EXPECT_EQ(1111u, ssrcs.second);
        }
    }
}

// An offered m-line with no SSRC before one with an SSRC: the SSRC goes to the transceiver bound to its own m-line, and the
// transceiver bound to the m-line without an SSRC gets none.
TEST_F(SdpApiTest, setRemoteDescription_mixedCodecOfferMlineWithoutSsrcFirst_ssrcReachesTransceiverOfItsCodec)
{
    auto offer = buildVideoOffer({{"VP8", "recvonly", 0}, {"H264", "sendrecv", 2222}});

    for (BOOL keepTransceiverAddOrder : {FALSE, TRUE}) {
        for (BOOL addH264First : {TRUE, FALSE}) {
            SCOPED_TRACE(std::string("keepTransceiverAddOrder=") + (keepTransceiverAddOrder ? "TRUE" : "FALSE") +
                         ", addH264First=" + (addH264First ? "TRUE" : "FALSE"));
            auto ssrcs = answerMixedCodecOffer(offer, keepTransceiverAddOrder, addH264First);
            EXPECT_EQ(2222u, ssrcs.first);
            EXPECT_EQ(0u, ssrcs.second);
        }
    }
}

// Same codec, middle offered m-line inactive with no SSRC: the third SSRC goes to the transceiver bound to the third m-line,
// not to the one bound to the middle m-line.
TEST_F(SdpApiTest, setRemoteDescription_sameCodecOfferMiddleMlineWithoutSsrc_ssrcsFollowMlineBinding)
{
    auto offer = buildVideoOffer({{"VP8", "sendrecv", 1111}, {"VP8", "inactive", 0}, {"VP8", "sendrecv", 3333}});

    for (BOOL keepTransceiverAddOrder : {FALSE, TRUE}) {
        SCOPED_TRACE(std::string("keepTransceiverAddOrder=") + (keepTransceiverAddOrder ? "TRUE" : "FALSE"));
        answerVideoOffer((PCHAR) offer.c_str(), keepTransceiverAddOrder,
                         [&](const std::vector<std::string>& trackIds, const std::vector<PRtcRtpTransceiver>& transceivers) {
                             // Offered m-line i is bound to transceiver i with keepTransceiverAddOrder, and to transceiver 2 - i without.
                             auto bound = [&](UINT32 mline) { return transceivers[keepTransceiverAddOrder ? mline : 2 - mline]; };
                             EXPECT_EQ(3u, trackIds.size());
                             EXPECT_EQ(1111u, remoteSsrc(bound(0)));
                             EXPECT_EQ(0u, remoteSsrc(bound(1)));
                             EXPECT_EQ(3333u, remoteSsrc(bound(2)));
                         });
    }
}

// Removes the a=ssrc and a=msid lines from the first m=video section of an SDP and makes it recvonly, as from a peer that
// does not send on that m-line. Returns the section's codec ("H264" or "VP8") through pCodec.
static std::string stopSendingOnFirstVideoMline(const std::string& sdp, std::string* pCodec)
{
    std::istringstream lines(sdp);
    std::string line, out;
    BOOL inFirstVideo = FALSE, seenVideo = FALSE;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.rfind("m=", 0) == 0) {
            inFirstVideo = !seenVideo && line.rfind("m=video", 0) == 0;
            seenVideo = seenVideo || inFirstVideo;
        } else if (inFirstVideo) {
            if (line.rfind("a=ssrc", 0) == 0 || line.rfind("a=msid:", 0) == 0) {
                continue;
            }
            if (line == "a=sendrecv" || line == "a=sendonly") {
                line = "a=recvonly";
            }
            if (line.rfind("a=rtpmap:", 0) == 0 && pCodec->empty()) {
                *pCodec = line.find("H264") != std::string::npos ? "H264" : "VP8";
            }
        }
        out += line + "\r\n";
    }
    return out;
}

// As offerer with H.264, VP8 and Opus transceivers, each remote SSRC in the answer reaches the transceiver bound to its
// m-line. If the answerer does not send on the first video m-line, that transceiver gets no SSRC and the other video
// transceiver still gets its own.
TEST_F(SdpApiTest, setRemoteDescription_asOfferer_eachAnswerSsrcReachesTransceiverOfItsMline)
{
    for (BOOL keepTransceiverAddOrder : {FALSE, TRUE}) {
        for (BOOL answerSendsOnFirstVideoMline : {TRUE, FALSE}) {
            SCOPED_TRACE(std::string("keepTransceiverAddOrder=") + (keepTransceiverAddOrder ? "TRUE" : "FALSE") +
                         ", answerSendsOnFirstVideoMline=" + (answerSendsOnFirstVideoMline ? "TRUE" : "FALSE"));
            RtcConfiguration configuration{};
            PRtcPeerConnection offerPc = nullptr, answerPc = nullptr;
            RtcSessionDescriptionInit sdp{};
            std::map<std::string, PRtcRtpTransceiver> offerTransceivers, answerTransceivers;
            std::string strippedCodec;

            configuration.kvsRtcConfiguration.keepTransceiverAddOrder = keepTransceiverAddOrder;
            EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
            EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
            for (auto pc : {offerPc, answerPc}) {
                auto& transceivers = pc == offerPc ? offerTransceivers : answerTransceivers;
                EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
                EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_VP8));
                EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_OPUS));
                transceivers["H264"] =
                    addTrack(pc, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, "h264");
                transceivers["VP8"] = addTrack(pc, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, "vp8");
                transceivers["OPUS"] = addTrack(pc, MEDIA_STREAM_TRACK_KIND_AUDIO, RTC_CODEC_OPUS, "opus");
            }

            EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));

            std::string answer = sdp.sdp;
            if (!answerSendsOnFirstVideoMline) {
                answer = stopSendingOnFirstVideoMline(answer, &strippedCodec);
                ASSERT_FALSE(strippedCodec.empty());
            }
            MEMSET(&sdp, 0x00, SIZEOF(sdp));
            sdp.type = SDP_TYPE_ANSWER;
            STRNCPY(sdp.sdp, answer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
            EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

            for (const auto& codec : {"H264", "VP8", "OPUS"}) {
                SCOPED_TRACE(codec);
                UINT32 expected = strippedCodec == codec ? 0 : ((PKvsRtpTransceiver) answerTransceivers[codec])->sender.ssrc;
                EXPECT_EQ(expected, remoteSsrc(offerTransceivers[codec]));
            }

            closePeerConnection(offerPc);
            closePeerConnection(answerPc);
            EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
            EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
        }
    }
}

// As offerer, a transceiver added after createOffer() and before the answer is applied does not shift the SSRCs: each
// offered transceiver gets the answerer's SSRC for its m-line, and the late transceiver, which has no m-line, gets none.
TEST_F(SdpApiTest, setRemoteDescription_asOfferer_transceiverAddedBeforeAnswer_ssrcReachesOfferedTransceiver)
{
    struct Scenario {
        std::vector<std::string> offeredCodecs;
        std::string lateCodec;
    };
    const std::vector<Scenario> scenarios = {
        {{"VP8"}, "OPUS"},         // added kind differs from every offered one
        {{"VP8", "OPUS"}, "OPUS"}, // same kind as an offered audio transceiver
        {{"VP8", "OPUS"}, "VP8"},  // same kind as an offered video transceiver
        {{"VP8", "H264"}, "VP8"},  // two offered video transceivers, one more added
        {{"VP8", "H264"}, "OPUS"}, // two offered video transceivers, audio added
    };
    auto addCodecTrack = [](PRtcPeerConnection pc, const std::string& codec, const char* name) {
        if (codec == "H264") {
            return addTrack(pc, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, name);
        }
        return codec == "VP8" ? addTrack(pc, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, name)
                              : addTrack(pc, MEDIA_STREAM_TRACK_KIND_AUDIO, RTC_CODEC_OPUS, name);
    };

    for (BOOL keepTransceiverAddOrder : {FALSE, TRUE}) {
        for (const auto& scenario : scenarios) {
            std::string offered;
            for (const auto& codec : scenario.offeredCodecs) {
                offered += (offered.empty() ? "" : "+") + codec;
            }
            SCOPED_TRACE(std::string("keepTransceiverAddOrder=") + (keepTransceiverAddOrder ? "TRUE" : "FALSE") + ", offered=" + offered +
                         ", late=" + scenario.lateCodec);
            RtcConfiguration configuration{};
            PRtcPeerConnection offerPc = nullptr, answerPc = nullptr;
            RtcSessionDescriptionInit sdp{};
            std::map<std::string, PRtcRtpTransceiver> offerTransceivers, answerTransceivers;

            configuration.kvsRtcConfiguration.keepTransceiverAddOrder = keepTransceiverAddOrder;
            EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
            EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
            for (auto pc : {offerPc, answerPc}) {
                auto& transceivers = pc == offerPc ? offerTransceivers : answerTransceivers;
                EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_VP8));
                EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
                EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_OPUS));
                for (const auto& codec : scenario.offeredCodecs) {
                    transceivers[codec] = addCodecTrack(pc, codec, codec.c_str());
                }
            }

            EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
            PRtcRtpTransceiver pLate = addCodecTrack(offerPc, scenario.lateCodec, "late");

            EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
            EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

            for (const auto& codec : scenario.offeredCodecs) {
                SCOPED_TRACE(codec);
                EXPECT_NE(0u, remoteSsrc(offerTransceivers[codec]));
                EXPECT_EQ(((PKvsRtpTransceiver) answerTransceivers[codec])->sender.ssrc, remoteSsrc(offerTransceivers[codec]));
            }
            EXPECT_EQ(0u, remoteSsrc(pLate));

            closePeerConnection(offerPc);
            closePeerConnection(answerPc);
            EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
            EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
        }
    }
}

// As offerer, if the application sends the SDP from peerConnectionGetLocalDescription() instead of the one from createOffer(),
// each answer SSRC reaches the transceiver of its m-line in that SDP. A transceiver added after that call gets none.
TEST_F(SdpApiTest, setRemoteDescription_asOfferer_answerToLocalDescription_ssrcReachesItsTransceiver)
{
    for (BOOL keepTransceiverAddOrder : {FALSE, TRUE}) {
        SCOPED_TRACE(std::string("keepTransceiverAddOrder=") + (keepTransceiverAddOrder ? "TRUE" : "FALSE"));
        RtcConfiguration configuration{};
        PRtcPeerConnection offerPc = nullptr, answerPc = nullptr;
        RtcSessionDescriptionInit sdp{};

        configuration.kvsRtcConfiguration.keepTransceiverAddOrder = keepTransceiverAddOrder;
        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &offerPc));
        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &answerPc));
        for (auto pc : {offerPc, answerPc}) {
            EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_VP8));
            EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
            EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pc, RTC_CODEC_OPUS));
        }
        PRtcRtpTransceiver pOfferVp8 = addTrack(offerPc, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, "vp8");
        PRtcRtpTransceiver pAnswerVp8 = addTrack(answerPc, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, "vp8");
        PRtcRtpTransceiver pAnswerOpus = addTrack(answerPc, MEDIA_STREAM_TRACK_KIND_AUDIO, RTC_CODEC_OPUS, "opus");

        EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sdp));
        EXPECT_EQ(STATUS_SUCCESS, setLocalDescription(offerPc, &sdp));
        // The application adds Opus, sends the SDP from peerConnectionGetLocalDescription(), then adds H.264 before the answer.
        PRtcRtpTransceiver pOfferOpus = addTrack(offerPc, MEDIA_STREAM_TRACK_KIND_AUDIO, RTC_CODEC_OPUS, "opus");
        EXPECT_EQ(STATUS_SUCCESS, peerConnectionGetLocalDescription(offerPc, &sdp));
        PRtcRtpTransceiver pLate =
            addTrack(offerPc, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE, "late");

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(answerPc, &sdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(answerPc, &sdp));
        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(offerPc, &sdp));

        EXPECT_NE(0u, remoteSsrc(pOfferVp8));
        EXPECT_EQ(((PKvsRtpTransceiver) pAnswerVp8)->sender.ssrc, remoteSsrc(pOfferVp8));
        EXPECT_NE(0u, remoteSsrc(pOfferOpus));
        EXPECT_EQ(((PKvsRtpTransceiver) pAnswerOpus)->sender.ssrc, remoteSsrc(pOfferOpus));
        EXPECT_EQ(0u, remoteSsrc(pLate));

        closePeerConnection(offerPc);
        closePeerConnection(answerPc);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&offerPc));
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&answerPc));
    }
}

// rtcPeerConnectionGetMetrics() with a NULL transceiver reads RTP stats from the head of the transceiver list: the last added
// transceiver by default, the first added with keepTransceiverAddOrder.
TEST_F(SdpApiTest, rtcPeerConnectionGetMetrics_nullTransceiver_outboundRtpFollowsKeepTransceiverAddOrder)
{
    for (BOOL keepTransceiverAddOrder : {FALSE, TRUE}) {
        SCOPED_TRACE(std::string("keepTransceiverAddOrder=") + (keepTransceiverAddOrder ? "TRUE" : "FALSE"));
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcStats stats{};

        configuration.kvsRtcConfiguration.keepTransceiverAddOrder = keepTransceiverAddOrder;
        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        auto pVideo = addTrack(pRtcPeerConnection, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, "video");
        auto pAudio = addTrack(pRtcPeerConnection, MEDIA_STREAM_TRACK_KIND_AUDIO, RTC_CODEC_OPUS, "audio");

        stats.requestedTypeOfStats = RTC_STATS_TYPE_OUTBOUND_RTP;
        EXPECT_EQ(STATUS_SUCCESS, rtcPeerConnectionGetMetrics(pRtcPeerConnection, NULL, &stats));
        auto pExpected = (PKvsRtpTransceiver) (keepTransceiverAddOrder ? pVideo : pAudio);
        EXPECT_STREQ(keepTransceiverAddOrder ? "video" : "audio", stats.rtcStatsObject.outboundRtpStreamStats.sent.rtpStream.kind);
        EXPECT_EQ(pExpected->sender.ssrc, stats.rtcStatsObject.outboundRtpStreamStats.sent.rtpStream.ssrc);

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    }
}

const auto sdpext = R"(v=0
o=- 4936640868317839377 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1
a=msid-semantic: WMS IorFnFnF3tBWrBDrWkOrWg3zowztGU0DXDCG
m=video 9 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 102 121 127 120 125 107 108 109 124 119 123 118 114 115 116
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:SNHT
a=ice-pwd:aAU8vF42EO01/2WuVLJ+5kXU
a=ice-options:trickle
a=fingerprint:sha-256 07:A5:92:00:70:B3:51:ED:3E:F5:D4:D1:93:D4:3E:ED:69:5F:9E:81:03:6B:B2:AC:48:D7:35:E4:48:75:B5:91
a=setup:actpass
a=mid:0
a=extmap:1 urn:ietf:params:rtp-hdrext:toffset
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 urn:3gpp:video-orientation
a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:5 http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:6 http://www.webrtc.org/experiments/rtp-hdrext/video-content-type
a=extmap:7 http://www.webrtc.org/experiments/rtp-hdrext/video-timing
a=extmap:8 http://www.webrtc.org/experiments/rtp-hdrext/color-space
a=extmap:9 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:10 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:11 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
)";

TEST_F(SdpApiTest, twccExtension)
{
    SessionDescription sd{};
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sd, const_cast<PCHAR>(sdpext)));
    uint32_t extid = 0;
    for (int i = 0; i < sd.mediaDescriptions[0].mediaAttributesCount; i++) {
        if (!strncmp("extmap", sd.mediaDescriptions[0].sdpAttributes[i].attributeName, 6)) {
            auto split = strchr(sd.mediaDescriptions[0].sdpAttributes[i].attributeValue, ' ');
            if (split != nullptr) {
                if (!strncmp(TWCC_EXT_URL, split + 1, strlen(TWCC_EXT_URL))) {
                    EXPECT_EQ(STATUS_SUCCESS, strtoui32(sd.mediaDescriptions[0].sdpAttributes[i].attributeValue, split, 10, &extid));
                }
            }
        }
    }
    EXPECT_EQ(4, extid);
}

TEST_F(SdpApiTest, populateSingleMediaSection_TestPayloadFmtp)
{
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96 102 125
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:1
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtpmap:102 H264/90000
a=fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtpmap:125 H264/90000
a=fmtp:125 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42e01f
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        PRtcRtpTransceiver pRtcRtpTransceiver = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack rtcMediaStreamTrack;
        RtcRtpTransceiverInit rtcRtpTransceiverInit;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&rtcMediaStreamTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
        MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;
        rtcMediaStreamTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        rtcMediaStreamTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(rtcMediaStreamTrack.streamId, "myKvsVideoStream");
        STRCPY(rtcMediaStreamTrack.trackId, "myTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &rtcMediaStreamTrack, &rtcRtpTransceiverInit, &pRtcRtpTransceiver), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, (PCHAR) sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_PRED_FORMAT2(testing::IsNotSubstring, "fmtp:125 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42e01f",
                            rtcSessionDescriptionInit.sdp);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
                            rtcSessionDescriptionInit.sdp);
        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

TEST_F(SdpApiTest, getH264FmtpScore)
{
    // Lambda to work around non-const nature of the API.
    auto getScore = [](const CHAR* fmtp) { return getH264FmtpScore(const_cast<PCHAR>(fmtp)); };
    // Test perfect matches.
    EXPECT_EQ(3, getScore("level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f"));
    EXPECT_EQ(3, getScore("profile-level-id=42e01f;packetization-mode=1;level-asymmetry-allowed=1"));
    EXPECT_EQ(3, getScore("packetization-mode=1;profile-level-id=42e01f;level-asymmetry-allowed=1"));

    // Case shouldn't matter in profile level parsing (42e01f->42E01F).
    EXPECT_EQ(3, getScore("level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42E01F"));

    // Asymmetry not allowed, but we found a profile match.
    EXPECT_EQ(2, getScore("level-asymmetry-allowed=0;packetization-mode=1;profile-level-id=42e01f"));
    EXPECT_EQ(2, getScore("packetization-mode=1;profile-level-id=42e01f"));

    // Non-preferred profile-level-id, but asymmetry is allowed.
    EXPECT_EQ(2, getScore("level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=640032"));

    // Packetization mode not allowed, but asymmetry and profile are matched.
    EXPECT_EQ(2, getScore("level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42e01f"));
    EXPECT_EQ(2, getScore("level-asymmetry-allowed=1;profile-level-id=42e01f"));

    // Profile is not matched and asymmetry is not allowed, but packetization mode is matched.
    EXPECT_EQ(1, getScore("level-asymmetry-allowed=0;packetization-mode=1;profile-level-id=640032"));
    EXPECT_EQ(1, getScore("packetization-mode=1;profile-level-id=640032"));
}

TEST_F(SdpApiTest, populateSingleMediaSection_TestMultipleIceOptions)
{
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96 102
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:rtp+ecn trickle renomination
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:1
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtpmap:102 H264/90000
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack rtcMediaStreamTrack;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&rtcMediaStreamTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, (PCHAR) sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(TRUE, canTrickleIceCandidates(pRtcPeerConnection).value);

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

TEST_F(SdpApiTest, audioTransceiverMissingInactiveDirection)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0 1 2
a=ice-options:trickle
)");

    offer += sdpvideo;
    offer += "\n";
    offer += sdpaudio_sendrecv_mid0;
    offer += "\n";
    offer += sdpdata;
    offer += "\n";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track1{};
        PRtcRtpTransceiver transceiver1 = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track1.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track1.codec = RTC_CODEC_VP8;
        STRNCPY(track1.streamId, "stream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track1.trackId, "track1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track1, nullptr, &transceiver1));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(TRUE, canTrickleIceCandidates(pRtcPeerConnection).value);
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer = answerSdp.sdp;
        std::string::size_type videoPos = answer.find("m=video 9 UDP/TLS/RTP/SAVPF 96");
        std::string::size_type audioPos = answer.find("m=audio 9 UDP/TLS/RTP/SAVPF 111");

        // check directions
        EXPECT_NE(std::string::npos, answer.substr(videoPos, audioPos - videoPos).find("a=sendonly"));
        EXPECT_NE(std::string::npos, answer.substr(audioPos).find("a=inactive"));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

TEST_F(SdpApiTest, noMediaTrickleIce) {
    PRtcPeerConnection offerPc = NULL;
    PRtcPeerConnection answerPc = NULL;
    RtcConfiguration configurationOffer;
    RtcConfiguration configurationAnswer;
    RtcSessionDescriptionInit sessionDescriptionInitViewer;
    RtcSessionDescriptionInit sessionDescriptionInitMaster;

    MEMSET(&configurationOffer, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&configurationAnswer, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configurationOffer, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configurationAnswer, &answerPc), STATUS_SUCCESS);

    sessionDescriptionInitViewer.useTrickleIce = TRUE;

    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInitViewer));
    STRCPY(sessionDescriptionInitMaster.sdp, sessionDescriptionInitViewer.sdp);
    sessionDescriptionInitMaster.type = SDP_TYPE_OFFER;
    EXPECT_EQ(setRemoteDescription(answerPc, &sessionDescriptionInitMaster), STATUS_SUCCESS);
    EXPECT_EQ(TRUE, canTrickleIceCandidates(answerPc).value);

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);

    closePeerConnection(answerPc);
    freePeerConnection(&answerPc);
}

TEST_F(SdpApiTest, noMediaTrickleIceNegativeCase) {
    PRtcPeerConnection offerPc = NULL;
    PRtcPeerConnection answerPc = NULL;
    RtcConfiguration configurationOffer;
    RtcConfiguration configurationAnswer;
    RtcSessionDescriptionInit sessionDescriptionInitViewer;
    RtcSessionDescriptionInit sessionDescriptionInitMaster;

    MEMSET(&configurationOffer, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&configurationAnswer, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configurationOffer, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configurationAnswer, &answerPc), STATUS_SUCCESS);

    sessionDescriptionInitViewer.useTrickleIce = FALSE;

    EXPECT_EQ(STATUS_SUCCESS, createOffer(offerPc, &sessionDescriptionInitViewer));
    STRCPY(sessionDescriptionInitMaster.sdp, sessionDescriptionInitViewer.sdp);
    sessionDescriptionInitMaster.type = SDP_TYPE_OFFER;
    EXPECT_EQ(setRemoteDescription(answerPc, &sessionDescriptionInitMaster), STATUS_SUCCESS);
    EXPECT_EQ(FALSE, canTrickleIceCandidates(answerPc).value);

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);

    closePeerConnection(answerPc);
    freePeerConnection(&answerPc);
}

TEST_F(SdpApiTest, answerMlinesOrderSameAsOfferMLinesOrder)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0 1 2
a=ice-options:trickle
)");

    auto sdpOfferAudio1 = R"(m=audio 9 UDP/TLS/RTP/SAVPF 109 9 0 8 101
c=IN IP4 0.0.0.0
a=recvonly
a=extmap:1 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2/recvonly urn:ietf:params:rtp-hdrext:csrc-audio-level
a=extmap:3 urn:ietf:params:rtp-hdrext:sdes:mid
a=fmtp:109 maxplaybackrate=48000;stereo=1;useinbandfec=1
a=fmtp:101 0-15
a=ice-pwd:db2619f637ea75cf7e578e8fc7829ebf
a=ice-ufrag:6a957b4a
a=mid:1
a=rtcp-mux
a=rtpmap:109 opus/48000/2
a=rtpmap:9 G722/8000/1
a=rtpmap:0 PCMU/8000
a=rtpmap:8 PCMA/8000
a=rtpmap:101 telephone-event/8000
a=setup:actpass
a=ssrc:1326673407 cname:{080eadab-2d5f-4ba3-abc2-0ccc305a028d})";

    auto sdpOfferVideo1 = R"(m=video 9 UDP/TLS/RTP/SAVPF 97 98 99 100 101 122 102 121 127 120 125 107 108 109 124 119 123
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:XvdX
a=ice-pwd:VbwqLiodQFWAt3YVdyK/HG04
a=ice-options:trickle
a=fingerprint:sha-256 F0:6C:41:02:7D:AC:E0:CA:3B:2A:F9:92:F9:13:86:67:DA:71:5B:4E:E4:83:80:C5:87:3F:3B:4D:41:F2:91:44
a=setup:actpass
a=mid:0
a=extmap:1 urn:ietf:params:rtp-hdrext:toffset
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 urn:3gpp:video-orientation
a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:5 http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:6 http://www.webrtc.org/experiments/rtp-hdrext/video-content-type
a=extmap:7 http://www.webrtc.org/experiments/rtp-hdrext/video-timing
a=extmap:8 http://www.webrtc.org/experiments/rtp-hdrext/color-space
a=extmap:9 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:10 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:11 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:97 rtx/90000
a=fmtp:97 apt=96
a=rtpmap:98 VP9/90000
a=rtcp-fb:98 goog-remb
a=rtcp-fb:98 transport-cc
a=rtcp-fb:98 ccm fir
a=rtcp-fb:98 nack
a=rtcp-fb:98 nack pli
a=fmtp:98 profile-id=0
a=rtpmap:99 rtx/90000
a=fmtp:99 apt=98
a=rtpmap:100 VP9/90000
a=rtcp-fb:100 goog-remb
a=rtcp-fb:100 transport-cc
a=rtcp-fb:100 ccm fir
a=rtcp-fb:100 nack
a=rtcp-fb:100 nack pli
a=fmtp:100 profile-id=2
a=rtpmap:101 rtx/90000
a=fmtp:101 apt=100
a=rtpmap:122 VP9/90000
a=rtcp-fb:122 goog-remb
a=rtcp-fb:122 transport-cc
a=rtcp-fb:122 ccm fir
a=rtcp-fb:122 nack
a=rtcp-fb:122 nack pli
a=fmtp:122 profile-id=1
a=rtpmap:102 H264/90000
a=rtcp-fb:102 goog-remb
a=rtcp-fb:102 transport-cc
a=rtcp-fb:102 ccm fir
a=rtcp-fb:102 nack
a=rtcp-fb:102 nack pli
a=fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42001f
a=rtpmap:121 rtx/90000
a=fmtp:121 apt=102
a=rtpmap:127 H264/90000
a=rtcp-fb:127 goog-remb
a=rtcp-fb:127 transport-cc
a=rtcp-fb:127 ccm fir
a=rtcp-fb:127 nack
a=rtcp-fb:127 nack pli
a=fmtp:127 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42001f
a=rtpmap:120 rtx/90000
a=fmtp:120 apt=127
a=rtpmap:125 H264/90000
a=rtcp-fb:125 goog-remb
a=rtcp-fb:125 transport-cc
a=rtcp-fb:125 ccm fir
a=rtcp-fb:125 nack
a=rtcp-fb:125 nack pli
a=fmtp:125 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtpmap:107 rtx/90000
a=fmtp:107 apt=125
a=rtpmap:108 H264/90000
a=rtcp-fb:108 goog-remb
a=rtcp-fb:108 transport-cc
a=rtcp-fb:108 ccm fir
a=rtcp-fb:108 nack
a=rtcp-fb:108 nack pli
a=fmtp:108 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42e01f
a=rtpmap:109 rtx/90000
a=fmtp:109 apt=108
a=rtpmap:124 red/90000
a=rtpmap:119 rtx/90000
a=fmtp:119 apt=124
a=rtpmap:123 ulpfec/90000)";

    auto sdpOfferVideo2 = R"(m=video 9 UDP/TLS/RTP/SAVPF 124 121 125 126 127 97 98
c=IN IP4 0.0.0.0
a=recvonly
a=extmap:3 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:4 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:5 urn:ietf:params:rtp-hdrext:toffset
a=extmap:6/recvonly http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:7 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=fmtp:126 profile-level-id=42e01f;level-asymmetry-allowed=1;packetization-mode=1
a=fmtp:97 profile-level-id=42e01f;level-asymmetry-allowed=1
a=fmtp:120 max-fs=12288;max-fr=60
a=fmtp:124 apt=120
a=fmtp:121 max-fs=12288;max-fr=60
a=fmtp:125 apt=121
a=fmtp:127 apt=126
a=fmtp:98 apt=97
a=ice-pwd:e2f571f28334aa91043ed38190223da9
a=ice-ufrag:9dfb71ef
a=mid:0
a=rtcp-fb:121 nack
a=rtcp-fb:121 nack pli
a=rtcp-fb:121 ccm fir
a=rtcp-fb:121 goog-remb
a=rtcp-fb:121 transport-cc
a=rtcp-fb:126 nack
a=rtcp-fb:126 nack pli
a=rtcp-fb:126 ccm fir
a=rtcp-fb:126 goog-remb
a=rtcp-fb:126 transport-cc
a=rtcp-fb:97 nack
a=rtcp-fb:97 nack pli
a=rtcp-fb:97 ccm fir
a=rtcp-fb:97 goog-remb
a=rtcp-fb:97 transport-cc
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:124 rtx/90000
a=rtpmap:121 VP9/90000
a=rtpmap:125 rtx/90000
a=rtpmap:126 H264/90000
a=rtpmap:127 rtx/90000
a=rtpmap:97 H264/90000
a=rtpmap:98 rtx/90000
a=setup:actpass
a=ssrc:1644235696 cname:{36a6a74c-73a4-594b-9bb0-023b4d357280})";

    offer += sdpaudio_sendrecv_mid0;
    offer += "\n";
    offer += sdpOfferAudio1;
    offer += "\n";
    offer += sdpOfferVideo1;
    offer += "\n";
    offer += sdpvideo;
    offer += "\n";
    offer += sdpOfferVideo2;
    offer += "\n";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track1{};
        PRtcRtpTransceiver transceiver1 = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track1.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track1.codec = RTC_CODEC_VP8;
        STRNCPY(track1.streamId, "stream1", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track1.trackId, "track1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, (PCHAR) sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track1, nullptr, &transceiver1));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(TRUE, canTrickleIceCandidates(pRtcPeerConnection).value);
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer = answerSdp.sdp;

        // check m-line and codec value
        std::string::size_type posMline1 = answer.find("m=audio 9 UDP/TLS/RTP/SAVPF 111");
        EXPECT_NE(std::string::npos, posMline1);
        posMline1++;
        std::string::size_type posMline2 = answer.find("m=audio 9 UDP/TLS/RTP/SAVPF 109", posMline1);
        EXPECT_NE(std::string::npos, posMline2);
        posMline2++;
        std::string::size_type posMline3 = answer.find("m=video 9 UDP/TLS/RTP/SAVPF 97", posMline2);
        EXPECT_NE(std::string::npos, posMline3);
        posMline3++;
        std::string::size_type posMline4 = answer.find("m=video 9 UDP/TLS/RTP/SAVPF 96", posMline3);
        EXPECT_NE(std::string::npos, posMline4);
        posMline4++;
        std::string::size_type posMline5 = answer.find("m=video 9 UDP/TLS/RTP/SAVPF 124", posMline4);
        EXPECT_NE(std::string::npos, posMline5);

        // check order of the m-lines
        EXPECT_EQ(TRUE, posMline1 < posMline2);
        EXPECT_EQ(TRUE, posMline2 < posMline3);
        EXPECT_EQ(TRUE, posMline3 < posMline4);
        EXPECT_EQ(TRUE, posMline4 < posMline5);

        // check directions
        EXPECT_NE(std::string::npos, answer.substr(posMline1, posMline2 - posMline1).find("a=inactive"));
        EXPECT_NE(std::string::npos, answer.substr(posMline2, posMline3 - posMline2).find("a=inactive"));
        EXPECT_NE(std::string::npos, answer.substr(posMline3, posMline4 - posMline3).find("a=inactive"));
        EXPECT_NE(std::string::npos, answer.substr(posMline4, posMline5 - posMline4).find("a=sendonly"));
        EXPECT_NE(std::string::npos, answer.substr(posMline5).find("a=inactive"));

        // check rtpmap values
        EXPECT_NE(std::string::npos, answer.substr(posMline1, posMline2 - posMline1).find("a=rtpmap:111 opus/48000/2"));
        EXPECT_NE(std::string::npos, answer.substr(posMline2, posMline3 - posMline2).find("a=rtpmap:109 opus/48000/2"));
        EXPECT_NE(std::string::npos, answer.substr(posMline3, posMline4 - posMline3).find("a=rtpmap:97 rtx/90000"));
        EXPECT_NE(std::string::npos, answer.substr(posMline5).find("a=rtpmap:124 rtx/90000"));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

TEST_F(SdpApiTest, deserializeSessionDescription_SessionInformationTruncatedAtMaxLength)
{
    std::string longInfo(MAX_SDP_SESSION_INFORMATION_LENGTH + 50, 'A');
    std::string sdpStr = "v=0\ni=" + longInfo + "\n";

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, (PCHAR) sdpStr.c_str()));
    EXPECT_EQ(STRLEN(sessionDescription.sessionInformation), (UINT32) MAX_SDP_SESSION_INFORMATION_LENGTH);
}

TEST_F(SdpApiTest, deserializeSessionDescription_MediaTitleTruncatedAtMaxLength)
{
    std::string longTitle(MAX_SDP_MEDIA_TITLE_LENGTH + 50, 'B');
    std::string sdpStr = "v=0\nm=video 9 UDP/TLS/RTP/SAVPF 96\ni=" + longTitle + "\n";

    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, (PCHAR) sdpStr.c_str()));
    EXPECT_EQ(STRLEN(sessionDescription.mediaDescriptions[0].mediaTitle), (UINT32) MAX_SDP_MEDIA_TITLE_LENGTH);
}

TEST_P(SdpApiTest_SdpMatch, populateSingleMediaSection_TestH264Fmtp)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    PRtcRtpTransceiver transceiver1 = NULL;
    RtcConfiguration rtcConfiguration;
    RtcMediaStreamTrack track1;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    RtcSessionDescriptionInit rtcSessionDescriptionInit;

    MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&track1, 0x00, SIZEOF(RtcMediaStreamTrack));
    MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
    MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

    EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
    EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY;
    track1.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track1.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(track1.streamId, "myKvsVideoStream");
    STRCPY(track1.trackId, "myVideo");
    EXPECT_EQ(addTransceiver(pRtcPeerConnection, &track1, &rtcRtpTransceiverInit, &transceiver1), STATUS_SUCCESS);

    STRCPY(rtcSessionDescriptionInit.sdp, sdp());
    rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
    EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
    EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);

    EXPECT_PRED_FORMAT2(testing::IsSubstring, match(), rtcSessionDescriptionInit.sdp) << "Offer:\n"
                                                                                      << sdp() << "\nAnswer:\n"
                                                                                      << rtcSessionDescriptionInit.sdp;
    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

SdpMatch offer_1v1a1d_Chrome_Android = SdpMatch{
    R"(v=0
o=- 2383219383355379692 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1 2
a=msid-semantic: WMS 3CXV4snScv28Bl5Ltn7V4StSDzTGKOnaaAdf
m=audio 9 UDP/TLS/RTP/SAVPF 111 103 9 0 8 105 13 110 113 126
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:Wafl
a=ice-pwd:IS933a+6pookL48tYXASXnwW
a=ice-options:trickle
a=fingerprint:sha-256 49:3C:77:6E:6B:2B:90:69:00:AE:47:4A:87:A7:F4:F6:F0:B3:6D:D6:FA:7F:84:DD:A5:6E:6E:2E:1F:64:D7:7F
a=setup:actpass
a=mid:0
a=extmap:1 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:4 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:5 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:6 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=sendrecv
a=msid:3CXV4snScv28Bl5Ltn7V4StSDzTGKOnaaAdf f94c5ff6-26b9-4315-815d-40b4dd2efdef
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=rtcp-fb:111 transport-cc
a=fmtp:111 minptime=10;useinbandfec=1
a=rtpmap:103 ISAC/16000
a=rtpmap:9 G722/8000
a=rtpmap:0 PCMU/8000
a=rtpmap:8 PCMA/8000
a=rtpmap:105 CN/16000
a=rtpmap:13 CN/8000
a=rtpmap:110 telephone-event/48000
a=rtpmap:113 telephone-event/16000
a=rtpmap:126 telephone-event/8000
a=ssrc:2261433415 cname:5L7rDchCDtUnZEok
a=ssrc:2261433415 msid:3CXV4snScv28Bl5Ltn7V4StSDzTGKOnaaAdf f94c5ff6-26b9-4315-815d-40b4dd2efdef
a=ssrc:2261433415 mslabel:3CXV4snScv28Bl5Ltn7V4StSDzTGKOnaaAdf
a=ssrc:2261433415 label:f94c5ff6-26b9-4315-815d-40b4dd2efdef
m=video 9 UDP/TLS/RTP/SAVPF 96 97 98 99 127 125 104 122 106 107 108 109 124 121 100 101 102
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:Wafl
a=ice-pwd:IS933a+6pookL48tYXASXnwW
a=ice-options:trickle
a=fingerprint:sha-256 49:3C:77:6E:6B:2B:90:69:00:AE:47:4A:87:A7:F4:F6:F0:B3:6D:D6:FA:7F:84:DD:A5:6E:6E:2E:1F:64:D7:7F
a=setup:actpass
a=mid:1
a=extmap:14 urn:ietf:params:rtp-hdrext:toffset
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:13 urn:3gpp:video-orientation
a=extmap:3 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:12 http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:11 http://www.webrtc.org/experiments/rtp-hdrext/video-content-type
a=extmap:7 http://www.webrtc.org/experiments/rtp-hdrext/video-timing
a=extmap:8 http://www.webrtc.org/experiments/rtp-hdrext/color-space
a=extmap:4 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:5 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:6 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtcp-fb:96 goog-remb
a=rtcp-fb:96 transport-cc
a=rtcp-fb:96 ccm fir
a=rtcp-fb:96 nack
a=rtcp-fb:96 nack pli
a=rtpmap:97 rtx/90000
a=fmtp:97 apt=96
a=rtpmap:98 VP9/90000
a=rtcp-fb:98 goog-remb
a=rtcp-fb:98 transport-cc
a=rtcp-fb:98 ccm fir
a=rtcp-fb:98 nack
a=rtcp-fb:98 nack pli
a=fmtp:98 profile-id=0
a=rtpmap:99 rtx/90000
a=fmtp:99 apt=98
a=rtpmap:127 VP9/90000
a=rtcp-fb:127 goog-remb
a=rtcp-fb:127 transport-cc
a=rtcp-fb:127 ccm fir
a=rtcp-fb:127 nack
a=rtcp-fb:127 nack pli
a=fmtp:127 profile-id=1
a=rtpmap:125 VP9/90000
a=rtcp-fb:125 goog-remb
a=rtcp-fb:125 transport-cc
a=rtcp-fb:125 ccm fir
a=rtcp-fb:125 nack
a=rtcp-fb:125 nack pli
a=fmtp:125 profile-id=2
a=rtpmap:104 H264/90000
a=rtcp-fb:104 goog-remb
a=rtcp-fb:104 transport-cc
a=rtcp-fb:104 ccm fir
a=rtcp-fb:104 nack
a=rtcp-fb:104 nack pli
a=fmtp:104 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=420015
a=rtpmap:122 rtx/90000
a=fmtp:122 apt=104
a=rtpmap:106 H264/90000
a=rtcp-fb:106 goog-remb
a=rtcp-fb:106 transport-cc
a=rtcp-fb:106 ccm fir
a=rtcp-fb:106 nack
a=rtcp-fb:106 nack pli
a=fmtp:106 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=4d0015
a=rtpmap:107 rtx/90000
a=fmtp:107 apt=106
a=rtpmap:108 H264/90000
a=rtcp-fb:108 goog-remb
a=rtcp-fb:108 transport-cc
a=rtcp-fb:108 ccm fir
a=rtcp-fb:108 nack
a=rtcp-fb:108 nack pli
a=fmtp:108 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=640015
a=rtpmap:109 rtx/90000
a=fmtp:109 apt=108
a=rtpmap:124 H264/90000
a=rtcp-fb:124 goog-remb
a=rtcp-fb:124 transport-cc
a=rtcp-fb:124 ccm fir
a=rtcp-fb:124 nack
a=rtcp-fb:124 nack pli
a=fmtp:124 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e015
a=rtpmap:121 rtx/90000
a=fmtp:121 apt=124
a=rtpmap:100 red/90000
a=rtpmap:101 rtx/90000
a=fmtp:101 apt=100
a=rtpmap:102 ulpfec/90000
m=application 9 UDP/DTLS/SCTP webrtc-datachannel
c=IN IP4 0.0.0.0
a=ice-ufrag:Wafl
a=ice-pwd:IS933a+6pookL48tYXASXnwW
a=ice-options:trickle
a=fingerprint:sha-256 49:3C:77:6E:6B:2B:90:69:00:AE:47:4A:87:A7:F4:F6:F0:B3:6D:D6:FA:7F:84:DD:A5:6E:6E:2E:1F:64:D7:7F
a=setup:actpass
a=mid:2
a=sctp-port:5000
a=max-message-size:262144
)",
    "level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
};

SdpMatch offer_1v1a1d_Chrome_Linux = SdpMatch{
    R"(v=0
o=- 7793366052006315995 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1 2
a=msid-semantic: WMS
m=video 9 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 122 102 121 127 120 125 107 108 109 124 119 123
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:IGIv
a=ice-pwd:1YOD4CwjPUofTaiAWtWObQoE
a=ice-options:trickle
a=fingerprint:sha-256 E4:01:CC:27:A3:DA:CB:4E:87:46:85:CE:C4:06:1F:B9:83:85:F2:FB:29:11:81:09:16:AE:21:3D:13:A4:55:C5
a=setup:actpass
a=mid:0
a=extmap:1 urn:ietf:params:rtp-hdrext:toffset
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 urn:3gpp:video-orientation
a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:5 http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:6 http://www.webrtc.org/experiments/rtp-hdrext/video-content-type
a=extmap:7 http://www.webrtc.org/experiments/rtp-hdrext/video-timing
a=extmap:8 http://www.webrtc.org/experiments/rtp-hdrext/color-space
a=extmap:9 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:10 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:11 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtcp-fb:96 goog-remb
a=rtcp-fb:96 transport-cc
a=rtcp-fb:96 ccm fir
a=rtcp-fb:96 nack
a=rtcp-fb:96 nack pli
a=rtpmap:97 rtx/90000
a=fmtp:97 apt=96
a=rtpmap:98 VP9/90000
a=rtcp-fb:98 goog-remb
a=rtcp-fb:98 transport-cc
a=rtcp-fb:98 ccm fir
a=rtcp-fb:98 nack
a=rtcp-fb:98 nack pli
a=fmtp:98 profile-id=0
a=rtpmap:99 rtx/90000
a=fmtp:99 apt=98
a=rtpmap:100 VP9/90000
a=rtcp-fb:100 goog-remb
a=rtcp-fb:100 transport-cc
a=rtcp-fb:100 ccm fir
a=rtcp-fb:100 nack
a=rtcp-fb:100 nack pli
a=fmtp:100 profile-id=2
a=rtpmap:101 rtx/90000
a=fmtp:101 apt=100
a=rtpmap:122 VP9/90000
a=rtcp-fb:122 goog-remb
a=rtcp-fb:122 transport-cc
a=rtcp-fb:122 ccm fir
a=rtcp-fb:122 nack
a=rtcp-fb:122 nack pli
a=fmtp:122 profile-id=1
a=rtpmap:102 H264/90000
a=rtcp-fb:102 goog-remb
a=rtcp-fb:102 transport-cc
a=rtcp-fb:102 ccm fir
a=rtcp-fb:102 nack
a=rtcp-fb:102 nack pli
a=fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42001f
a=rtpmap:121 rtx/90000
a=fmtp:121 apt=102
a=rtpmap:127 H264/90000
a=rtcp-fb:127 goog-remb
a=rtcp-fb:127 transport-cc
a=rtcp-fb:127 ccm fir
a=rtcp-fb:127 nack
a=rtcp-fb:127 nack pli
a=fmtp:127 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42001f
a=rtpmap:120 rtx/90000
a=fmtp:120 apt=127
a=rtpmap:125 H264/90000
a=rtcp-fb:125 goog-remb
a=rtcp-fb:125 transport-cc
a=rtcp-fb:125 ccm fir
a=rtcp-fb:125 nack
a=rtcp-fb:125 nack pli
a=fmtp:125 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtpmap:107 rtx/90000
a=fmtp:107 apt=125
a=rtpmap:108 H264/90000
a=rtcp-fb:108 goog-remb
a=rtcp-fb:108 transport-cc
a=rtcp-fb:108 ccm fir
a=rtcp-fb:108 nack
a=rtcp-fb:108 nack pli
a=fmtp:108 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42e01f
a=rtpmap:109 rtx/90000
a=fmtp:109 apt=108
a=rtpmap:124 red/90000
a=rtpmap:119 rtx/90000
a=fmtp:119 apt=124
a=rtpmap:123 ulpfec/90000
m=audio 9 UDP/TLS/RTP/SAVPF 111 103 104 9 0 8 106 105 13 110 112 113 126
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:IGIv
a=ice-pwd:1YOD4CwjPUofTaiAWtWObQoE
a=ice-options:trickle
a=fingerprint:sha-256 E4:01:CC:27:A3:DA:CB:4E:87:46:85:CE:C4:06:1F:B9:83:85:F2:FB:29:11:81:09:16:AE:21:3D:13:A4:55:C5
a=setup:actpass
a=mid:1
a=extmap:14 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:9 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:10 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:11 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=rtcp-fb:111 transport-cc
a=fmtp:111 minptime=10;useinbandfec=1
a=rtpmap:103 ISAC/16000
a=rtpmap:104 ISAC/32000
a=rtpmap:9 G722/8000
a=rtpmap:0 PCMU/8000
a=rtpmap:8 PCMA/8000
a=rtpmap:106 CN/32000
a=rtpmap:105 CN/16000
a=rtpmap:13 CN/8000
a=rtpmap:110 telephone-event/48000
a=rtpmap:112 telephone-event/32000
a=rtpmap:113 telephone-event/16000
a=rtpmap:126 telephone-event/8000
m=application 9 UDP/DTLS/SCTP webrtc-datachannel
c=IN IP4 0.0.0.0
a=ice-ufrag:IGIv
a=ice-pwd:1YOD4CwjPUofTaiAWtWObQoE
a=ice-options:trickle
a=fingerprint:sha-256 E4:01:CC:27:A3:DA:CB:4E:87:46:85:CE:C4:06:1F:B9:83:85:F2:FB:29:11:81:09:16:AE:21:3D:13:A4:55:C5
a=setup:actpass
a=mid:2
a=sctp-port:5000
a=max-message-size:262144
)",
    "level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
};

SdpMatch offer_1v1a1d_Chrome_Mac = SdpMatch{
    R"(v=0
o=- 5885812016638194651 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1 2 3 4 5
a=msid-semantic: WMS
m=video 9 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 122 102 121 127 120 125 107 108 109 124 119 123 118 114 115 116
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:oA2n
a=ice-pwd:JS5O7Y45gSl3kkfRlmEimf2P
a=ice-options:trickle
a=fingerprint:sha-256 F3:0F:71:45:88:45:8E:81:3B:9E:1C:FB:5C:45:76:28:24:12:7D:17:36:BD:BA:50:63:DF:94:53:53:F9:3D:1E
a=setup:actpass
a=mid:0
a=extmap:1 urn:ietf:params:rtp-hdrext:toffset
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 urn:3gpp:video-orientation
a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:5 http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:6 http://www.webrtc.org/experiments/rtp-hdrext/video-content-type
a=extmap:7 http://www.webrtc.org/experiments/rtp-hdrext/video-timing
a=extmap:8 http://www.webrtc.org/experiments/rtp-hdrext/color-space
a=extmap:9 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:10 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:11 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtcp-fb:96 goog-remb
a=rtcp-fb:96 transport-cc
a=rtcp-fb:96 ccm fir
a=rtcp-fb:96 nack
a=rtcp-fb:96 nack pli
a=rtpmap:97 rtx/90000
a=fmtp:97 apt=96
a=rtpmap:98 VP9/90000
a=rtcp-fb:98 goog-remb
a=rtcp-fb:98 transport-cc
a=rtcp-fb:98 ccm fir
a=rtcp-fb:98 nack
a=rtcp-fb:98 nack pli
a=fmtp:98 profile-id=0
a=rtpmap:99 rtx/90000
a=fmtp:99 apt=98
a=rtpmap:100 VP9/90000
a=rtcp-fb:100 goog-remb
a=rtcp-fb:100 transport-cc
a=rtcp-fb:100 ccm fir
a=rtcp-fb:100 nack
a=rtcp-fb:100 nack pli
a=fmtp:100 profile-id=2
a=rtpmap:101 rtx/90000
a=fmtp:101 apt=100
a=rtpmap:122 VP9/90000
a=rtcp-fb:122 goog-remb
a=rtcp-fb:122 transport-cc
a=rtcp-fb:122 ccm fir
a=rtcp-fb:122 nack
a=rtcp-fb:122 nack pli
a=fmtp:122 profile-id=1
a=rtpmap:102 H264/90000
a=rtcp-fb:102 goog-remb
a=rtcp-fb:102 transport-cc
a=rtcp-fb:102 ccm fir
a=rtcp-fb:102 nack
a=rtcp-fb:102 nack pli
a=fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42001f
a=rtpmap:121 rtx/90000
a=fmtp:121 apt=102
a=rtpmap:127 H264/90000
a=rtcp-fb:127 goog-remb
a=rtcp-fb:127 transport-cc
a=rtcp-fb:127 ccm fir
a=rtcp-fb:127 nack
a=rtcp-fb:127 nack pli
a=fmtp:127 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42001f
a=rtpmap:120 rtx/90000
a=fmtp:120 apt=127
a=rtpmap:125 H264/90000
a=rtcp-fb:125 goog-remb
a=rtcp-fb:125 transport-cc
a=rtcp-fb:125 ccm fir
a=rtcp-fb:125 nack
a=rtcp-fb:125 nack pli
a=fmtp:125 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtpmap:107 rtx/90000
a=fmtp:107 apt=125
a=rtpmap:108 H264/90000
a=rtcp-fb:108 goog-remb
a=rtcp-fb:108 transport-cc
a=rtcp-fb:108 ccm fir
a=rtcp-fb:108 nack
a=rtcp-fb:108 nack pli
a=fmtp:108 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42e01f
a=rtpmap:109 rtx/90000
a=fmtp:109 apt=108
a=rtpmap:124 H264/90000
a=rtcp-fb:124 goog-remb
a=rtcp-fb:124 transport-cc
a=rtcp-fb:124 ccm fir
a=rtcp-fb:124 nack
a=rtcp-fb:124 nack pli
a=fmtp:124 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=4d0032
a=rtpmap:119 rtx/90000
a=fmtp:119 apt=124
a=rtpmap:123 H264/90000
a=rtcp-fb:123 goog-remb
a=rtcp-fb:123 transport-cc
a=rtcp-fb:123 ccm fir
a=rtcp-fb:123 nack
a=rtcp-fb:123 nack pli
a=fmtp:123 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=640032
a=rtpmap:118 rtx/90000
a=fmtp:118 apt=123
a=rtpmap:114 red/90000
a=rtpmap:115 rtx/90000
a=fmtp:115 apt=114
a=rtpmap:116 ulpfec/90000
m=audio 9 UDP/TLS/RTP/SAVPF 111 103 104 9 0 8 106 105 13 110 112 113 126
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:oA2n
a=ice-pwd:JS5O7Y45gSl3kkfRlmEimf2P
a=ice-options:trickle
a=fingerprint:sha-256 F3:0F:71:45:88:45:8E:81:3B:9E:1C:FB:5C:45:76:28:24:12:7D:17:36:BD:BA:50:63:DF:94:53:53:F9:3D:1E
a=setup:actpass
a=mid:1
a=extmap:14 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:9 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:10 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:11 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=rtcp-fb:111 transport-cc
a=fmtp:111 minptime=10;useinbandfec=1
a=rtpmap:103 ISAC/16000
a=rtpmap:104 ISAC/32000
a=rtpmap:9 G722/8000
a=rtpmap:0 PCMU/8000
a=rtpmap:8 PCMA/8000
a=rtpmap:106 CN/32000
a=rtpmap:105 CN/16000
a=rtpmap:13 CN/8000
a=rtpmap:110 telephone-event/48000
a=rtpmap:112 telephone-event/32000
a=rtpmap:113 telephone-event/16000
a=rtpmap:126 telephone-event/8000
m=application 9 UDP/DTLS/SCTP webrtc-datachannel
c=IN IP4 0.0.0.0
a=ice-ufrag:oA2n
a=ice-pwd:JS5O7Y45gSl3kkfRlmEimf2P
a=ice-options:trickle
a=fingerprint:sha-256 F3:0F:71:45:88:45:8E:81:3B:9E:1C:FB:5C:45:76:28:24:12:7D:17:36:BD:BA:50:63:DF:94:53:53:F9:3D:1E
a=setup:actpass
a=mid:2
a=sctp-port:5000
a=max-message-size:262144
)",
    "level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
};

SdpMatch offer_1v1a1d_Firefox_Linux = SdpMatch{
    R"(v=0
o=mozilla...THIS_IS_SDPARTA-82.0 5414958935891470877 0 IN IP4 0.0.0.0
s=-
t=0 0
a=sendrecv
a=fingerprint:sha-256 8A:93:03:27:9A:AB:64:BD:12:1D:3D:6B:63:4C:6E:B4:8D:9D:C5:8D:B8:7B:87:8C:6B:BF:DD:19:B1:6E:A7:E5
a=group:BUNDLE 0 1 2
a=ice-options:trickle
a=msid-semantic:WMS *
m=video 9 UDP/TLS/RTP/SAVPF 120 124 121 125 126 127 97 98
c=IN IP4 0.0.0.0
a=recvonly
a=extmap:3 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:4 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:5 urn:ietf:params:rtp-hdrext:toffset
a=extmap:6/recvonly http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:7 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=fmtp:126 profile-level-id=42e01f;level-asymmetry-allowed=1;packetization-mode=1
a=fmtp:97 profile-level-id=42e01f;level-asymmetry-allowed=1
a=fmtp:120 max-fs=12288;max-fr=60
a=fmtp:124 apt=120
a=fmtp:121 max-fs=12288;max-fr=60
a=fmtp:125 apt=121
a=fmtp:127 apt=126
a=fmtp:98 apt=97
a=ice-pwd:db2619f637ea75cf7e578e8fc7829ebf
a=ice-ufrag:6a957b4a
a=mid:0
a=rtcp-fb:120 nack
a=rtcp-fb:120 nack pli
a=rtcp-fb:120 ccm fir
a=rtcp-fb:120 goog-remb
a=rtcp-fb:120 transport-cc
a=rtcp-fb:121 nack
a=rtcp-fb:121 nack pli
a=rtcp-fb:121 ccm fir
a=rtcp-fb:121 goog-remb
a=rtcp-fb:121 transport-cc
a=rtcp-fb:126 nack
a=rtcp-fb:126 nack pli
a=rtcp-fb:126 ccm fir
a=rtcp-fb:126 goog-remb
a=rtcp-fb:126 transport-cc
a=rtcp-fb:97 nack
a=rtcp-fb:97 nack pli
a=rtcp-fb:97 ccm fir
a=rtcp-fb:97 goog-remb
a=rtcp-fb:97 transport-cc
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:120 VP8/90000
a=rtpmap:124 rtx/90000
a=rtpmap:121 VP9/90000
a=rtpmap:125 rtx/90000
a=rtpmap:126 H264/90000
a=rtpmap:127 rtx/90000
a=rtpmap:97 H264/90000
a=rtpmap:98 rtx/90000
a=setup:actpass
a=ssrc:3469574630 cname:{080eadab-2d5f-4ba3-abc2-0ccc305a028d}
m=audio 9 UDP/TLS/RTP/SAVPF 109 9 0 8 101
c=IN IP4 0.0.0.0
a=recvonly
a=extmap:1 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2/recvonly urn:ietf:params:rtp-hdrext:csrc-audio-level
a=extmap:3 urn:ietf:params:rtp-hdrext:sdes:mid
a=fmtp:109 maxplaybackrate=48000;stereo=1;useinbandfec=1
a=fmtp:101 0-15
a=ice-pwd:db2619f637ea75cf7e578e8fc7829ebf
a=ice-ufrag:6a957b4a
a=mid:1
a=rtcp-mux
a=rtpmap:109 opus/48000/2
a=rtpmap:9 G722/8000/1
a=rtpmap:0 PCMU/8000
a=rtpmap:8 PCMA/8000
a=rtpmap:101 telephone-event/8000
a=setup:actpass
a=ssrc:1326673407 cname:{080eadab-2d5f-4ba3-abc2-0ccc305a028d}
m=application 9 UDP/DTLS/SCTP webrtc-datachannel
c=IN IP4 0.0.0.0
a=sendrecv
a=ice-pwd:db2619f637ea75cf7e578e8fc7829ebf
a=ice-ufrag:6a957b4a
a=mid:2
a=setup:actpass
a=sctp-port:5000
a=max-message-size:1073741823
)",
    "level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
};

SdpMatch offer_1v1a1d_Firefox_Mac = SdpMatch{
    R"(v=0
o=mozilla...THIS_IS_SDPARTA-82.0 8497183495409687627 0 IN IP4 0.0.0.0
s=-
t=0 0
a=sendrecv
a=fingerprint:sha-256 4B:D9:D1:E1:37:BC:96:BB:E8:2E:35:0B:D7:21:F9:E8:9E:DF:6C:DB:64:7A:BF:5C:13:88:5B:28:4C:60:A7:45
a=group:BUNDLE 0 1 2
a=ice-options:trickle
a=msid-semantic:WMS *
m=video 9 UDP/TLS/RTP/SAVPF 120 124 121 125 126 127 97 98
c=IN IP4 0.0.0.0
a=recvonly
a=extmap:3 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:4 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:5 urn:ietf:params:rtp-hdrext:toffset
a=extmap:6/recvonly http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:7 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=fmtp:126 profile-level-id=42e01f;level-asymmetry-allowed=1;packetization-mode=1
a=fmtp:97 profile-level-id=42e01f;level-asymmetry-allowed=1
a=fmtp:120 max-fs=12288;max-fr=60
a=fmtp:124 apt=120
a=fmtp:121 max-fs=12288;max-fr=60
a=fmtp:125 apt=121
a=fmtp:127 apt=126
a=fmtp:98 apt=97
a=ice-pwd:e2f571f28334aa91043ed38190223da9
a=ice-ufrag:9dfb71ef
a=mid:0
a=rtcp-fb:120 nack
a=rtcp-fb:120 nack pli
a=rtcp-fb:120 ccm fir
a=rtcp-fb:120 goog-remb
a=rtcp-fb:120 transport-cc
a=rtcp-fb:121 nack
a=rtcp-fb:121 nack pli
a=rtcp-fb:121 ccm fir
a=rtcp-fb:121 goog-remb
a=rtcp-fb:121 transport-cc
a=rtcp-fb:126 nack
a=rtcp-fb:126 nack pli
a=rtcp-fb:126 ccm fir
a=rtcp-fb:126 goog-remb
a=rtcp-fb:126 transport-cc
a=rtcp-fb:97 nack
a=rtcp-fb:97 nack pli
a=rtcp-fb:97 ccm fir
a=rtcp-fb:97 goog-remb
a=rtcp-fb:97 transport-cc
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:120 VP8/90000
a=rtpmap:124 rtx/90000
a=rtpmap:121 VP9/90000
a=rtpmap:125 rtx/90000
a=rtpmap:126 H264/90000
a=rtpmap:127 rtx/90000
a=rtpmap:97 H264/90000
a=rtpmap:98 rtx/90000
a=setup:actpass
a=ssrc:1644235696 cname:{36a6a74c-73a4-594b-9bb0-023b4d357280}
m=audio 9 UDP/TLS/RTP/SAVPF 109 9 0 8 101
c=IN IP4 0.0.0.0
a=recvonly
a=extmap:1 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2/recvonly urn:ietf:params:rtp-hdrext:csrc-audio-level
a=extmap:3 urn:ietf:params:rtp-hdrext:sdes:mid
a=fmtp:109 maxplaybackrate=48000;stereo=1;useinbandfec=1
a=fmtp:101 0-15
a=ice-pwd:e2f571f28334aa91043ed38190223da9
a=ice-ufrag:9dfb71ef
a=mid:1
a=rtcp-mux
a=rtpmap:109 opus/48000/2
a=rtpmap:9 G722/8000/1
a=rtpmap:0 PCMU/8000
a=rtpmap:8 PCMA/8000
a=rtpmap:101 telephone-event/8000
a=setup:actpass
a=ssrc:277637612 cname:{36a6a74c-73a4-594b-9bb0-023b4d357280}
m=application 9 UDP/DTLS/SCTP webrtc-datachannel
c=IN IP4 0.0.0.0
a=sendrecv
a=ice-pwd:e2f571f28334aa91043ed38190223da9
a=ice-ufrag:9dfb71ef
a=mid:2
a=setup:actpass
a=sctp-port:5000
a=max-message-size:1073741823
)",
    "level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
};

SdpMatch offer_1v1a1d_Chromium_Linux = SdpMatch{
    R"(v=0
o=- 4846147289032659091 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1 2
a=msid-semantic: WMS
m=video 9 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 122 102 121 127 120 125 107 108 109 124 119 123
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:XvdX
a=ice-pwd:VbwqLiodQFWAt3YVdyK/HG04
a=ice-options:trickle
a=fingerprint:sha-256 F0:6C:41:02:7D:AC:E0:CA:3B:2A:F9:92:F9:13:86:67:DA:71:5B:4E:E4:83:80:C5:87:3F:3B:4D:41:F2:91:44
a=setup:actpass
a=mid:0
a=extmap:1 urn:ietf:params:rtp-hdrext:toffset
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 urn:3gpp:video-orientation
a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:5 http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:6 http://www.webrtc.org/experiments/rtp-hdrext/video-content-type
a=extmap:7 http://www.webrtc.org/experiments/rtp-hdrext/video-timing
a=extmap:8 http://www.webrtc.org/experiments/rtp-hdrext/color-space
a=extmap:9 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:10 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:11 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtcp-fb:96 goog-remb
a=rtcp-fb:96 transport-cc
a=rtcp-fb:96 ccm fir
a=rtcp-fb:96 nack
a=rtcp-fb:96 nack pli
a=rtpmap:97 rtx/90000
a=fmtp:97 apt=96
a=rtpmap:98 VP9/90000
a=rtcp-fb:98 goog-remb
a=rtcp-fb:98 transport-cc
a=rtcp-fb:98 ccm fir
a=rtcp-fb:98 nack
a=rtcp-fb:98 nack pli
a=fmtp:98 profile-id=0
a=rtpmap:99 rtx/90000
a=fmtp:99 apt=98
a=rtpmap:100 VP9/90000
a=rtcp-fb:100 goog-remb
a=rtcp-fb:100 transport-cc
a=rtcp-fb:100 ccm fir
a=rtcp-fb:100 nack
a=rtcp-fb:100 nack pli
a=fmtp:100 profile-id=2
a=rtpmap:101 rtx/90000
a=fmtp:101 apt=100
a=rtpmap:122 VP9/90000
a=rtcp-fb:122 goog-remb
a=rtcp-fb:122 transport-cc
a=rtcp-fb:122 ccm fir
a=rtcp-fb:122 nack
a=rtcp-fb:122 nack pli
a=fmtp:122 profile-id=1
a=rtpmap:102 H264/90000
a=rtcp-fb:102 goog-remb
a=rtcp-fb:102 transport-cc
a=rtcp-fb:102 ccm fir
a=rtcp-fb:102 nack
a=rtcp-fb:102 nack pli
a=fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42001f
a=rtpmap:121 rtx/90000
a=fmtp:121 apt=102
a=rtpmap:127 H264/90000
a=rtcp-fb:127 goog-remb
a=rtcp-fb:127 transport-cc
a=rtcp-fb:127 ccm fir
a=rtcp-fb:127 nack
a=rtcp-fb:127 nack pli
a=fmtp:127 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42001f
a=rtpmap:120 rtx/90000
a=fmtp:120 apt=127
a=rtpmap:125 H264/90000
a=rtcp-fb:125 goog-remb
a=rtcp-fb:125 transport-cc
a=rtcp-fb:125 ccm fir
a=rtcp-fb:125 nack
a=rtcp-fb:125 nack pli
a=fmtp:125 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtpmap:107 rtx/90000
a=fmtp:107 apt=125
a=rtpmap:108 H264/90000
a=rtcp-fb:108 goog-remb
a=rtcp-fb:108 transport-cc
a=rtcp-fb:108 ccm fir
a=rtcp-fb:108 nack
a=rtcp-fb:108 nack pli
a=fmtp:108 level-asymmetry-allowed=1;packetization-mode=0;profile-level-id=42e01f
a=rtpmap:109 rtx/90000
a=fmtp:109 apt=108
a=rtpmap:124 red/90000
a=rtpmap:119 rtx/90000
a=fmtp:119 apt=124
a=rtpmap:123 ulpfec/90000
m=audio 9 UDP/TLS/RTP/SAVPF 111 103 104 9 0 8 106 105 13 110 112 113 126
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:XvdX
a=ice-pwd:VbwqLiodQFWAt3YVdyK/HG04
a=ice-options:trickle
a=fingerprint:sha-256 F0:6C:41:02:7D:AC:E0:CA:3B:2A:F9:92:F9:13:86:67:DA:71:5B:4E:E4:83:80:C5:87:3F:3B:4D:41:F2:91:44
a=setup:actpass
a=mid:1
a=extmap:14 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:4 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:9 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:10 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:11 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=rtcp-fb:111 transport-cc
a=fmtp:111 minptime=10;useinbandfec=1
a=rtpmap:103 ISAC/16000
a=rtpmap:104 ISAC/32000
a=rtpmap:9 G722/8000
a=rtpmap:0 PCMU/8000
a=rtpmap:8 PCMA/8000
a=rtpmap:106 CN/32000
a=rtpmap:105 CN/16000
a=rtpmap:13 CN/8000
a=rtpmap:110 telephone-event/48000
a=rtpmap:112 telephone-event/32000
a=rtpmap:113 telephone-event/16000
a=rtpmap:126 telephone-event/8000
m=application 9 UDP/DTLS/SCTP webrtc-datachannel
c=IN IP4 0.0.0.0
a=ice-ufrag:XvdX
a=ice-pwd:VbwqLiodQFWAt3YVdyK/HG04
a=ice-options:trickle
a=fingerprint:sha-256 F0:6C:41:02:7D:AC:E0:CA:3B:2A:F9:92:F9:13:86:67:DA:71:5B:4E:E4:83:80:C5:87:3F:3B:4D:41:F2:91:44
a=setup:actpass
a=mid:2
a=sctp-port:5000
a=max-message-size:262144
)",
    "level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
};

SdpMatch offer_1v1a1d_Safari_Mac = SdpMatch{
    R"(v=0
o=- 1787042925906504798 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1 2
a=msid-semantic: WMS
m=video 9 UDP/TLS/RTP/SAVPF 96 97 98 99 100 101 127 125 104
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tPim
a=ice-pwd:Jcd6kb0MxzrIFwHHgNzy2fkO
a=ice-options:trickle
a=fingerprint:sha-256 F8:18:88:48:62:2A:67:F5:37:77:25:E9:8D:D8:98:99:38:F5:0D:CC:D4:B7:B3:CD:47:CC:5F:F9:FE:C0:94:BA
a=setup:actpass
a=mid:0
a=extmap:14 urn:ietf:params:rtp-hdrext:toffset
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:13 urn:3gpp:video-orientation
a=extmap:3 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:12 http://www.webrtc.org/experiments/rtp-hdrext/playout-delay
a=extmap:11 http://www.webrtc.org/experiments/rtp-hdrext/video-content-type
a=extmap:7 http://www.webrtc.org/experiments/rtp-hdrext/video-timing
a=extmap:8 http://tools.ietf.org/html/draft-ietf-avtext-framemarking-07
a=extmap:9 http://www.webrtc.org/experiments/rtp-hdrext/color-space
a=extmap:4 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:5 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:6 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=rtcp-fb:96 goog-remb
a=rtcp-fb:96 transport-cc
a=rtcp-fb:96 ccm fir
a=rtcp-fb:96 nack
a=rtcp-fb:96 nack pli
a=fmtp:96 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=640c1f
a=rtpmap:97 rtx/90000
a=fmtp:97 apt=96
a=rtpmap:98 H264/90000
a=rtcp-fb:98 goog-remb
a=rtcp-fb:98 transport-cc
a=rtcp-fb:98 ccm fir
a=rtcp-fb:98 nack
a=rtcp-fb:98 nack pli
a=fmtp:98 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtpmap:99 rtx/90000
a=fmtp:99 apt=98
a=rtpmap:100 VP8/90000
a=rtcp-fb:100 goog-remb
a=rtcp-fb:100 transport-cc
a=rtcp-fb:100 ccm fir
a=rtcp-fb:100 nack
a=rtcp-fb:100 nack pli
a=rtpmap:101 rtx/90000
a=fmtp:101 apt=100
a=rtpmap:127 red/90000
a=rtpmap:125 rtx/90000
a=fmtp:125 apt=127
a=rtpmap:104 ulpfec/90000
m=audio 9 UDP/TLS/RTP/SAVPF 111 103 9 102 0 8 105 13 110 113 126
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tPim
a=ice-pwd:Jcd6kb0MxzrIFwHHgNzy2fkO
a=ice-options:trickle
a=fingerprint:sha-256 F8:18:88:48:62:2A:67:F5:37:77:25:E9:8D:D8:98:99:38:F5:0D:CC:D4:B7:B3:CD:47:CC:5F:F9:FE:C0:94:BA
a=setup:actpass
a=mid:1
a=extmap:1 urn:ietf:params:rtp-hdrext:ssrc-audio-level
a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time
a=extmap:3 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
a=extmap:4 urn:ietf:params:rtp-hdrext:sdes:mid
a=extmap:5 urn:ietf:params:rtp-hdrext:sdes:rtp-stream-id
a=extmap:6 urn:ietf:params:rtp-hdrext:sdes:repaired-rtp-stream-id
a=sendrecv
a=msid:- 53a91694-a120-4a65-96be-f164d2695455
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=rtcp-fb:111 transport-cc
a=fmtp:111 minptime=10;useinbandfec=1
a=rtpmap:103 ISAC/16000
a=rtpmap:9 G722/8000
a=rtpmap:102 ILBC/8000
a=rtpmap:0 PCMU/8000
a=rtpmap:8 PCMA/8000
a=rtpmap:105 CN/16000
a=rtpmap:13 CN/8000
a=rtpmap:110 telephone-event/48000
a=rtpmap:113 telephone-event/16000
a=rtpmap:126 telephone-event/8000
a=ssrc:2805193976 cname:7QoBnlnTDjko/niB
a=ssrc:2805193976 msid:- 53a91694-a120-4a65-96be-f164d2695455
a=ssrc:2805193976 mslabel:-
a=ssrc:2805193976 label:53a91694-a120-4a65-96be-f164d2695455
m=application 9 UDP/DTLS/SCTP webrtc-datachannel
c=IN IP4 0.0.0.0
a=ice-ufrag:tPim
a=ice-pwd:Jcd6kb0MxzrIFwHHgNzy2fkO
a=ice-options:trickle
a=fingerprint:sha-256 F8:18:88:48:62:2A:67:F5:37:77:25:E9:8D:D8:98:99:38:F5:0D:CC:D4:B7:B3:CD:47:CC:5F:F9:FE:C0:94:BA
a=setup:actpass
a=mid:2
a=sctp-port:5000
a=max-message-size:262144
)",
    "level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f",
};

// 1v1a1d represents 1 video + 1 audio + 1 data channel
INSTANTIATE_TEST_SUITE_P(SdpApiTest_SdpMatch_Chrome, SdpApiTest_SdpMatch,
                        ::testing::Values(offer_1v1a1d_Chrome_Android, offer_1v1a1d_Chrome_Linux,
                                          offer_1v1a1d_Chrome_Mac)); // the last comma is used to silent a warning

INSTANTIATE_TEST_SUITE_P(SdpApiTest_SdpMatch_Firefox, SdpApiTest_SdpMatch, ::testing::Values(offer_1v1a1d_Firefox_Linux, offer_1v1a1d_Firefox_Mac));

INSTANTIATE_TEST_SUITE_P(SdpApiTest_SdpMatch_Chromium, SdpApiTest_SdpMatch, ::testing::Values(offer_1v1a1d_Chromium_Linux));

INSTANTIATE_TEST_SUITE_P(SdpApiTest_SdpMatch_Safari, SdpApiTest_SdpMatch, ::testing::Values(offer_1v1a1d_Safari_Mac));

// Test case-insensitive codec matching for OPUS
TEST_F(SdpApiTest, caseInsensitiveCodecMatching_OPUS)
{
    RtcConfiguration configuration;
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PRtcRtpTransceiver transceiver = nullptr;
    RtcMediaStreamTrack track;
    RtcSessionDescriptionInit offerSdp;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&offerSdp, 0x00, SIZEOF(RtcSessionDescriptionInit));

    // SDP offer with capitalized OPUS (instead of lowercase opus)
    auto sdpOffer = R"(v=0
o=- 3236679289542986524 0 IN IP4 0.0.0.0
s=-
t=0 0
a=ice-options:trickle
a=group:BUNDLE audio0
m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 0.0.0.0
a=setup:actpass
a=ice-ufrag:raliw7w40wB2zDu880kYOHG3m0ftNyys
a=ice-pwd:KWXR7ud6QBxjXQfW4QhKNO2HVPez9DPP
a=rtcp-mux
a=rtcp-rsize
a=sendrecv
a=rtpmap:111 OPUS/48000/2
a=rtcp-fb:111 transport-cc
a=ssrc:47552272 msid:user1379891550@host-400f95df webrtctransceiver2
a=ssrc:47552272 cname:user1379891550@host-400f95df
a=mid:audio0
a=fingerprint:sha-256 E8:35:78:98:04:A5:22:B7:47:65:5F:E1:A0:BD:C6:1B:2B:4E:14:41:E1:C8:1A:99:46:3C:FD:06:6F:94:A2:0C
a=rtcp-mux-only
)";

    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_ALL;
    configuration.kvsRtcConfiguration.generatedCertificateBits = GENERATED_CERTIFICATE_BITS;
    SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    track.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
    track.codec = RTC_CODEC_OPUS;
    STRNCPY(track.streamId, "audioStream1", MAX_MEDIA_STREAM_ID_LEN);
    STRNCPY(track.trackId, "audioTrack1", MAX_MEDIA_STREAM_TRACK_ID_LEN);

    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, sdpOffer, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &transceiver));

    RtcSessionDescriptionInit answerSdp;
    MEMSET(&answerSdp, 0x00, SIZEOF(RtcSessionDescriptionInit));

    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

    std::string answer(answerSdp.sdp);
    
    // Verify that the answer contains sendrecv (not inactive) for audio
    EXPECT_NE(std::string::npos, answer.find("a=sendrecv"));
    EXPECT_EQ(std::string::npos, answer.find("a=inactive"));
    
    // Verify that the answer contains the correct OPUS rtpmap with payload type 111
    EXPECT_NE(std::string::npos, answer.find("a=rtpmap:111 opus/48000/2"));
    
    // Verify that it doesn't contain fake stream/track
    EXPECT_EQ(std::string::npos, answer.find("fakeStream"));
    EXPECT_EQ(std::string::npos, answer.find("fakeTrack"));

    EXPECT_EQ(STATUS_SUCCESS, closePeerConnection(pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(SdpApiTest, addTransceiverUnknownCodecId_returnsStatusNotImplemented)
{
    PRtcPeerConnection offerPc = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    // Create peer connection
    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);

    RtcMediaStreamTrack track;
    PRtcRtpTransceiver pTransceiver;
    RtcRtpTransceiverInit rtcRtpTransceiverInit;
    rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;

    MEMSET(&track, 0x00, SIZEOF(RtcMediaStreamTrack));

    track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    track.codec = RTC_CODEC_MAX;
    STRCPY(track.streamId, "myKvsVideoStream");
    STRCPY(track.trackId, "myTrack");

    EXPECT_EQ(STATUS_NOT_IMPLEMENTED, addTransceiver(offerPc, &track, &rtcRtpTransceiverInit, &pTransceiver));

    closePeerConnection(offerPc);
    freePeerConnection(&offerPc);
}

// Attribute name and value on colon path must be truncated to their max lengths
TEST_F(SdpApiTest, deserializeSessionDescription_AttributeKeyValuesTruncated)
{
    // Try constructing 1 longer than max
    std::string longName(MAX_SDP_ATTRIBUTE_NAME_LENGTH + 1, 'A');
    std::string longValue(MAX_SDP_ATTRIBUTE_VALUE_LENGTH + 1, 'V');

    std::string sessionSdp = "v=0\n"
                             "o=- 1 1 IN IP4 127.0.0.1\n"
                             "s=test\n"
                             "t=0 0\n"
                             "a=" + longName + ":" + longValue + "\n";
    std::string mediaSdp =
        "v=0\n"
        "o=- 1 1 IN IP4 127.0.0.1\n"
        "s=test\n"
        "t=0 0\n"
        "m=video 9 UDP/TLS/RTP/SAVPF 96\n"
        "a=" + longName + ":" + longValue + "\n";

    assertLFAndCRLF((PCHAR) sessionSdp.c_str(), (INT32) sessionSdp.size(), [&](PCHAR sdp) {
        SessionDescription sessionDescription;
        MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
        EXPECT_EQ(deserializeSessionDescription(&sessionDescription, sdp), STATUS_SUCCESS);
        EXPECT_EQ(sessionDescription.sessionAttributesCount, 1);
        EXPECT_EQ(STRLEN(sessionDescription.sdpAttributes[0].attributeName), MAX_SDP_ATTRIBUTE_NAME_LENGTH);
        EXPECT_EQ(STRNCMP(sessionDescription.sdpAttributes[0].attributeName, longName.c_str(), MAX_SDP_ATTRIBUTE_NAME_LENGTH), 0);
        EXPECT_EQ(STRLEN(sessionDescription.sdpAttributes[0].attributeValue), MAX_SDP_ATTRIBUTE_VALUE_LENGTH);
        EXPECT_EQ(STRNCMP(sessionDescription.sdpAttributes[0].attributeValue, longValue.c_str(), MAX_SDP_ATTRIBUTE_VALUE_LENGTH), 0);
    });

    assertLFAndCRLF((PCHAR) mediaSdp.c_str(), (INT32) mediaSdp.size(), [&](PCHAR sdp) {
        SessionDescription sessionDescription;
        MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
        EXPECT_EQ(deserializeSessionDescription(&sessionDescription, sdp), STATUS_SUCCESS);
        EXPECT_EQ(sessionDescription.mediaCount, 1);
        EXPECT_EQ(sessionDescription.mediaDescriptions[0].mediaAttributesCount, 1);
        EXPECT_EQ(STRLEN(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeName), MAX_SDP_ATTRIBUTE_NAME_LENGTH);
        EXPECT_EQ(STRNCMP(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeName, longName.c_str(), MAX_SDP_ATTRIBUTE_NAME_LENGTH), 0);
        EXPECT_EQ(STRLEN(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeValue), MAX_SDP_ATTRIBUTE_VALUE_LENGTH);
        EXPECT_EQ(STRNCMP(sessionDescription.mediaDescriptions[0].sdpAttributes[0].attributeValue, longValue.c_str(), MAX_SDP_ATTRIBUTE_VALUE_LENGTH),
                  0);
    });
}

class IntersectTransceiverDirectionE2ETest : public SdpApiTest,
    public ::testing::WithParamInterface<std::tuple<RTC_RTP_TRANSCEIVER_DIRECTION, RTC_RTP_TRANSCEIVER_DIRECTION, 
                                                      RTC_RTP_TRANSCEIVER_DIRECTION, RTC_RTP_TRANSCEIVER_DIRECTION,
                                                      const char*, const char*>> {};

TEST_P(IntersectTransceiverDirectionE2ETest, DirectionNegotiation)
{
    RTC_RTP_TRANSCEIVER_DIRECTION videoOfferDir, audioOfferDir, videoLocalDir, audioLocalDir;
    const char *expectedVideoDir, *expectedAudioDir;
    std::tie(videoOfferDir, audioOfferDir, videoLocalDir, audioLocalDir, expectedVideoDir, expectedAudioDir) = GetParam();

    auto dirToStr = [](RTC_RTP_TRANSCEIVER_DIRECTION dir) -> const char* {
        switch(dir) {
            case RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV: return "sendrecv";
            case RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY: return "sendonly";
            case RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY: return "recvonly";
            case RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE: return "inactive";
            default: break;
        }
        ADD_FAILURE() << "Unexpected transceiver direction: " << dir;
        return "";
    };

    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0 1
m=video 9 UDP/TLS/RTP/SAVPF 96
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:0
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=)") + dirToStr(videoOfferDir) + R"(
m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:1
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=)" + dirToStr(audioOfferDir) + "\n";

    RtcConfiguration configuration{};
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcMediaStreamTrack videoTrack{}, audioTrack{};
    PRtcRtpTransceiver videoTransceiver = nullptr, audioTransceiver = nullptr;
    RtcSessionDescriptionInit offerSdp{}, answerSdp{};
    RtcRtpTransceiverInit videoInit{}, audioInit{};

    videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRCPY(videoTrack.streamId, "videoStream");
    STRCPY(videoTrack.trackId, "videoTrack");
    videoInit.direction = videoLocalDir;

    audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
    audioTrack.codec = RTC_CODEC_OPUS;
    STRCPY(audioTrack.streamId, "audioStream");
    STRCPY(audioTrack.trackId, "audioTrack");
    audioInit.direction = audioLocalDir;

    offerSdp.type = SDP_TYPE_OFFER;
    STRCPY(offerSdp.sdp, offer.c_str());

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &videoTrack, &videoInit, &videoTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &audioTrack, &audioInit, &audioTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

    std::string answer(answerSdp.sdp);
    size_t videoPos = answer.find("m=video");
    size_t audioPos = answer.find("m=audio");
    ASSERT_NE(videoPos, std::string::npos);
    ASSERT_NE(audioPos, std::string::npos);

    std::string videoAttr = "a=" + std::string(expectedVideoDir);
    std::string audioAttr = "a=" + std::string(expectedAudioDir);

    size_t videoDir = answer.find(videoAttr, videoPos);
    size_t audioDir = answer.find(audioAttr, audioPos);

    EXPECT_NE(videoDir, std::string::npos) << "Expected video direction: " << expectedVideoDir << "\nAnswer SDP:\n" << answer;
    if (videoDir != std::string::npos) {
        EXPECT_LT(videoDir, audioPos) << "Video direction must be in video section";
    }
    EXPECT_NE(audioDir, std::string::npos) << "Expected audio direction: " << expectedAudioDir << "\nAnswer SDP:\n" << answer;
    if (audioDir != std::string::npos) {
        EXPECT_GT(audioDir, audioPos) << "Audio direction must be in audio section";
    }

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

INSTANTIATE_TEST_SUITE_P(SdpApiTest, IntersectTransceiverDirectionE2ETest,
    ::testing::Values(
        // tuple: [video offer dir, audio offer dir, video (transceiver) local dir, audio (transceiver) local dir, expected video answer, expected audio answer]

        // INACTIVE cases - inactive + anything = inactive
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE,
                        RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE,
                        "inactive", "inactive"),
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        "inactive", "inactive"),
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        "inactive", "sendrecv"),
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        "sendrecv", "inactive"),
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                        "inactive", "sendonly"),
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                        "sendonly", "inactive"),
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                        RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY,
                        "inactive", "recvonly"),
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE,
                        RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY,
                        "recvonly", "inactive"),

        // INACTIVE - both senders or receivers
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        "inactive", "sendrecv"), // video: both recv (inactive), audio: both sendrecv
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        "inactive", "sendrecv"), // video: both send (inactive), audio: both sendrecv
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                        "inactive", "inactive"), // both send only (inactive)

        // Offer is sendrecv, configure with various local transceivers
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, 
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, 
                        "sendrecv", "sendrecv"), // local sends and receives both
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                        "sendonly", "sendonly"), // local sends
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY,
                        "recvonly", "recvonly"), // local receives
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                        "recvonly", "sendonly"), // local video recv, audio send
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY,
                        "sendonly", "recvonly"), // local video send, audio recv

        // One and two-way mixed
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, 
                        RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, 
                        "recvonly", "sendonly"), // local video recv, audio send
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, 
                        RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, 
                        "recvonly", "recvonly"), // local video recv, audio recv
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, 
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, 
                        "sendonly", "sendonly"), // local video send, audio send
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, 
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, 
                        "sendonly", "recvonly"), // local video send, audio recv
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        "sendonly", "sendrecv"), // local video send, audio sendrecv
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        "sendonly", "sendrecv"), // local video transceiver sendrecv goes to sendonly, audio sendrecv
        std::make_tuple(RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV,
                        RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY, RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY,
                        "sendonly", "sendonly") // local video send, audio send
    ));

TEST_F(SdpApiTest, intersectTransceiverDirection_SendVideoBackNoAudio)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0 1
m=video 9 UDP/TLS/RTP/SAVPF 96
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:0
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=recvonly
m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:1
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=sendrecv
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack videoTrack{}, audioTrack{};
        PRtcRtpTransceiver videoTransceiver = nullptr, audioTransceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{}, answerSdp{};
        RtcRtpTransceiverInit videoInit{}, audioInit{};

        videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(videoTrack.streamId, "videoStream");
        STRCPY(videoTrack.trackId, "videoTrack");
        videoInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY;

        audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        audioTrack.codec = RTC_CODEC_OPUS;
        STRCPY(audioTrack.streamId, "audioStream");
        STRCPY(audioTrack.trackId, "audioTrack");
        audioInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY;

        offerSdp.type = SDP_TYPE_OFFER;
        STRCPY(offerSdp.sdp, sdp);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &videoTrack, &videoInit, &videoTransceiver));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &audioTrack, &audioInit, &audioTransceiver));
        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer(answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "m=video", answer);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "m=audio", answer);
        
        // Find positions of media sections
        size_t videoPos = answer.find("m=video");
        size_t audioPos = answer.find("m=audio");
        
        // Find direction attributes, searching from each media section start
        size_t videoSendonly = answer.find("a=sendonly", videoPos);
        size_t audioRecvonly = answer.find("a=recvonly", audioPos);
        
        // Verify video has sendonly (offer recvonly + answer sendonly = sendonly)
        EXPECT_NE(videoSendonly, std::string::npos);
        EXPECT_LT(videoSendonly, audioPos); // sendonly must be before audio section (i.e., in video section)
        
        // Verify audio has recvonly (offer sendrecv + answer recvonly = recvonly)
        EXPECT_NE(audioRecvonly, std::string::npos);
        EXPECT_GT(audioRecvonly, audioPos); // recvonly must be after audio section start (i.e., in audio section)

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

TEST_F(SdpApiTest, intersectTransceiverDirection_SendBothVideoAndAudioBack)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0 1
m=video 9 UDP/TLS/RTP/SAVPF 96
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:0
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=recvonly
m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 0.0.0.0
a=setup:actpass
a=mid:1
a=ice-ufrag:WWlXtoHfeAVCwqHc
a=ice-pwd:GvmyTnsfVtQuxuoareyqyAapQRoAeMdp
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=sendrecv
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack videoTrack{}, audioTrack{};
        PRtcRtpTransceiver videoTransceiver = nullptr, audioTransceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{}, answerSdp{};
        RtcRtpTransceiverInit videoInit{}, audioInit{};

        videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(videoTrack.streamId, "videoStream");
        STRCPY(videoTrack.trackId, "videoTrack");
        videoInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;

        audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        audioTrack.codec = RTC_CODEC_OPUS;
        STRCPY(audioTrack.streamId, "audioStream");
        STRCPY(audioTrack.trackId, "audioTrack");
        audioInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;

        offerSdp.type = SDP_TYPE_OFFER;
        STRCPY(offerSdp.sdp, sdp);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &videoTrack, &videoInit, &videoTransceiver));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &audioTrack, &audioInit, &audioTransceiver));
        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer(answerSdp.sdp);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "m=video", answer);
        EXPECT_PRED_FORMAT2(testing::IsSubstring, "m=audio", answer);

        // Find positions of media sections
        size_t videoPos = answer.find("m=video");
        size_t audioPos = answer.find("m=audio");

        // Find direction attributes, searching from each media section start
        size_t videoSendonly = answer.find("a=sendonly", videoPos);
        size_t audioSendrecv = answer.find("a=sendrecv", audioPos);

        // Verify video has sendonly (offer recvonly + answer sendrecv = sendonly)
        EXPECT_NE(videoSendonly, std::string::npos);
        EXPECT_LT(videoSendonly, audioPos); // sendonly must be before audio section (i.e., in video section)

        // Verify audio has recvonly (offer sendrecv + answer sendrecv = sendrecv)
        EXPECT_NE(audioSendrecv, std::string::npos);
        EXPECT_GT(audioSendrecv, audioPos); // sendrecv must be after audio section start (i.e., in audio section)

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

// All DTLS certificate fingerprints emitted and validated by this SDK use
// SHA-256 (see `dtlsCertificateFingerprint`), so `setRemoteDescription`
// must keep the sha-256 hex regardless of how many other algorithms the
// peer advertises. Modern peers (e.g. aiortc, current Chromium) emit
// `a=fingerprint:` lines for sha-256, sha-384 and sha-512 in that order.
// Without filtering on the algorithm prefix the last line wins, and DTLS
// verification later fails with `STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED`.
const auto sha256FingerprintHex =
    "51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31";
const auto sha384FingerprintLine = "a=fingerprint:sha-384 "
                                   "9C:0E:6F:3D:3F:60:36:91:71:51:8B:18:1A:5A:13:5C:0E:1F:34:0B:5C:9D:01:7A:0F:71:60:C5:8B:0C:79"
                                   ":80:3A:F2:1E:C0:18:99:60:8E:25:7C:5C:0F:46:5C:F1:55";
const auto sha512FingerprintLine = "a=fingerprint:sha-512 "
                                   "1C:84:39:E0:24:8B:F8:1F:9B:7E:84:1A:9F:24:43:60:7B:0F:A6:1C:0C:34:6E:C5:BF:67:3F:D6:80:35:5C"
                                   ":F0:9D:0F:F0:D9:5A:55:6F:5F:80:9D:71:9F:62:F0:51:1E:1F:60:09:B6:51:1C:1D:CE:91:0F:25:8E:11:A4:B5:84";

static void runSetRemoteDescriptionAndAssertSha256Picked(PCHAR sdp, PCHAR expectedSha256Hex)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    RtcConfiguration rtcConfiguration;
    RtcSessionDescriptionInit rtcSessionDescriptionInit;

    MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));

    EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);

    STRCPY(rtcSessionDescriptionInit.sdp, sdp);
    rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
    EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);

    EXPECT_STREQ(((PKvsPeerConnection) pRtcPeerConnection)->remoteCertificateFingerprint, expectedSha256Hex);

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(SdpApiTest, setRemoteDescription_PicksSha256WhenSha256IsFirstFingerprintLine)
{
    auto offer = std::string(R"(v=0
o=- 7732543171158289043 1565379274 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 1
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 )") + sha256FingerprintHex + "\n" + sha384FingerprintLine + "\n" + sha512FingerprintLine + R"(
a=setup:actpass
a=mid:1
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
)";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(),
                    [](PCHAR sdp) { runSetRemoteDescriptionAndAssertSha256Picked(sdp, (PCHAR) sha256FingerprintHex); });
}

// Same selection logic, but the sha-256 line is *last* in the list —
// guards against a bug that selects by position rather than by hash name.
TEST_F(SdpApiTest, setRemoteDescription_PicksSha256WhenSha256IsLastFingerprintLine)
{
    auto offer = std::string(R"(v=0
o=- 7732543171158289043 1565379274 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 1
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
)") + sha512FingerprintLine + "\n" + sha384FingerprintLine + "\na=fingerprint:sha-256 " + sha256FingerprintHex + R"(
a=setup:actpass
a=mid:1
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
)";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(),
                    [](PCHAR sdp) { runSetRemoteDescriptionAndAssertSha256Picked(sdp, (PCHAR) sha256FingerprintHex); });
}

// If the peer advertises only non-sha256 fingerprints (sha-384/sha-512), the
// filter must reject all of them and `setRemoteDescription` must fail with
// `STATUS_SESSION_DESCRIPTION_MISSING_CERTIFICATE_FINGERPRINT` rather than
// silently storing an empty fingerprint string and deferring the failure to
// the DTLS handshake. This guards against the inverse of the sha-256 selection
// bug — a regression that, say, defaults to the last seen line on no-match.
static void runSetRemoteDescriptionAndAssertMissingFingerprint(PCHAR sdp)
{
    PRtcPeerConnection pRtcPeerConnection = NULL;
    RtcConfiguration rtcConfiguration;
    RtcSessionDescriptionInit rtcSessionDescriptionInit;

    MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
    MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));

    EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);

    STRCPY(rtcSessionDescriptionInit.sdp, sdp);
    rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
    EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit),
              STATUS_SESSION_DESCRIPTION_MISSING_CERTIFICATE_FINGERPRINT);

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

TEST_F(SdpApiTest, setRemoteDescription_FailsWhenNoSha256FingerprintProvided)
{
    auto offer = std::string(R"(v=0
o=- 7732543171158289043 1565379274 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 1
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
)") + sha384FingerprintLine + "\n" + sha512FingerprintLine + R"(
a=setup:actpass
a=mid:1
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
)";

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(),
                    [](PCHAR sdp) { runSetRemoteDescriptionAndAssertMissingFingerprint(sdp); });
}

TEST_F(SdpApiTest, whenRemoteOfferIncludesTwcc_thenAnswerIncludesTwcc)
{
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=fmtp:96 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtcp-fb:96 transport-cc
a=extmap:5 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        PRtcRtpTransceiver pRtcRtpTransceiver = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack rtcMediaStreamTrack;
        RtcRtpTransceiverInit rtcRtpTransceiverInit;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&rtcMediaStreamTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
        MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
        rtcMediaStreamTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        rtcMediaStreamTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(rtcMediaStreamTrack.streamId, "myKvsVideoStream");
        STRCPY(rtcMediaStreamTrack.trackId, "myTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &rtcMediaStreamTrack, &rtcRtpTransceiverInit, &pRtcRtpTransceiver), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);

        std::string answerSdp(rtcSessionDescriptionInit.sdp);

        // Answer must contain the TWCC extmap with the same ext ID (5) from the offer
        std::string expectedExtmap = "a=extmap:5 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01";
        EXPECT_NE(answerSdp.find(expectedExtmap), std::string::npos);

        // Answer must also contain the rtcp-fb transport-cc line
        EXPECT_NE(answerSdp.find("transport-cc"), std::string::npos);

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

// Check: TWCC is NOT enabled when the remote offer has extmap but no rtcp-fb transport-cc (partial)
TEST_F(SdpApiTest, whenRemoteOfferPartiallyIncludesTwccHasExtMapMissingTransportCC_thenAnswerDisablesTwcc)
{
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=fmtp:96 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=extmap:5 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        PRtcRtpTransceiver pRtcRtpTransceiver = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack rtcMediaStreamTrack;
        RtcRtpTransceiverInit rtcRtpTransceiverInit;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&rtcMediaStreamTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
        MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
        rtcMediaStreamTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        rtcMediaStreamTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(rtcMediaStreamTrack.streamId, "myKvsVideoStream");
        STRCPY(rtcMediaStreamTrack.trackId, "myTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &rtcMediaStreamTrack, &rtcRtpTransceiverInit, &pRtcRtpTransceiver), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);

        std::string answerSdp(rtcSessionDescriptionInit.sdp);

        // Answer must NOT contain TWCC since the offer only had extmap without rtcp-fb
        EXPECT_EQ(answerSdp.find(TWCC_EXT_URL), std::string::npos);
        EXPECT_EQ(answerSdp.find("transport-cc"), std::string::npos);

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

// Check: TWCC is NOT enabled when the remote offer has rtcp-fb transport-cc but no extmap (partial)
TEST_F(SdpApiTest, whenRemoteOfferPartiallyIncludesTwccHasTransportCCMissingExtMap_thenAnswerDisablesTwcc)
{
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=fmtp:96 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtcp-fb:96 transport-cc
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        PRtcRtpTransceiver pRtcRtpTransceiver = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack rtcMediaStreamTrack;
        RtcRtpTransceiverInit rtcRtpTransceiverInit;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&rtcMediaStreamTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
        MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
        rtcMediaStreamTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        rtcMediaStreamTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(rtcMediaStreamTrack.streamId, "myKvsVideoStream");
        STRCPY(rtcMediaStreamTrack.trackId, "myTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &rtcMediaStreamTrack, &rtcRtpTransceiverInit, &pRtcRtpTransceiver), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);

        std::string answerSdp(rtcSessionDescriptionInit.sdp);

        // Answer must NOT contain TWCC since the offer only had rtcp-fb without extmap
        EXPECT_EQ(answerSdp.find(TWCC_EXT_URL), std::string::npos);
        EXPECT_EQ(answerSdp.find("transport-cc"), std::string::npos);

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

// Check: TWCC is NOT enabled when the remote offer supports it, but the local configuration disables it
TEST_F(SdpApiTest, whenLocalDisablesTwcc_thenAnswerExcludesTwcc)
{
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=fmtp:96 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtcp-fb:96 transport-cc
a=extmap:5 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        PRtcRtpTransceiver pRtcRtpTransceiver = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack rtcMediaStreamTrack;
        RtcRtpTransceiverInit rtcRtpTransceiverInit;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&rtcMediaStreamTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
        MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

        // Disable TWCC
        rtcConfiguration.kvsRtcConfiguration.disableSenderSideBandwidthEstimation = TRUE;

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV;
        rtcMediaStreamTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        rtcMediaStreamTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(rtcMediaStreamTrack.streamId, "myKvsVideoStream");
        STRCPY(rtcMediaStreamTrack.trackId, "myTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &rtcMediaStreamTrack, &rtcRtpTransceiverInit, &pRtcRtpTransceiver), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);

        std::string answerSdp(rtcSessionDescriptionInit.sdp);

        // Answer must NOT contain TWCC since the local configuration disallowed it
        EXPECT_EQ(answerSdp.find(TWCC_EXT_URL), std::string::npos);
        EXPECT_EQ(answerSdp.find("transport-cc"), std::string::npos);

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

// Check: When remote offer has TWCC on video m-line only (like Firefox), the answer includes TWCC only on video, not audio
TEST_F(SdpApiTest, whenRemoteOfferHasTwccOnVideoOnly_thenAnswerIncludesTwccOnVideoOnly)
{
    // Firefox-style offer: audio + video, TWCC extmap only on video m-line
    CHAR remoteSessionDescription[] = R"(v=0
o=mozilla...THIS_IS_SDPARTA-99.0 1594401690149404988 0 IN IP4 0.0.0.0
s=-
t=0 0
a=group:BUNDLE 0 1
a=ice-options:trickle
a=msid-semantic: WMS *
m=audio 9 UDP/TLS/RTP/SAVPF 109
c=IN IP4 0.0.0.0
a=recvonly
a=ice-ufrag:6ca5a4b1
a=ice-pwd:e19ac94391e12f14994bdaaa7b4fc812
a=fingerprint:sha-256 59:DE:2A:3C:0B:B9:68:EB:D9:7E:40:60:5C:90:E7:1D:2E:C1:B1:9A:FF:88:B7:D7:38:10:98:8B:F2:9C:5C:42
a=setup:actpass
a=mid:0
a=rtcp-mux
a=rtpmap:109 opus/48000/2
a=fmtp:109 maxplaybackrate=48000;stereo=1;useinbandfec=1
m=video 9 UDP/TLS/RTP/SAVPF 126
c=IN IP4 0.0.0.0
a=recvonly
a=ice-ufrag:6ca5a4b1
a=ice-pwd:e19ac94391e12f14994bdaaa7b4fc812
a=fingerprint:sha-256 59:DE:2A:3C:0B:B9:68:EB:D9:7E:40:60:5C:90:E7:1D:2E:C1:B1:9A:FF:88:B7:D7:38:10:98:8B:F2:9C:5C:42
a=setup:actpass
a=mid:1
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:126 H264/90000
a=fmtp:126 profile-level-id=42e01f;level-asymmetry-allowed=1;packetization-mode=1
a=rtcp-fb:126 nack
a=rtcp-fb:126 nack pli
a=rtcp-fb:126 transport-cc
a=extmap:7 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        PRtcRtpTransceiver pAudioTransceiver = NULL;
        PRtcRtpTransceiver pVideoTransceiver = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack audioTrack, videoTrack;
        RtcRtpTransceiverInit rtcRtpTransceiverInit;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&audioTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&videoTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
        MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY;

        audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        audioTrack.codec = RTC_CODEC_OPUS;
        STRCPY(audioTrack.streamId, "myKvsVideoStream");
        STRCPY(audioTrack.trackId, "myAudioTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &audioTrack, &rtcRtpTransceiverInit, &pAudioTransceiver), STATUS_SUCCESS);

        videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(videoTrack.streamId, "myKvsVideoStream");
        STRCPY(videoTrack.trackId, "myVideoTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &videoTrack, &rtcRtpTransceiverInit, &pVideoTransceiver), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);

        std::string answerSdp(rtcSessionDescriptionInit.sdp);

        // Split the answer SDP into audio (m=audio) and video (m=video) sections
        auto audioPos = answerSdp.find("m=audio");
        auto videoPos = answerSdp.find("m=video");
        ASSERT_NE(audioPos, std::string::npos);
        ASSERT_NE(videoPos, std::string::npos);

        std::string audioSection = answerSdp.substr(audioPos, videoPos - audioPos);
        std::string videoSection = answerSdp.substr(videoPos);

        // Audio section must NOT contain TWCC extmap or transport-cc
        EXPECT_EQ(audioSection.find(TWCC_EXT_URL), std::string::npos);
        EXPECT_EQ(audioSection.find("transport-cc"), std::string::npos);

        // Video section MUST contain TWCC extmap and transport-cc
        EXPECT_NE(videoSection.find(TWCC_EXT_URL), std::string::npos);
        EXPECT_NE(videoSection.find("transport-cc"), std::string::npos);

        // Verify per-transceiver twccEnabled flags
        PKvsRtpTransceiver pKvsAudioTransceiver = (PKvsRtpTransceiver) pAudioTransceiver;
        PKvsRtpTransceiver pKvsVideoTransceiver = (PKvsRtpTransceiver) pVideoTransceiver;
        EXPECT_FALSE(pKvsAudioTransceiver->twccEnabled);
        EXPECT_TRUE(pKvsVideoTransceiver->twccEnabled);

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

// Check: When remote offer has TWCC on both audio and video, the answer includes TWCC on both
TEST_F(SdpApiTest, whenRemoteOfferHasTwccOnBothMlines_thenAnswerIncludesTwccOnBoth)
{
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0 1
a=msid-semantic: WMS
m=audio 9 UDP/TLS/RTP/SAVPF 109
c=IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:0
a=recvonly
a=rtcp-mux
a=rtpmap:109 opus/48000/2
a=fmtp:109 maxplaybackrate=48000;stereo=1;useinbandfec=1
a=rtcp-fb:109 transport-cc
a=extmap:5 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
m=video 9 UDP/TLS/RTP/SAVPF 96
c=IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:1
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H264/90000
a=fmtp:96 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtcp-fb:96 transport-cc
a=extmap:5 http://www.ietf.org/id/draft-holmer-rmcat-transport-wide-cc-extensions-01
)";

    assertLFAndCRLF(remoteSessionDescription, ARRAY_SIZE(remoteSessionDescription) - 1, [](PCHAR sdp) {
        PRtcPeerConnection pRtcPeerConnection = NULL;
        PRtcRtpTransceiver pAudioTransceiver = NULL;
        PRtcRtpTransceiver pVideoTransceiver = NULL;
        RtcConfiguration rtcConfiguration;
        RtcMediaStreamTrack audioTrack, videoTrack;
        RtcRtpTransceiverInit rtcRtpTransceiverInit;
        RtcSessionDescriptionInit rtcSessionDescriptionInit;

        MEMSET(&rtcConfiguration, 0x00, SIZEOF(RtcConfiguration));
        MEMSET(&audioTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&videoTrack, 0x00, SIZEOF(RtcMediaStreamTrack));
        MEMSET(&rtcSessionDescriptionInit, 0x00, SIZEOF(RtcSessionDescriptionInit));
        MEMSET(&rtcRtpTransceiverInit, 0x00, SIZEOF(RtcRtpTransceiverInit));

        EXPECT_EQ(createPeerConnection(&rtcConfiguration, &pRtcPeerConnection), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS), STATUS_SUCCESS);
        EXPECT_EQ(addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE), STATUS_SUCCESS);

        rtcRtpTransceiverInit.direction = RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY;

        audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
        audioTrack.codec = RTC_CODEC_OPUS;
        STRCPY(audioTrack.streamId, "myKvsVideoStream");
        STRCPY(audioTrack.trackId, "myAudioTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &audioTrack, &rtcRtpTransceiverInit, &pAudioTransceiver), STATUS_SUCCESS);

        videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRCPY(videoTrack.streamId, "myKvsVideoStream");
        STRCPY(videoTrack.trackId, "myVideoTrack");
        EXPECT_EQ(addTransceiver(pRtcPeerConnection, &videoTrack, &rtcRtpTransceiverInit, &pVideoTransceiver), STATUS_SUCCESS);

        STRCPY(rtcSessionDescriptionInit.sdp, sdp);
        rtcSessionDescriptionInit.type = SDP_TYPE_OFFER;
        EXPECT_EQ(setRemoteDescription(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);
        EXPECT_EQ(createAnswer(pRtcPeerConnection, &rtcSessionDescriptionInit), STATUS_SUCCESS);

        std::string answerSdp(rtcSessionDescriptionInit.sdp);

        // Split the answer SDP into audio and video sections
        auto audioPos = answerSdp.find("m=audio");
        auto videoPos = answerSdp.find("m=video");
        ASSERT_NE(audioPos, std::string::npos);
        ASSERT_NE(videoPos, std::string::npos);

        std::string audioSection = answerSdp.substr(audioPos, videoPos - audioPos);
        std::string videoSection = answerSdp.substr(videoPos);

        // Both sections MUST contain TWCC extmap and transport-cc
        EXPECT_NE(audioSection.find(TWCC_EXT_URL), std::string::npos);
        EXPECT_NE(audioSection.find("transport-cc"), std::string::npos);
        EXPECT_NE(videoSection.find(TWCC_EXT_URL), std::string::npos);
        EXPECT_NE(videoSection.find("transport-cc"), std::string::npos);

        // Verify per-transceiver twccEnabled flags
        PKvsRtpTransceiver pKvsAudioTransceiver = (PKvsRtpTransceiver) pAudioTransceiver;
        PKvsRtpTransceiver pKvsVideoTransceiver = (PKvsRtpTransceiver) pVideoTransceiver;
        EXPECT_TRUE(pKvsAudioTransceiver->twccEnabled);
        EXPECT_TRUE(pKvsVideoTransceiver->twccEnabled);

        closePeerConnection(pRtcPeerConnection);
        freePeerConnection(&pRtcPeerConnection);
    });
}

// Parse invalid codec type
TEST_F(SdpApiTest, setRemoteDescription_MlineWithNoPayloadTypes)
{
    // m=audio line has no payload types after "UDP/TLS/RTP/SAVPF"; only 3 tokens before the codec list
    // It's missing payload type parameter at the end of the line
    CHAR offer[] = R"(v=0
o=- 123456 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=audio 9 UDP/TLS/RTP/SAVPF
c=IN IP4 0.0.0.0
a=mid:0
a=ice-ufrag:abcd
a=ice-pwd:abcdefghijklmnopqrstuvwx
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=setup:actpass
a=rtcp-mux
a=recvonly
)";

    assertLFAndCRLF(offer, ARRAY_SIZE(offer) - 1, [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        // createAnswer triggers findTransceiversByRemoteDescription which would crash on NULL codecs
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// The audio and video m-lines the tests below use, each with a codec the library supports
struct SdpTestMedia {
    const char* name;
    MEDIA_STREAM_TRACK_KIND kind;
    RTC_CODEC codec;
    const char* payloadType;
    const char* rtpmap;
};

static const SdpTestMedia SDP_TEST_MEDIA[] = {
    {"audio", MEDIA_STREAM_TRACK_KIND_AUDIO, RTC_CODEC_OPUS, "111", "opus/48000/2"},
    {"video", MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, "96", "VP8/90000"},
};

// Offer with one m-line of the given media. payloadTypes is the rest of the m-line after the protocol.
static std::string buildOfferWithPayloadTypes(const SdpTestMedia& media, const std::string& payloadTypes)
{
    std::string offer = R"(v=0
o=- 123456 2 IN IP4 127.0.0.1
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
)";
    offer += "m=" + std::string(media.name) + " 9 UDP/TLS/RTP/SAVPF " + payloadTypes;
    offer += R"(
a=ice-ufrag:abcd
a=ice-pwd:abcdefghijklmnopqrstuvwx
a=setup:actpass
)";
    return offer;
}

// Offer with mediaSectionCount VP8 video m-lines (VP8 is payload type 63, its RTX is 127). Each m-line has rtxMappingCount
// "a=fmtp:<rtx> apt=<pt>" lines. Payload types 0-63 are mapped to RTX payload types 64-127, so the first 64 mappings are distinct
// and the 64th maps VP8 to its RTX. Mappings after the 64th repeat from the start.
static std::string buildOfferWithRtxMappings(UINT32 mediaSectionCount, UINT32 rtxMappingCount)
{
    std::string offer = R"(v=0
o=- 123456 2 IN IP4 127.0.0.1
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
)";
    for (UINT32 mediaSection = 0; mediaSection < mediaSectionCount; mediaSection++) {
        offer += R"(m=video 9 UDP/TLS/RTP/SAVPF 63 127
a=ice-ufrag:abcd
a=ice-pwd:abcdefghijklmnopqrstuvwx
a=setup:actpass
a=mid:)" + std::to_string(mediaSection) +
            R"(
a=sendrecv
a=rtpmap:63 VP8/90000
a=rtpmap:127 rtx/90000
)";
        for (UINT32 i = 0; i < rtxMappingCount; i++) {
            UINT32 aptPayloadType = i % 64;
            offer += "a=fmtp:" + std::to_string(aptPayloadType + 64) + " apt=" + std::to_string(aptPayloadType) + "\n";
        }
    }
    return offer;
}

// Offer with one m-line of the given media that has the given mid.
static std::string buildOfferWithMid(const SdpTestMedia& media, const std::string& mid)
{
    std::string offer = R"(v=0
o=- 123456 2 IN IP4 127.0.0.1
s=-
t=0 0
)";
    offer += "m=" + std::string(media.name) + " 9 UDP/TLS/RTP/SAVPF " + media.payloadType + "\n";
    offer += "a=mid:" + mid + "\n";
    offer += R"(a=ice-ufrag:abcd
a=ice-pwd:abcdefghijklmnopqrstuvwx
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=setup:actpass
)";
    offer += "a=rtpmap:" + std::string(media.payloadType) + " " + media.rtpmap + "\n";
    return offer;
}

// Creates a peer connection with no transceivers and checks the status of setRemoteDescription with the offer.
static void expectSetRemoteDescriptionStatus(PCHAR sdp, STATUS expectedStatus)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcSessionDescriptionInit offerSdp{};

    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(expectedStatus, setRemoteDescription(pRtcPeerConnection, &offerSdp));

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// Creates a peer connection with one transceiver for the codec, sets the offer as the remote description, and checks the status of
// createAnswer. On success, the answer SDP is returned in pAnswer.
static void expectCreateAnswerStatus(PCHAR sdp, MEDIA_STREAM_TRACK_KIND kind, RTC_CODEC codec, STATUS expectedStatus, std::string* pAnswer = nullptr)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PRtcRtpTransceiver pTransceiver = nullptr;
    RtcMediaStreamTrack track{};
    RtcSessionDescriptionInit offerSdp{};
    RtcSessionDescriptionInit answerSdp{};

    track.kind = kind;
    track.codec = codec;
    STRCPY(track.streamId, "stream");
    STRCPY(track.trackId, "track");
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, codec));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &pTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    EXPECT_EQ(expectedStatus, createAnswer(pRtcPeerConnection, &answerSdp));
    if (pAnswer != nullptr) {
        *pAnswer = answerSdp.sdp;
    }

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// The first payload type takes up the rest of the m-line, which is far longer than the MAX_PAYLOAD_TYPE_LENGTH buffer it is copied into
TEST_F(SdpApiTest, setRemoteDescription_RejectsOversizedFirstPayloadType)
{
    for (const auto& media : SDP_TEST_MEDIA) {
        SCOPED_TRACE(media.name);
        std::string offer =
            buildOfferWithPayloadTypes(media, std::string(MAX_SDP_MEDIA_NAME_LENGTH - STRLEN(media.name) - STRLEN(" 9 UDP/TLS/RTP/SAVPF "), '1'));

        assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(),
                        [](PCHAR sdp) { expectSetRemoteDescriptionStatus(sdp, STATUS_SESSION_DESCRIPTION_PAYLOAD_TYPE_TOO_LONG); });
    }
}

// A first payload type of MAX_PAYLOAD_TYPE_LENGTH characters leaves no room for the null terminator
TEST_F(SdpApiTest, setRemoteDescription_RejectsFirstPayloadTypeOfBufferLength)
{
    for (const auto& media : SDP_TEST_MEDIA) {
        SCOPED_TRACE(media.name);
        std::string offer = buildOfferWithPayloadTypes(media, std::string(MAX_PAYLOAD_TYPE_LENGTH, '1') + " " + media.payloadType);

        assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(),
                        [](PCHAR sdp) { expectSetRemoteDescriptionStatus(sdp, STATUS_SESSION_DESCRIPTION_PAYLOAD_TYPE_TOO_LONG); });
    }
}

// The longest first payload type that fits is copied whole and answered on the inactive m-line.
// 111111111 is not a valid RTP payload type (RFC 3550 Section 5.1 allows 0-127), but the library does not check the range,
// and the fakeTransceiver tests answer payload types above 127 too. This test only checks the buffer boundary.
TEST_F(SdpApiTest, createAnswer_AcceptsLongestFirstPayloadType)
{
    std::string firstPayloadType(MAX_PAYLOAD_TYPE_LENGTH - 1, '1');

    for (const auto& media : SDP_TEST_MEDIA) {
        SCOPED_TRACE(media.name);
        std::string offer = buildOfferWithPayloadTypes(media, firstPayloadType + " " + media.payloadType);

        assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [&](PCHAR sdp) {
            RtcConfiguration configuration{};
            PRtcPeerConnection pRtcPeerConnection = nullptr;
            RtcSessionDescriptionInit offerSdp{};
            RtcSessionDescriptionInit answerSdp{};

            offerSdp.type = SDP_TYPE_OFFER;
            STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

            EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
            EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
            EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

            std::string answer(answerSdp.sdp);
            EXPECT_NE(std::string::npos,
                      answer.find("m=" + std::string(media.name) + " 9 UDP/TLS/RTP/SAVPF " + firstPayloadType + SDP_LINE_SEPARATOR))
                << answer;

            closePeerConnection(pRtcPeerConnection);
            EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
        });
    }
}

TEST_F(SdpApiTest, setRemoteDescription_RejectsExcessiveRtxMappings)
{
    std::string offer = buildOfferWithRtxMappings(1, MAX_SDP_FMTP_VALUES + 1);

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(),
                    [](PCHAR sdp) { expectSetRemoteDescriptionStatus(sdp, STATUS_SESSION_DESCRIPTION_RTX_MAPPING_MAX_EXCEEDED); });
}

// The limit is per media section, and the last mapping that fits (VP8 to its RTX) is negotiated
TEST_F(SdpApiTest, createAnswer_AcceptsMaximumRtxMappingsInEachMediaSection)
{
    std::string offer = buildOfferWithRtxMappings(2, MAX_SDP_FMTP_VALUES);

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        std::string answer;
        expectCreateAnswerStatus(sdp, MEDIA_STREAM_TRACK_KIND_VIDEO, RTC_CODEC_VP8, STATUS_SUCCESS, &answer);
        EXPECT_NE(std::string::npos, answer.find("m=video 9 UDP/TLS/RTP/SAVPF 63 127" SDP_LINE_SEPARATOR)) << answer;
        EXPECT_NE(std::string::npos, answer.find("a=fmtp:127 apt=63" SDP_LINE_SEPARATOR)) << answer;
    });
}

// A mid of MAX_SDP_ATTRIBUTE_VALUE_LENGTH characters leaves no room for the null terminator
TEST_F(SdpApiTest, createAnswer_RejectsMaximumLengthMid)
{
    for (const auto& media : SDP_TEST_MEDIA) {
        SCOPED_TRACE(media.name);
        std::string offer = buildOfferWithMid(media, std::string(MAX_SDP_ATTRIBUTE_VALUE_LENGTH, 'A'));

        assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(),
                        [&](PCHAR sdp) { expectCreateAnswerStatus(sdp, media.kind, media.codec, STATUS_SESSION_DESCRIPTION_MID_TOO_LONG); });
    }
}

// The SDP parser truncates a longer mid to MAX_SDP_ATTRIBUTE_VALUE_LENGTH characters. The answer must not echo the truncated mid.
TEST_F(SdpApiTest, createAnswer_RejectsTruncatedMid)
{
    for (const auto& media : SDP_TEST_MEDIA) {
        SCOPED_TRACE(media.name);
        std::string offer = buildOfferWithMid(media, std::string(MAX_SDP_ATTRIBUTE_VALUE_LENGTH + 1, 'A'));

        assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(),
                        [&](PCHAR sdp) { expectCreateAnswerStatus(sdp, media.kind, media.codec, STATUS_SESSION_DESCRIPTION_MID_TOO_LONG); });
    }
}

// The longest mid that fits is echoed whole in the answer
TEST_F(SdpApiTest, createAnswer_EchoesLongestMid)
{
    std::string mid(MAX_SDP_ATTRIBUTE_VALUE_LENGTH - 1, 'A');

    for (const auto& media : SDP_TEST_MEDIA) {
        SCOPED_TRACE(media.name);
        std::string offer = buildOfferWithMid(media, mid);

        assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [&](PCHAR sdp) {
            std::string answer;
            expectCreateAnswerStatus(sdp, media.kind, media.codec, STATUS_SUCCESS, &answer);
            EXPECT_NE(std::string::npos, answer.find("a=mid:" + mid + SDP_LINE_SEPARATOR)) << answer;
        });
    }
}

// Verify that setPayloadTypesFromOffer correctly parses RTX fmtp attributes
// and stores the RTX payload type for H265 when the offer uses a non-default PT
TEST_F(SdpApiTest, setPayloadTypesFromOffer_H265RtxParsedFromOffer)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0
m=video 9 UDP/TLS/RTP/SAVPF 51 52
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:51 H265/90000
a=fmtp:51 level-id=180;profile-id=2;tier-flag=0
a=rtcp-fb:51 nack
a=rtcp-fb:51 nack pli
a=rtpmap:52 rtx/90000
a=fmtp:52 apt=51
a=ssrc-group:FID 1234567890 9876543210
a=ssrc:1234567890 cname:testCname
a=ssrc:9876543210 cname:testCname
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track{};
        PRtcRtpTransceiver transceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track.codec = RTC_CODEC_H265;
        STRNCPY(track.streamId, "myVideoStream", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track.trackId, "myVideoTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H265));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &transceiver));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer(answerSdp.sdp);

        // The answer should use PT 51 from the offer, not the default 127
        EXPECT_NE(std::string::npos, answer.find("m=video 9 UDP/TLS/RTP/SAVPF 51 52"));
        EXPECT_NE(std::string::npos, answer.find("a=rtpmap:51 H265/90000"));
        EXPECT_NE(std::string::npos, answer.find("a=rtpmap:52 rtx/90000"));
        EXPECT_NE(std::string::npos, answer.find("a=fmtp:52 apt=51"));

        // Should NOT contain the default PT 127 for H265
        EXPECT_EQ(std::string::npos, answer.find("a=rtpmap:127 H265/90000"));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// End-to-end regression guard for the RTX-table key mismatch (media-codec RTC_CODEC_* vs RTX-codec
// RTC_RTX_CODEC_*). This drives the full negotiation (setPayloadTypesFromOffer populates the tables,
// setTransceiverPayloadTypes consumes them) and asserts the SENDER's runtime rtxPayloadType actually
// resolved to the negotiated RTX PT — i.e. rtxPayloadType != payloadType. If they were equal,
// resendPacketOnNack() would take the non-compliant plain-resend branch instead of sending RTX.
// Pre-fix this failed for H265 (looked up RTC_CODEC_H265=7 in a table keyed by RTC_RTX_CODEC_H265=3).
TEST_F(SdpApiTest, setTransceiverPayloadTypes_H265RtxResolvedEndToEnd)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0
m=video 9 UDP/TLS/RTP/SAVPF 51 52
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:51 H265/90000
a=fmtp:51 level-id=180;profile-id=2;tier-flag=0
a=rtcp-fb:51 nack
a=rtcp-fb:51 nack pli
a=rtpmap:52 rtx/90000
a=fmtp:52 apt=51
a=ssrc-group:FID 1234567890 9876543210
a=ssrc:1234567890 cname:testCname
a=ssrc:9876543210 cname:testCname
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track{};
        PRtcRtpTransceiver transceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track.codec = RTC_CODEC_H265;
        STRNCPY(track.streamId, "myVideoStream", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track.trackId, "myVideoTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H265));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &transceiver));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        // The negotiated sender payload types drive resendPacketOnNack(); reach into the transceiver and
        // confirm RTX actually resolved to a distinct PT (52 from the offer), not a fallback to the media PT.
        PKvsRtpTransceiver pKvsRtpTransceiver = (PKvsRtpTransceiver) transceiver;
        EXPECT_EQ(51, pKvsRtpTransceiver->sender.payloadType);
        EXPECT_EQ(52, pKvsRtpTransceiver->sender.rtxPayloadType);
        EXPECT_NE(pKvsRtpTransceiver->sender.payloadType, pKvsRtpTransceiver->sender.rtxPayloadType);

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// Verify RTX parsing works for H264 with non-default PTs in the offer
TEST_F(SdpApiTest, setPayloadTypesFromOffer_H264RtxParsedFromOffer)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0
m=video 9 UDP/TLS/RTP/SAVPF 102 103
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:102 H264/90000
a=fmtp:102 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
a=rtcp-fb:102 nack
a=rtcp-fb:102 nack pli
a=rtpmap:103 rtx/90000
a=fmtp:103 apt=102
a=ssrc-group:FID 1234567890 9876543210
a=ssrc:1234567890 cname:testCname
a=ssrc:9876543210 cname:testCname
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track{};
        PRtcRtpTransceiver transceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
        STRNCPY(track.streamId, "myVideoStream", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track.trackId, "myVideoTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &transceiver));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer(answerSdp.sdp);

        // The answer should use PT 102/103 from the offer
        EXPECT_NE(std::string::npos, answer.find("m=video 9 UDP/TLS/RTP/SAVPF 102 103"));
        EXPECT_NE(std::string::npos, answer.find("a=rtpmap:102 H264/90000"));
        EXPECT_NE(std::string::npos, answer.find("a=rtpmap:103 rtx/90000"));
        EXPECT_NE(std::string::npos, answer.find("a=fmtp:103 apt=102"));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// Verify that when the offer has no RTX for H265, the answer also omits RTX
TEST_F(SdpApiTest, setPayloadTypesFromOffer_H265NoRtxInOffer)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0
m=video 9 UDP/TLS/RTP/SAVPF 51
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:51 H265/90000
a=fmtp:51 level-id=180;profile-id=2;tier-flag=0
a=rtcp-fb:51 nack
a=rtcp-fb:51 nack pli
a=ssrc:1234567890 cname:testCname
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track{};
        PRtcRtpTransceiver transceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track.codec = RTC_CODEC_H265;
        STRNCPY(track.streamId, "myVideoStream", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track.trackId, "myVideoTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H265));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &transceiver));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer(answerSdp.sdp);

        // The answer should use PT 51 from the offer (not default 127)
        EXPECT_NE(std::string::npos, answer.find("m=video 9 UDP/TLS/RTP/SAVPF 51"));
        EXPECT_NE(std::string::npos, answer.find("a=rtpmap:51 H265/90000"));

        // No RTX should be present since the offer didn't include it
        EXPECT_EQ(std::string::npos, answer.find("rtx/90000"));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// Verify RTX works for VP8 with non-default PTs
TEST_F(SdpApiTest, setPayloadTypesFromOffer_VP8RtxParsedFromOffer)
{
    auto offer = std::string(R"(v=0
o=- 481034601 1588366671 IN IP4 0.0.0.0
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE 0
m=video 9 UDP/TLS/RTP/SAVPF 96 97
c=IN IP4 0.0.0.0
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:tEm4
a=ice-pwd:MHYra0wZc3cAECKFPlnoRpon
a=ice-options:trickle
a=fingerprint:sha-256 37:C4:5C:9C:C9:DA:56:22:47:1F:8C:93:E1:A1:51:A8:15:94:78:1D:89:26:69:44:65:6C:C3:83:96:10:32:43
a=setup:actpass
a=mid:0
a=sendrecv
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 VP8/90000
a=rtcp-fb:96 nack
a=rtcp-fb:96 nack pli
a=rtpmap:97 rtx/90000
a=fmtp:97 apt=96
a=ssrc-group:FID 1234567890 9876543210
a=ssrc:1234567890 cname:testCname
a=ssrc:9876543210 cname:testCname
)");

    assertLFAndCRLF((PCHAR) offer.c_str(), offer.size(), [](PCHAR sdp) {
        RtcConfiguration configuration{};
        PRtcPeerConnection pRtcPeerConnection = nullptr;
        RtcMediaStreamTrack track{};
        PRtcRtpTransceiver transceiver = nullptr;
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};

        SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

        track.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
        track.codec = RTC_CODEC_VP8;
        STRNCPY(track.streamId, "myVideoStream", MAX_MEDIA_STREAM_ID_LEN);
        STRNCPY(track.trackId, "myVideoTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, sdp, MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);

        EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
        EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_VP8));
        EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &track, nullptr, &transceiver));

        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::string answer(answerSdp.sdp);

        // The answer should include both the primary and RTX PTs from the offer
        EXPECT_NE(std::string::npos, answer.find("m=video 9 UDP/TLS/RTP/SAVPF 96 97"));
        EXPECT_NE(std::string::npos, answer.find("a=rtpmap:96 VP8/90000"));
        EXPECT_NE(std::string::npos, answer.find("a=rtpmap:97 rtx/90000"));
        EXPECT_NE(std::string::npos, answer.find("a=fmtp:97 apt=96"));

        closePeerConnection(pRtcPeerConnection);
        EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
    });
}

// ---------------------------------------------------------------------------
// Renegotiation answer-shape tests.
//
// These encode two failures seen live against browser (Chrome) offerers,
// which C-SDK-to-C-SDK tests can never produce (the SDK's own serializer
// always emits media m-lines before the datachannel, and both sides share
// the same list-order convention):
//  1. A re-offer carrying a NEW media m-line AFTER the datachannel m-line
//     (Chrome appends when addTrack() follows datachannel creation). The
//     answer must mirror the offer's m-line count and order exactly, or a
//     strict RFC 3264 peer rejects it with "the order of m-lines in answer
//     doesn't match order in offer".
//  2. Repeated direction-flip re-offers must keep the answer shape stable
//     (m-line count and mid order) round after round: the original
//     pAnswerTransceivers accumulation bug duplicated every m-line per
//     exchange.
// ---------------------------------------------------------------------------

// Parses an SDP blob and appends one "<kind>:<mid>:<direction>" entry per
// m-line, e.g. "audio:0:sendonly". Missing mid/direction become "?".
static void getMLineShape(PCHAR pSdp, std::vector<std::string>& shape)
{
    SessionDescription sessionDescription;
    MEMSET(&sessionDescription, 0x00, SIZEOF(SessionDescription));
    EXPECT_EQ(STATUS_SUCCESS, deserializeSessionDescription(&sessionDescription, pSdp));
    for (UINT32 i = 0; i < sessionDescription.mediaCount; i++) {
        std::string kind(sessionDescription.mediaDescriptions[i].mediaName);
        kind = kind.substr(0, kind.find(' '));
        std::string mid = "?", direction = "?";
        for (UINT32 j = 0; j < sessionDescription.mediaDescriptions[i].mediaAttributesCount; j++) {
            std::string name(sessionDescription.mediaDescriptions[i].sdpAttributes[j].attributeName);
            if (name == "mid") {
                mid = sessionDescription.mediaDescriptions[i].sdpAttributes[j].attributeValue;
            } else if (name == "sendrecv" || name == "sendonly" || name == "recvonly" || name == "inactive") {
                direction = name;
            }
        }
        shape.push_back(kind + ":" + mid + ":" + direction);
    }
}

static const char* REOFFER_TEST_SESSION_HEADER = R"(v=0
o=- 8330580876802930272 %u IN IP4 127.0.0.1
s=-
t=0 0
a=fingerprint:sha-256 87:E6:EC:59:93:76:9F:42:7D:15:17:F6:8F:C4:29:AB:EA:3F:28:B6:DF:F8:14:2F:96:62:2F:16:98:F5:76:E5
a=group:BUNDLE %s
a=msid-semantic: WMS myStream
)";

static std::string reofferMLineAudio(const char* direction)
{
    return std::string(R"(m=audio 9 UDP/TLS/RTP/SAVPF 111
c=IN IP4 127.0.0.1
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:V/Tk
a=ice-pwd:Kz4OIcMjZ4mEiMC0mKItiVUI
a=ice-options:trickle
a=setup:actpass
a=mid:0
a=)") + direction +
        R"(
a=rtcp-mux
a=rtpmap:111 opus/48000/2
a=fmtp:111 minptime=10;useinbandfec=1
)";
}

static std::string reofferMLineVideo(const char* mid, const char* direction, const char* msid)
{
    std::string s = std::string(R"(m=video 9 UDP/TLS/RTP/SAVPF 109
c=IN IP4 127.0.0.1
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:V/Tk
a=ice-pwd:Kz4OIcMjZ4mEiMC0mKItiVUI
a=ice-options:trickle
a=setup:actpass
a=mid:)") +
        mid + "\n";
    if (msid != NULL) {
        s += std::string("a=msid:myStream ") + msid + "\n";
    }
    s += std::string("a=") + direction + R"(
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:109 H264/90000
a=fmtp:109 level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f
)";
    return s;
}

static const char* REOFFER_MLINE_DATA = R"(m=application 9 UDP/DTLS/SCTP webrtc-datachannel
c=IN IP4 127.0.0.1
a=ice-ufrag:V/Tk
a=ice-pwd:Kz4OIcMjZ4mEiMC0mKItiVUI
a=ice-options:trickle
a=setup:actpass
a=mid:2
a=sctp-port:5000
)";

TEST_F(SdpApiTest, reOfferWithMediaAfterDataChannelAnswerMirrorsMLineOrder)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcMediaStreamTrack audioTrack{}, videoTrack{};
    PRtcRtpTransceiver audioTransceiver = nullptr, videoTransceiver = nullptr;
    RtcSessionDescriptionInit offerSdp{};
    RtcSessionDescriptionInit answerSdp{};
    CHAR sessionHeader[512];

    SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
    audioTrack.codec = RTC_CODEC_OPUS;
    STRNCPY(audioTrack.streamId, "myStream", MAX_MEDIA_STREAM_ID_LEN);
    STRNCPY(audioTrack.trackId, "audioTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);
    videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRNCPY(videoTrack.streamId, "myStream", MAX_MEDIA_STREAM_ID_LEN);
    STRNCPY(videoTrack.trackId, "videoTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &audioTrack, nullptr, &audioTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &videoTrack, nullptr, &videoTransceiver));

    // Initial browser-shaped offer: audio(0), video(1), application(2)
    SNPRINTF(sessionHeader, SIZEOF(sessionHeader), REOFFER_TEST_SESSION_HEADER, 2, "0 1 2");
    std::string offer = std::string(sessionHeader) + reofferMLineAudio("sendrecv") + reofferMLineVideo("1", "recvonly", NULL) + REOFFER_MLINE_DATA;
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, offer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

    std::vector<std::string> offerShape, answerShape;
    getMLineShape(offerSdp.sdp, offerShape);
    getMLineShape(answerSdp.sdp, answerShape);
    ASSERT_EQ(offerShape.size(), answerShape.size()) << "answer must mirror the offer's m-line count";

    // Re-offer: Chrome appends a NEW video m-line AFTER the datachannel
    // (addTrack on a connection that already has a datachannel).
    SNPRINTF(sessionHeader, SIZEOF(sessionHeader), REOFFER_TEST_SESSION_HEADER, 3, "0 1 2 3");
    std::string reoffer = std::string(sessionHeader) + reofferMLineAudio("sendrecv") + reofferMLineVideo("1", "recvonly", NULL) + REOFFER_MLINE_DATA +
        reofferMLineVideo("3", "sendonly", "browserCamTrack");
    MEMSET(&offerSdp, 0x00, SIZEOF(offerSdp));
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, reoffer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    MEMSET(&answerSdp, 0x00, SIZEOF(answerSdp));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

    offerShape.clear();
    answerShape.clear();
    getMLineShape(offerSdp.sdp, offerShape);
    getMLineShape(answerSdp.sdp, answerShape);

    ASSERT_EQ(offerShape.size(), answerShape.size()) << "answer must mirror the re-offer's m-line count";
    for (size_t i = 0; i < offerShape.size(); i++) {
        std::string offerKind = offerShape[i].substr(0, offerShape[i].find(':'));
        std::string offerMid = offerShape[i].substr(offerShape[i].find(':') + 1);
        offerMid = offerMid.substr(0, offerMid.find(':'));
        std::string answerKind = answerShape[i].substr(0, answerShape[i].find(':'));
        std::string answerMid = answerShape[i].substr(answerShape[i].find(':') + 1);
        answerMid = answerMid.substr(0, answerMid.find(':'));
        EXPECT_EQ(offerKind, answerKind) << "m-line " << i << " kind must match offer order (offer=" << offerShape[i] << " answer=" << answerShape[i]
                                         << ")";
        EXPECT_EQ(offerMid, answerMid) << "m-line " << i << " mid must match offer order (offer=" << offerShape[i] << " answer=" << answerShape[i]
                                       << ")";
        if (answerKind != "application") {
            EXPECT_NE("?", answerShape[i].substr(answerShape[i].rfind(':') + 1)) << "media m-line " << i << " must carry a direction attribute";
        }
    }

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(SdpApiTest, answerShapeStableAcrossRepeatedDirectionFlipReOffers)
{
    RtcConfiguration configuration{};
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcMediaStreamTrack audioTrack{}, videoTrack{};
    PRtcRtpTransceiver audioTransceiver = nullptr, videoTransceiver = nullptr;
    CHAR sessionHeader[512];

    SNPRINTF(configuration.iceServers[0].urls, MAX_ICE_CONFIG_URI_LEN, KINESIS_VIDEO_STUN_URL, TEST_DEFAULT_REGION, TEST_DEFAULT_STUN_URL_POSTFIX);

    audioTrack.kind = MEDIA_STREAM_TRACK_KIND_AUDIO;
    audioTrack.codec = RTC_CODEC_OPUS;
    STRNCPY(audioTrack.streamId, "myStream", MAX_MEDIA_STREAM_ID_LEN);
    STRNCPY(audioTrack.trackId, "audioTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);
    videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRNCPY(videoTrack.streamId, "myStream", MAX_MEDIA_STREAM_ID_LEN);
    STRNCPY(videoTrack.trackId, "videoTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_OPUS));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(pRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &audioTrack, nullptr, &audioTransceiver));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(pRtcPeerConnection, &videoTrack, nullptr, &videoTransceiver));

    // Alternate pause (inactive) / resume (recvonly) of audio across re-offers,
    // as a browser viewer's pause/resume buttons produce. Every answer must
    // keep exactly the offered m-line set — no accumulation, no reordering —
    // and mirror the flipped direction.
    for (int round = 0; round < 6; round++) {
        BOOL paused = (round % 2 == 1);
        RtcSessionDescriptionInit offerSdp{};
        RtcSessionDescriptionInit answerSdp{};
        SNPRINTF(sessionHeader, SIZEOF(sessionHeader), REOFFER_TEST_SESSION_HEADER, 2 + round, "0 1");
        std::string offer =
            std::string(sessionHeader) + reofferMLineAudio(paused ? "inactive" : "recvonly") + reofferMLineVideo("1", "recvonly", NULL);
        offerSdp.type = SDP_TYPE_OFFER;
        STRNCPY(offerSdp.sdp, offer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
        EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
        EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

        std::vector<std::string> answerShape;
        getMLineShape(answerSdp.sdp, answerShape);
        ASSERT_EQ(2u, answerShape.size()) << "round " << round << ": answer must have exactly the 2 offered m-lines";
        EXPECT_EQ(0u, answerShape[0].find("audio:0:")) << "round " << round << ": first m-line must stay audio mid 0 (got " << answerShape[0] << ")";
        EXPECT_EQ(0u, answerShape[1].find("video:1:")) << "round " << round << ": second m-line must stay video mid 1 (got " << answerShape[1] << ")";
        EXPECT_EQ(std::string(paused ? "inactive" : "sendonly"), answerShape[0].substr(answerShape[0].rfind(':') + 1))
            << "round " << round << ": audio answer direction must mirror the flip";
    }

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

TEST_F(SdpApiTest, populateSingleMediaSection_ProcessUnknownCodecDoesntCorruptAdjacentValues)
{
    // Offer: contains unknown codec
    CHAR remoteSessionDescription[] = R"(v=0
o=- 7732334361409071710 2 IN IP4 127.0.0.1
s=-
t=0 0
a=group:BUNDLE 0
a=msid-semantic: WMS
m=video 16485 UDP/TLS/RTP/SAVPF 96
c=IN IP4 205.251.233.176
a=rtcp:9 IN IP4 0.0.0.0
a=ice-ufrag:9YRc
a=ice-pwd:/ELMEiczRSsx2OEi2ynq+TbZ
a=ice-options:trickle
a=fingerprint:sha-256 51:04:F9:20:45:5C:9D:85:AF:D7:AF:FB:2B:F8:DB:24:66:7B:6A:E3:E3:EF:EC:72:93:6E:01:B8:C9:53:A6:31
a=setup:actpass
a=mid:1
a=recvonly
a=rtcp-mux
a=rtcp-rsize
a=rtpmap:96 H266/90000
)";

    PRtcPeerConnection pRtcPeerConnection = NULL;
    RtcConfiguration configuration;
    RtcSessionDescriptionInit sessionDescriptionInit;

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, &pRtcPeerConnection));

    STRCPY(sessionDescriptionInit.sdp, remoteSessionDescription);
    sessionDescriptionInit.type = SDP_TYPE_OFFER;

    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &sessionDescriptionInit));

    RtcSessionDescriptionInit answerSessionDescriptionInit;
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSessionDescriptionInit));

    // When constructing an answer for unsupported codec, it will contain an ssrc with id/name "fake"
    // Verify the answer SDP has correct payload type (96, not 0xffffffff/4294967295)
    // When unknown codecs are processed, the payload type (adjacent) should not get corrupted
    EXPECT_TRUE(STRSTR(answerSessionDescriptionInit.sdp, "rtpmap:96") != NULL);
    EXPECT_TRUE(STRSTR(answerSessionDescriptionInit.sdp, "fake") != NULL);

    // Ensure we don't have any corrupted values in the answer
    EXPECT_TRUE(STRSTR(answerSessionDescriptionInit.sdp, "4294967295") == NULL);
    EXPECT_TRUE(STRSTR(answerSessionDescriptionInit.sdp, "ff") == NULL);

    // Check that we actually processed the value
    EXPECT_TRUE(STRSTR(answerSessionDescriptionInit.sdp, "H266") != NULL);

    closePeerConnection(pRtcPeerConnection);
    freePeerConnection(&pRtcPeerConnection);
}

// The state a build without ENABLE_DATA_CHANNEL is in after setRemoteDescription: no SCTP for an offered data channel
static void disableDataChannels(PRtcPeerConnection pRtcPeerConnection)
{
    ATOMIC_STORE_BOOL(&((PKvsPeerConnection) pRtcPeerConnection)->sctpIsEnabled, FALSE);
}

// The value of the answer's "a=group:BUNDLE" line, without the "BUNDLE" key
static std::string getBundleMids(const char* sdp)
{
    std::string s(sdp);
    size_t start = s.find("a=group:BUNDLE");
    if (start == std::string::npos) {
        return "<none>";
    }
    start += STRLEN("a=group:BUNDLE");
    return s.substr(start, s.find_first_of("\r\n", start) - start);
}

static std::string offeredDataChannel(const char* mid)
{
    std::string s(REOFFER_MLINE_DATA);
    s.replace(s.find("a=mid:2"), STRLEN("a=mid:2"), std::string("a=mid:") + mid);
    return s;
}

static VOID collectIceCandidate(UINT64 customData, PCHAR candidateJson)
{
    if (candidateJson != NULL) {
        ((std::vector<std::string>*) customData)->push_back(candidateJson);
    }
}

static void createVideoPeerConnection(PRtcPeerConnection* ppRtcPeerConnection)
{
    RtcConfiguration configuration{};
    RtcMediaStreamTrack videoTrack{};
    PRtcRtpTransceiver videoTransceiver = nullptr;

    videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
    videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
    STRNCPY(videoTrack.streamId, "myStream", MAX_MEDIA_STREAM_ID_LEN);
    STRNCPY(videoTrack.trackId, "videoTrack", MAX_MEDIA_STREAM_TRACK_ID_LEN);

    EXPECT_EQ(STATUS_SUCCESS, createPeerConnection(&configuration, ppRtcPeerConnection));
    EXPECT_EQ(STATUS_SUCCESS, addSupportedCodec(*ppRtcPeerConnection, RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE));
    EXPECT_EQ(STATUS_SUCCESS, addTransceiver(*ppRtcPeerConnection, &videoTrack, nullptr, &videoTransceiver));
}

// Without data channels, the offered data channel is answered in place with port 0 and its mid, and left out of BUNDLE
TEST_F(SdpApiTest, createAnswer_RejectsOfferedDataChannelWithoutDataChannels)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcSessionDescriptionInit offerSdp{};
    RtcSessionDescriptionInit answerSdp{};
    CHAR sessionHeader[512];
    std::vector<std::string> answerShape;

    createVideoPeerConnection(&pRtcPeerConnection);

    SNPRINTF(sessionHeader, SIZEOF(sessionHeader), REOFFER_TEST_SESSION_HEADER, 2, "0 1");
    std::string offer = std::string(sessionHeader) + reofferMLineVideo("0", "recvonly", NULL) + offeredDataChannel("1");
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, offer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    disableDataChannels(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

    getMLineShape(answerSdp.sdp, answerShape);
    ASSERT_EQ(2, answerShape.size());
    EXPECT_EQ("video:0", answerShape[0].substr(0, answerShape[0].rfind(':')));
    EXPECT_EQ("application:1", answerShape[1].substr(0, answerShape[1].rfind(':')));
    EXPECT_TRUE(STRSTR(answerSdp.sdp, "m=application 0 UDP/DTLS/SCTP webrtc-datachannel") != NULL) << answerSdp.sdp;
    EXPECT_TRUE(STRSTR(answerSdp.sdp, "a=sctp-port") == NULL) << answerSdp.sdp;
    EXPECT_EQ(" 0", getBundleMids(answerSdp.sdp));

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// With the data channel first in the offer, its rejected mid is not the one trickled candidates carry
TEST_F(SdpApiTest, createAnswer_DataChannelFirstWithoutDataChannelsMovesCandidateMid)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    PKvsPeerConnection pKvsPeerConnection;
    RtcSessionDescriptionInit offerSdp{};
    RtcSessionDescriptionInit answerSdp{};
    CHAR sessionHeader[512];
    CHAR candidate[] = "1 1 udp 2130706431 127.0.0.1 5000 typ host";
    std::vector<std::string> candidates;

    createVideoPeerConnection(&pRtcPeerConnection);
    pKvsPeerConnection = (PKvsPeerConnection) pRtcPeerConnection;
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(pRtcPeerConnection, (UINT64) &candidates, collectIceCandidate));

    SNPRINTF(sessionHeader, SIZEOF(sessionHeader), REOFFER_TEST_SESSION_HEADER, 2, "data video");
    std::string offer = std::string(sessionHeader) + offeredDataChannel("data") + reofferMLineVideo("video", "recvonly", NULL);
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, offer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
#ifndef ENABLE_DATA_CHANNEL
    // Candidates gathered before createAnswer carry the video m-line too
    pKvsPeerConnection->pIceAgent->iceAgentCallbacks.newLocalCandidateFn(pKvsPeerConnection->pIceAgent->iceAgentCallbacks.customData, candidate);
    ASSERT_EQ(1, candidates.size());
    EXPECT_NE(std::string::npos, candidates[0].find("\"sdpMid\":\"video\",\"sdpMLineIndex\":1")) << candidates[0];
    candidates.clear();
#endif
    disableDataChannels(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

    EXPECT_TRUE(STRSTR(answerSdp.sdp, "m=application 0 UDP/DTLS/SCTP webrtc-datachannel") != NULL) << answerSdp.sdp;
    EXPECT_TRUE(STRSTR(answerSdp.sdp, "a=mid:data") != NULL) << answerSdp.sdp;
    EXPECT_EQ(" video", getBundleMids(answerSdp.sdp));

    pKvsPeerConnection->pIceAgent->iceAgentCallbacks.newLocalCandidateFn(pKvsPeerConnection->pIceAgent->iceAgentCallbacks.customData, candidate);
    ASSERT_EQ(1, candidates.size());
    EXPECT_NE(std::string::npos, candidates[0].find("\"sdpMid\":\"video\",\"sdpMLineIndex\":1")) << candidates[0];

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

// An offer with nothing to accept has no answer: a BUNDLE group cannot be empty
TEST_F(SdpApiTest, createAnswer_FailsForDataChannelOnlyOfferWithoutDataChannels)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcSessionDescriptionInit offerSdp{};
    RtcSessionDescriptionInit answerSdp{};
    CHAR sessionHeader[512];

    createVideoPeerConnection(&pRtcPeerConnection);

    SNPRINTF(sessionHeader, SIZEOF(sessionHeader), REOFFER_TEST_SESSION_HEADER, 2, "0");
    std::string offer = std::string(sessionHeader) + offeredDataChannel("0");
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, offer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    disableDataChannels(pRtcPeerConnection);
    EXPECT_EQ(STATUS_INVALID_OPERATION, createAnswer(pRtcPeerConnection, &answerSdp));

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}

#ifdef ENABLE_DATA_CHANNEL
// With data channels, the answer's BUNDLE group lists every offered mid, the data channel's too
TEST_F(SdpApiTest, createAnswer_BundlesOfferedDataChannel)
{
    PRtcPeerConnection pRtcPeerConnection = nullptr;
    RtcSessionDescriptionInit offerSdp{};
    RtcSessionDescriptionInit answerSdp{};
    CHAR sessionHeader[512];

    createVideoPeerConnection(&pRtcPeerConnection);

    SNPRINTF(sessionHeader, SIZEOF(sessionHeader), REOFFER_TEST_SESSION_HEADER, 2, "0 1");
    std::string offer = std::string(sessionHeader) + reofferMLineVideo("0", "recvonly", NULL) + offeredDataChannel("1");
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, offer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(pRtcPeerConnection, &offerSdp));
    EXPECT_EQ(STATUS_SUCCESS, createAnswer(pRtcPeerConnection, &answerSdp));

    EXPECT_TRUE(STRSTR(answerSdp.sdp, "m=application 9 UDP/DTLS/SCTP webrtc-datachannel") != NULL) << answerSdp.sdp;
    EXPECT_EQ(" 0 1", getBundleMids(answerSdp.sdp));

    closePeerConnection(pRtcPeerConnection);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&pRtcPeerConnection));
}
#endif

// Answers when gathering is done, from onIceCandidate, as samples/common/Common.c does for a peer that does not trickle
struct AnswerFromCandidateCallback {
    PRtcPeerConnection pc = nullptr;
    std::atomic<INT32> step{0};
    std::atomic<UINT32> status{STATUS_INTERNAL_ERROR};
    RtcSessionDescriptionInit answer{};
};

static VOID createAnswerWhenGatheringDone(UINT64 customData, PCHAR candidateJson)
{
    AnswerFromCandidateCallback* pCtx = (AnswerFromCandidateCallback*) customData;

    if (candidateJson == NULL && pCtx->step.load() == 0) {
        pCtx->step = 1;
        pCtx->status = createAnswer(pCtx->pc, &pCtx->answer);
        pCtx->step = 2;
    }
}

// onIceCandidate runs with peerConnectionObjLock held, so createAnswer() called from it must not take that lock
TEST_F(SdpApiTest, createAnswer_FromOnIceCandidateWhenGatheringDone)
{
    AnswerFromCandidateCallback ctx;
    PKvsPeerConnection pKvsPeerConnection;
    RtcSessionDescriptionInit offerSdp{};
    CHAR sessionHeader[512];
    UINT32 waited;

    createVideoPeerConnection(&ctx.pc);
    pKvsPeerConnection = (PKvsPeerConnection) ctx.pc;
    EXPECT_EQ(STATUS_SUCCESS, peerConnectionOnIceCandidate(ctx.pc, (UINT64) &ctx, createAnswerWhenGatheringDone));

    SNPRINTF(sessionHeader, SIZEOF(sessionHeader), REOFFER_TEST_SESSION_HEADER, 2, "0");
    std::string offer = std::string(sessionHeader) + reofferMLineVideo("0", "recvonly", NULL);
    offerSdp.type = SDP_TYPE_OFFER;
    STRNCPY(offerSdp.sdp, offer.c_str(), MAX_SESSION_DESCRIPTION_INIT_SDP_LEN);
    EXPECT_EQ(STATUS_SUCCESS, setRemoteDescription(ctx.pc, &offerSdp));

    // The ICE agent reports the end of gathering with a NULL candidate, on its own thread
    std::thread iceThread([pKvsPeerConnection]() {
        pKvsPeerConnection->pIceAgent->iceAgentCallbacks.newLocalCandidateFn(pKvsPeerConnection->pIceAgent->iceAgentCallbacks.customData, NULL);
    });
    for (waited = 0; ctx.step.load() != 2 && waited < 10000; waited += 10) {
        THREAD_SLEEP(10 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    if (ctx.step.load() != 2) {
        // The callback's thread holds the lock, so nothing can be freed. Stop the whole run instead of hanging it.
        printf("createAnswer() called from onIceCandidate(NULL) did not return in 10 s\n");
        fflush(stdout);
        std::_Exit(1);
    }
    iceThread.join();

    EXPECT_EQ(STATUS_SUCCESS, ctx.status.load());
    EXPECT_TRUE(STRSTR(ctx.answer.sdp, "m=video") != NULL) << ctx.answer.sdp;

    closePeerConnection(ctx.pc);
    EXPECT_EQ(STATUS_SUCCESS, freePeerConnection(&ctx.pc));
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
