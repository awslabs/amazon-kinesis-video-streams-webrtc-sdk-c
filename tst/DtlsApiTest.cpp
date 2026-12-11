#include "WebRTCClientTestFixture.h"

#ifdef KVS_USE_AWS_LC_FIPS
#include <openssl/service_indicator.h>
#endif

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class DtlsApiTest : public WebRtcClientTestBase {};

#ifdef KVS_USE_OPENSSL
TEST_F(DtlsApiTest, createCertificateAndKey_Returns_Success)
{
    X509* pCert = NULL;
    EVP_PKEY* pKey = NULL;

    EXPECT_EQ(createCertificateAndKey(GENERATED_CERTIFICATE_BITS, FALSE, &pCert, &pKey), STATUS_SUCCESS);
    EXPECT_NE(pCert, nullptr);
    EXPECT_NE(pKey, nullptr);

    EXPECT_EQ(freeCertificateAndKey(&pCert, &pKey), STATUS_SUCCESS);
    EXPECT_EQ(pCert, nullptr);
    EXPECT_EQ(pKey, nullptr);
}

// FIPS does not approve SHA-1 signatures, so the self-signed certificate is signed with SHA-256.
TEST_F(DtlsApiTest, createCertificateAndKey_Signs_With_Sha256)
{
    X509* pCert = NULL;
    EVP_PKEY* pKey = NULL;

    ASSERT_EQ(STATUS_SUCCESS, createCertificateAndKey(GENERATED_CERTIFICATE_BITS, FALSE, &pCert, &pKey));
    EXPECT_EQ(NID_ecdsa_with_SHA256, X509_get_signature_nid(pCert));
    EXPECT_EQ(1, X509_verify(pCert, pKey));
    EXPECT_EQ(STATUS_SUCCESS, freeCertificateAndKey(&pCert, &pKey));

    ASSERT_EQ(STATUS_SUCCESS, createCertificateAndKey(GENERATED_CERTIFICATE_BITS, TRUE, &pCert, &pKey));
    EXPECT_EQ(NID_sha256WithRSAEncryption, X509_get_signature_nid(pCert));
    EXPECT_EQ(1, X509_verify(pCert, pKey));
    EXPECT_EQ(STATUS_SUCCESS, freeCertificateAndKey(&pCert, &pKey));
}

#ifdef KVS_USE_AWS_LC_FIPS
// AWS-LC counts the FIPS-approved operations on the calling thread. The counter is read directly
// because CALL_SERVICE_AND_CHECK_APPROVED reports every call as approved unless AWSLC_FIPS is
// defined, and the SDK build does not define it.
static BOOL generatesApprovedKey(BOOL generateRSACertificate)
{
    EVP_PKEY* pKey = NULL;
    uint64_t before = FIPS_service_indicator_before_call();
    STATUS status = awsLcGenerateCertificateKey(GENERATED_CERTIFICATE_BITS, generateRSACertificate, &pKey);
    uint64_t after = FIPS_service_indicator_after_call();

    EVP_PKEY_free(pKey);
    return status == STATUS_SUCCESS && after != before;
}

// EC_KEY_generate_key leaves the counter unchanged. RSA_generate_key_ex moves it through its internal
// RAND_bytes calls, so the next test covers RSA.
TEST_F(DtlsApiTest, awsLcGenerateCertificateKey_Is_Fips_Approved)
{
    EXPECT_TRUE(generatesApprovedKey(FALSE)); // ECDSA P-256
    EXPECT_TRUE(generatesApprovedKey(TRUE));  // RSA
}

// RSA_generate_key_fips rejects RSA keys under 2048 bits. RSA_generate_key_ex does not. This shows
// createCertificateAndKey uses the FIPS key generation.
TEST_F(DtlsApiTest, createCertificateAndKey_Fips_Rejects_Small_Rsa_Key)
{
    X509* pCert = NULL;
    EVP_PKEY* pKey = NULL;

    EXPECT_EQ(STATUS_CERTIFICATE_GENERATION_FAILED, createCertificateAndKey(1024, TRUE, &pCert, &pKey));
    EXPECT_EQ(nullptr, pCert);
    EXPECT_EQ(nullptr, pKey);
    freeCertificateAndKey(&pCert, &pKey);
}
#endif

TEST_F(DtlsApiTest, dtlsSessionIsInitFinished_Null_Check)
{
    PDtlsSession pClient = NULL;
    BOOL isDtlsConnected = FALSE;
    DtlsSessionCallbacks callbacks;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_NULL_ARG, dtlsSessionIsInitFinished(pClient, &isDtlsConnected));
    EXPECT_EQ(FALSE, isDtlsConnected);
    EXPECT_EQ(STATUS_SUCCESS, createDtlsSession(&callbacks, timerQueueHandle, 0, FALSE, NULL, &pClient));
    EXPECT_EQ(STATUS_NULL_ARG, dtlsSessionIsInitFinished(pClient, NULL));
    freeDtlsSession(&pClient);
    EXPECT_EQ(NULL, pClient);
    timerQueueFree(&timerQueueHandle);
}

