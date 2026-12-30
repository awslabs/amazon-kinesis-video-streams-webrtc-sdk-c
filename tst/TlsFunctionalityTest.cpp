#include "WebRTCClientTestFixture.h"

#ifdef KVS_USE_MBEDTLS
#include <mbedtls/threading.h>
#endif

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

class TlsFunctionalityTest : public WebRtcClientTestBase {};

#if defined(KVS_USE_MBEDTLS) && MBEDTLS_VERSION_MAJOR == 3 && MBEDTLS_VERSION_NUMBER >= 0x03060000

#if defined(MBEDTLS_THREADING_C) && defined(MBEDTLS_PSA_CRYPTO_C)
static int (*gRealMutexLock)(mbedtls_threading_mutex_t*) = NULL;
static UINT32 gKeySlotMutexLocks = 0;

static int countKeySlotMutexLock(mbedtls_threading_mutex_t* pMutex)
{
    if (pMutex == &mbedtls_threading_key_slot_mutex) {
        gKeySlotMutexLocks++;
    }
    return gRealMutexLock(pMutex);
}

static STATUS ignoreTlsOutboundPacket(UINT64 customData, PBYTE pBuffer, UINT32 bufferLen, PUINT32 pBytesSent)
{
    UNUSED_PARAM(customData);
    UNUSED_PARAM(pBuffer);
    if (pBytesSent != NULL) {
        *pBytesSent = bufferLen;
    }
    return STATUS_SUCCESS;
}
#endif

// The SDK starts TLS client sessions on several threads at once: TURN over TLS on each peer connection's timer thread,
// and the signaling client. On mbedTLS 3.6, every ClientHello creates its TLS 1.3 key share in the global PSA key store,
// which mbedTLS locks only when it is built with MBEDTLS_THREADING_C. Start one client session and check that it locks
// the key store.
TEST_F(TlsFunctionalityTest, clientSessionStartLocksPsaKeyStore)
{
#if !defined(MBEDTLS_THREADING_C) || !defined(MBEDTLS_PSA_CRYPTO_C)
    FAIL() << "mbedTLS was built without MBEDTLS_THREADING_C, so its PSA key store is not locked";
#else
    TlsSessionCallbacks callbacks;
    PTlsSession pTlsSession = NULL;

    MEMSET(&callbacks, 0x00, SIZEOF(callbacks));
    callbacks.outboundPacketFn = ignoreTlsOutboundPacket;
    ASSERT_EQ(STATUS_SUCCESS, createTlsSession(&callbacks, &pTlsSession));

    gKeySlotMutexLocks = 0;
    gRealMutexLock = mbedtls_mutex_lock;
    mbedtls_mutex_lock = countKeySlotMutexLock;
    EXPECT_EQ(STATUS_SUCCESS, tlsSessionStartWithHostname(pTlsSession, FALSE, (PCHAR) "kinesisvideo.us-west-2.amazonaws.com"));
    mbedtls_mutex_lock = gRealMutexLock;

    EXPECT_LT((UINT32) 0, gKeySlotMutexLocks) << "the ClientHello did not lock the PSA key store";
    EXPECT_EQ(STATUS_SUCCESS, freeTlsSession(&pTlsSession));
#endif
}

#endif

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
