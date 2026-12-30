#include "WebRTCClientTestFixture.h"

#ifdef KVS_USE_OPENSSL
#include <openssl/err.h>
#include <openssl/x509.h>

#define TLS_TEST_PACKET_LEN 1200

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

// Connects a TlsSession to an OpenSSL server in memory. The link accepts linkCapacity bytes, then sends fail.
class TlsPartialWriteTest : public WebRtcClientTestBase {
  public:
    static STATUS sendToLink(UINT64 customData, PBYTE pData, UINT32 dataLen, PUINT32 pBytesSent)
    {
        auto pTest = (TlsPartialWriteTest*) customData;
        UINT32 accepted = MIN(dataLen, pTest->linkCapacity);
        if (accepted > 0) {
            BIO_write(SSL_get_rbio(pTest->pServer), pData, (INT32) accepted);
            pTest->linkCapacity -= accepted;
        }
        if (pBytesSent != NULL) {
            *pBytesSent = accepted;
        }
        return accepted == dataLen ? STATUS_SUCCESS : STATUS_SEND_DATA_FAILED;
    }

    void SetUp() override
    {
        WebRtcClientTestBase::SetUp();

        EVP_PKEY* pKey = NULL;
        X509* pCert = NULL;
        ASSERT_EQ(STATUS_SUCCESS, createCertificateAndKey(GENERATED_CERTIFICATE_BITS, FALSE, &pCert, &pKey));
        pServerCtx = SSL_CTX_new(TLS_method());
        ASSERT_EQ(1, SSL_CTX_use_certificate(pServerCtx, pCert));
        ASSERT_EQ(1, SSL_CTX_use_PrivateKey(pServerCtx, pKey));
        X509_free(pCert);
        EVP_PKEY_free(pKey);
    }

    void TearDown() override
    {
        freeTlsSession(&pClient);
        SSL_free(pServer);
        SSL_CTX_free(pServerCtx);
        WebRtcClientTestBase::TearDown();
    }

    void connect(INT32 tlsVersion)
    {
        TlsSessionCallbacks callbacks;
        MEMSET(&callbacks, 0x00, SIZEOF(callbacks));
        callbacks.outBoundPacketFnCustomData = (UINT64) this;
        callbacks.outboundPacketFn = sendToLink;

        ASSERT_EQ(1, SSL_CTX_set_max_proto_version(pServerCtx, tlsVersion));
        pServer = SSL_new(pServerCtx);
        SSL_set_bio(pServer, BIO_new(BIO_s_mem()), BIO_new(BIO_s_mem()));
        SSL_set_accept_state(pServer);

        ASSERT_EQ(STATUS_SUCCESS, createTlsSession(&callbacks, &pClient));
        ASSERT_EQ(STATUS_SUCCESS, tlsSessionStart(pClient, FALSE));
        for (UINT32 i = 0; i < 10 && !SSL_is_init_finished(pClient->pSsl); i++) {
            BYTE buffer[16384];
            INT32 readLen;
            UINT32 len;
            SSL_do_handshake(pServer);
            readLen = BIO_read(SSL_get_wbio(pServer), buffer, SIZEOF(buffer));
            ASSERT_GT(readLen, 0);
            len = (UINT32) readLen;
            ASSERT_EQ(STATUS_SUCCESS, tlsSessionProcessPacket(pClient, buffer, SIZEOF(buffer), &len));
            if (!SSL_is_init_finished(pClient->pSsl)) {
                ASSERT_EQ(STATUS_SUCCESS, tlsSessionPutApplicationData(pClient, NULL, 0));
            }
        }
        ASSERT_TRUE(SSL_is_init_finished(pClient->pSsl));
        ASSERT_EQ(tlsVersion, SSL_version(pClient->pSsl));
    }

    STATUS sendPacket(BYTE id)
    {
        std::vector<BYTE> packet(TLS_TEST_PACKET_LEN, id);
        return tlsSessionPutApplicationData(pClient, packet.data(), TLS_TEST_PACKET_LEN);
    }

    std::vector<BYTE> receivePackets()
    {
        std::vector<BYTE> ids;
        BYTE packet[TLS_TEST_PACKET_LEN];
        INT32 len;
        ERR_clear_error();
        while ((len = SSL_read(pServer, packet, SIZEOF(packet))) > 0) {
            EXPECT_EQ(TLS_TEST_PACKET_LEN, (UINT32) len);
            EXPECT_EQ(packet[0], packet[len - 1]);
            ids.push_back(packet[0]);
        }
        EXPECT_EQ(SSL_ERROR_WANT_READ, SSL_get_error(pServer, len)) << ERR_error_string(ERR_peek_error(), NULL);
        return ids;
    }

    void sendAcrossStall(INT32 tlsVersion, UINT32 acceptedBeforeStall)
    {
        ASSERT_NO_FATAL_FAILURE(connect(tlsVersion));
        EXPECT_EQ(STATUS_SUCCESS, sendPacket(1));

        linkCapacity = acceptedBeforeStall;
        EXPECT_EQ(STATUS_SEND_DATA_FAILED, sendPacket(2));
        EXPECT_EQ(STATUS_SEND_DATA_FAILED, sendPacket(3));
        EXPECT_EQ(STATUS_SEND_DATA_FAILED, sendPacket(4));

        linkCapacity = MAX_UINT32;
        EXPECT_EQ(STATUS_SUCCESS, sendPacket(5));

        // 2 was already encrypted and must arrive. 3 and 4 were dropped before they were encrypted.
        EXPECT_EQ(std::vector<BYTE>({1, 2, 5}), receivePackets());
    }

    UINT32 linkCapacity = MAX_UINT32;
    SSL_CTX* pServerCtx = NULL;
    SSL* pServer = NULL;
    PTlsSession pClient = NULL;
};

TEST_F(TlsPartialWriteTest, connectionSurvivesStallBeforeRecord)
{
    sendAcrossStall(TLS1_3_VERSION, 0);
}

TEST_F(TlsPartialWriteTest, connectionSurvivesStallInsideRecord)
{
    sendAcrossStall(TLS1_3_VERSION, 1100);
}

TEST_F(TlsPartialWriteTest, connectionSurvivesStallInsideRecordTls12)
{
    sendAcrossStall(TLS1_2_VERSION, 1100);
}

TEST_F(TlsPartialWriteTest, backlogDrainsAcrossSeveralPartialSends)
{
    ASSERT_NO_FATAL_FAILURE(connect(TLS1_3_VERSION));
    EXPECT_EQ(STATUS_SUCCESS, sendPacket(1));

    linkCapacity = 0;
    EXPECT_EQ(STATUS_SEND_DATA_FAILED, sendPacket(2));
    for (UINT32 i = 0; i < 4; i++) {
        linkCapacity = 300;
        EXPECT_EQ(STATUS_SEND_DATA_FAILED, sendPacket(3));
    }

    linkCapacity = MAX_UINT32;
    EXPECT_EQ(STATUS_SUCCESS, sendPacket(4));
    EXPECT_EQ(std::vector<BYTE>({1, 2, 4}), receivePackets());
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com

#endif