TEST_F(DtlsApiTest, dtlsSessionCreated_RefCount)
{
    DtlsSessionCallbacks callbacks;
    PDtlsSession pClient = NULL;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, createDtlsSession(&callbacks, timerQueueHandle, 0, FALSE, NULL, &pClient));
    EXPECT_EQ(0, pClient->objRefCount);
    freeDtlsSession(&pClient);
    EXPECT_EQ(NULL, pClient);
    timerQueueFree(&timerQueueHandle);
}

TEST_F(DtlsApiTest, dtlsProcessPacket_Api_Check)
{
    DtlsSessionCallbacks callbacks;
    PDtlsSession pClient = NULL;
    INT32 length;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;
    EXPECT_EQ(STATUS_NULL_ARG, dtlsSessionProcessPacket(pClient, NULL, &length));
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_SUCCESS, createDtlsSession(&callbacks, timerQueueHandle, 0, FALSE, NULL, &pClient));
    EXPECT_EQ(STATUS_NULL_ARG, dtlsSessionProcessPacket(pClient, NULL, NULL));
    EXPECT_EQ(STATUS_SSL_PACKET_BEFORE_DTLS_READY, dtlsSessionProcessPacket(pClient, NULL, &length));
    freeDtlsSession(&pClient);
    timerQueueFree(&timerQueueHandle);
}

#elif KVS_USE_MBEDTLS
TEST_F(DtlsApiTest, createCertificateAndKey_Returns_Success)
{
    mbedtls_x509_crt cert;
    mbedtls_pk_context key;

    EXPECT_EQ(createCertificateAndKey(GENERATED_CERTIFICATE_BITS, FALSE, &cert, &key), STATUS_SUCCESS);
    EXPECT_NE(cert.raw.p, nullptr);
    EXPECT_NE(cert.raw.len, 0);
#if MBEDTLS_BEFORE_V3
    EXPECT_NE(key.pk_ctx, nullptr);
    EXPECT_NE(key.pk_info, nullptr);
#elif MBEDTLS_VERSION_MAJOR < 4
    EXPECT_NE(key.MBEDTLS_PRIVATE(pk_ctx), nullptr);
    EXPECT_NE(key.MBEDTLS_PRIVATE(pk_info), nullptr);
#endif
    /* mbedTLS 4 makes mbedtls_pk_context fully opaque (PSA-backed); the
     * cert.raw.p / cert.raw.len checks above already validate cert gen. */

    EXPECT_EQ(freeCertificateAndKey(&cert, &key), STATUS_SUCCESS);
    EXPECT_EQ(cert.raw.p, nullptr);
    EXPECT_EQ(cert.raw.len, 0);
#if MBEDTLS_BEFORE_V3
    EXPECT_EQ(key.pk_ctx, nullptr);
    EXPECT_EQ(key.pk_info, nullptr);
#elif MBEDTLS_VERSION_MAJOR < 4
    EXPECT_EQ(key.MBEDTLS_PRIVATE(pk_ctx), nullptr);
    EXPECT_EQ(key.MBEDTLS_PRIVATE(pk_info), nullptr);
#endif
}
#endif

// A session that fails to create returns the error and no session, instead of waiting on its own reference
TEST_F(DtlsApiTest, createDtlsSessionWithOptions_FailureFreesSession)
{
    DtlsSessionCallbacks callbacks;
    DtlsSessionOptions options;
    PDtlsSession pSession = NULL;
    TIMER_QUEUE_HANDLE timerQueueHandle = INVALID_TIMER_QUEUE_HANDLE_VALUE;

    MEMSET(&callbacks, 0x00, SIZEOF(callbacks));
    MEMSET(&options, 0x00, SIZEOF(options));
    // Strict server validation without an expected hostname fails after the session is allocated
    options.validationMode = DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER;
    options.pExpectedServerHostname = (PCHAR) "";
    EXPECT_EQ(STATUS_SUCCESS, timerQueueCreate(&timerQueueHandle));
    EXPECT_EQ(STATUS_INVALID_ARG, createDtlsSessionWithOptions(&callbacks, timerQueueHandle, 0, FALSE, NULL, &options, &pSession));
    EXPECT_TRUE(pSession == NULL);
    timerQueueFree(&timerQueueHandle);
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
