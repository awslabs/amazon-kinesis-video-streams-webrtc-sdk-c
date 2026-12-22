#define LOG_CLASS "DTLS_mbedtls"
#include "../Include_i.h"

#define DTLS_MBEDTLS_ERROR_STRING_BUFFER_SIZE 128

/**  https://tools.ietf.org/html/rfc5764#section-4.1.2 */
mbedtls_ssl_srtp_profile DTLS_SRTP_SUPPORTED_PROFILES[] = {
    MBEDTLS_TLS_SRTP_AES128_CM_HMAC_SHA1_80,
    MBEDTLS_TLS_SRTP_AES128_CM_HMAC_SHA1_32,
    MBEDTLS_TLS_SRTP_UNSET,
};

#if DTLS_MBEDTLS_CONF_GROUPS
#define DTLS_MBEDTLS_GROUP(iana, ecp) (iana)
#else
#define DTLS_MBEDTLS_GROUP(iana, ecp) (ecp)
#endif

// The key exchange groups this mbedTLS build has, by IANA id
static const struct {
    UINT16 iana;
    DtlsMbedtlsGroup group;
} DTLS_MBEDTLS_KEY_EXCHANGE_GROUPS[] = {
#if defined(MBEDTLS_ECP_DP_SECP256R1_ENABLED) || defined(PSA_WANT_ECC_SECP_R1_256)
    {DTLS_KEY_EXCHANGE_GROUP_SECP256R1, DTLS_MBEDTLS_GROUP(DTLS_KEY_EXCHANGE_GROUP_SECP256R1, MBEDTLS_ECP_DP_SECP256R1)},
#endif
#if defined(MBEDTLS_ECP_DP_SECP384R1_ENABLED) || defined(PSA_WANT_ECC_SECP_R1_384)
    {DTLS_KEY_EXCHANGE_GROUP_SECP384R1, DTLS_MBEDTLS_GROUP(DTLS_KEY_EXCHANGE_GROUP_SECP384R1, MBEDTLS_ECP_DP_SECP384R1)},
#endif
#if defined(MBEDTLS_ECP_DP_SECP521R1_ENABLED) || defined(PSA_WANT_ECC_SECP_R1_521)
    {DTLS_KEY_EXCHANGE_GROUP_SECP521R1, DTLS_MBEDTLS_GROUP(DTLS_KEY_EXCHANGE_GROUP_SECP521R1, MBEDTLS_ECP_DP_SECP521R1)},
#endif
#if defined(MBEDTLS_ECP_DP_CURVE25519_ENABLED) || defined(PSA_WANT_ECC_MONTGOMERY_255)
    {DTLS_KEY_EXCHANGE_GROUP_X25519, DTLS_MBEDTLS_GROUP(DTLS_KEY_EXCHANGE_GROUP_X25519, MBEDTLS_ECP_DP_CURVE25519)},
#endif
#if defined(MBEDTLS_ECP_DP_CURVE448_ENABLED) || defined(PSA_WANT_ECC_MONTGOMERY_448)
    {DTLS_KEY_EXCHANGE_GROUP_X448, DTLS_MBEDTLS_GROUP(DTLS_KEY_EXCHANGE_GROUP_X448, MBEDTLS_ECP_DP_CURVE448)},
#endif
};

// Converts the session's key exchange groups to mbedTLS's terminated list; a group this build lacks fails with STATUS_INVALID_ARG
static STATUS dtlsSessionSetMbedtlsGroups(PDtlsSession pDtlsSession)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 i, j;

    MEMSET(pDtlsSession->mbedtlsGroups, 0x00, SIZEOF(pDtlsSession->mbedtlsGroups));
    for (i = 0; i < MAX_DTLS_KEY_EXCHANGE_GROUPS && pDtlsSession->keyExchangeGroups[i] != 0; i++) {
        for (j = 0;
             j < ARRAY_SIZE(DTLS_MBEDTLS_KEY_EXCHANGE_GROUPS) && DTLS_MBEDTLS_KEY_EXCHANGE_GROUPS[j].iana != pDtlsSession->keyExchangeGroups[i];
             j++) {
        }
        CHK_ERR(j < ARRAY_SIZE(DTLS_MBEDTLS_KEY_EXCHANGE_GROUPS), STATUS_INVALID_ARG, "DTLS key exchange group %u is not in this mbedTLS build",
                pDtlsSession->keyExchangeGroups[i]);
        pDtlsSession->mbedtlsGroups[i] = DTLS_MBEDTLS_KEY_EXCHANGE_GROUPS[j].group;
    }

CleanUp:
    return retStatus;
}

// Backend-local helper: only the mbedTLS DTLS implementation parses the shared CA bundle directly.
static STATUS dtlsReadAndParseCACertificate(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT64 certLen = 0;
    PBYTE certBuf = NULL;
    CHAR errBuf[DTLS_MBEDTLS_ERROR_STRING_BUFFER_SIZE];
    INT32 sslRet;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    CHK_STATUS(readFile(KVS_CA_CERT_PATH, FALSE, NULL, &certLen));
    CHK(certLen > 0, STATUS_INVALID_CERT_PATH_LENGTH);
    certBuf = (PBYTE) MEMCALLOC(1, certLen + 1);
    CHK(certBuf != NULL, STATUS_NOT_ENOUGH_MEMORY);
    CHK_STATUS(readFile(KVS_CA_CERT_PATH, FALSE, certBuf, &certLen));
    sslRet = mbedtls_x509_crt_parse(&pDtlsSession->trustedCaCert, certBuf, (SIZE_T) (certLen + 1));
    if (sslRet != 0) {
        mbedtls_strerror(sslRet, errBuf, SIZEOF(errBuf));
        DLOGE("mbedtls_x509_crt_parse failed: %s", errBuf);
    }
    CHK(sslRet == 0, STATUS_INVALID_CA_CERT_PATH);

CleanUp:
    CHK_LOG_ERR(retStatus);
    SAFE_MEMFREE(certBuf);
    LEAVES();
    return retStatus;
}

static STATUS dtlsSessionLoadTrustedCaCertificate(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    CHK(pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER, retStatus);
    CHK_STATUS(dtlsReadAndParseCACertificate(pDtlsSession));

CleanUp:
    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

static STATUS dtlsSessionConfigureRemoteCertificateValidation(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    CHK(pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER, retStatus);
    DLOGD("Configuring strict DTLS server certificate validation for %s using CA bundle %s", pDtlsSession->pExpectedServerHostname, KVS_CA_CERT_PATH);
    mbedtls_ssl_conf_ca_chain(&pDtlsSession->sslCtxConfig, &pDtlsSession->trustedCaCert, NULL);
    mbedtls_ssl_conf_authmode(&pDtlsSession->sslCtxConfig, MBEDTLS_SSL_VERIFY_REQUIRED);

CleanUp:
    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

static STATUS dtlsSessionConfigureExpectedServerHostname(PDtlsSession pDtlsSession, BOOL isServer)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    CHK(!isServer, retStatus);
    CHK(pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER, retStatus);
    CHK(mbedtls_ssl_set_hostname(&pDtlsSession->sslCtx, pDtlsSession->pExpectedServerHostname) == 0, STATUS_SSL_CTX_CREATION_FAILED);

CleanUp:
    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionCheckRemoteCertificateVerification(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 verifyResult = 0;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    CHK(pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER, retStatus);
    verifyResult = (UINT32) mbedtls_ssl_get_verify_result(&pDtlsSession->sslCtx);
    // Strict mode requires both a parsed peer certificate and a clean verify result.
    // The verify flags alone do not guarantee that the handshake surfaced a peer certificate.
    CHK(mbedtls_ssl_get_peer_cert(&pDtlsSession->sslCtx) != NULL, STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);
    CHK(verifyResult == 0, STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);
    DLOGD("DTLS strict server certificate verification passed for %s using CA bundle %s", pDtlsSession->pExpectedServerHostname, KVS_CA_CERT_PATH);

CleanUp:
    if (retStatus == STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED && pDtlsSession != NULL &&
        pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER) {
        DLOGW("DTLS strict server certificate verification failed for %s. mbedTLS verify flags: 0x%08x",
              pDtlsSession->pExpectedServerHostname != NULL ? pDtlsSession->pExpectedServerHostname : "(null)", verifyResult);
    }

    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionGetCertificateVerificationFailureStatus(PDtlsSession pDtlsSession, INT32 sslRet)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 verifyResult = 0;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    CHK(pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER, retStatus);
    // Handshake/read/write paths can fail before the normal post-handshake certificate check runs.
    // Re-reading the verify flags here preserves the certificate failure reason even if the peer cert
    // is not yet available through the completed-handshake path.
    verifyResult = (UINT32) mbedtls_ssl_get_verify_result(&pDtlsSession->sslCtx);
    if (sslRet == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED || verifyResult != 0) {
        retStatus = STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED;
    }

CleanUp:
    if (retStatus == STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED && pDtlsSession != NULL &&
        pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER) {
        DLOGW("DTLS strict server certificate verification failed for %s during handshake processing. mbedTLS verify flags: 0x%08x, sslRet: %d",
              pDtlsSession->pExpectedServerHostname != NULL ? pDtlsSession->pExpectedServerHostname : "(null)", verifyResult, sslRet);
    }

    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

STATUS createDtlsSession(PDtlsSessionCallbacks pDtlsSessionCallbacks, TIMER_QUEUE_HANDLE timerQueueHandle, INT32 certificateBits,
                         BOOL generateRSACertificate, PRtcCertificate pRtcCertificates, PDtlsSession* ppDtlsSession)
{
    return createDtlsSessionWithOptions(pDtlsSessionCallbacks, timerQueueHandle, certificateBits, generateRSACertificate, pRtcCertificates, NULL,
                                        ppDtlsSession);
}

STATUS createDtlsSessionWithOptions(PDtlsSessionCallbacks pDtlsSessionCallbacks, TIMER_QUEUE_HANDLE timerQueueHandle, INT32 certificateBits,
                                    BOOL generateRSACertificate, PRtcCertificate pRtcCertificates, PDtlsSessionOptions pDtlsSessionOptions,
                                    PDtlsSession* ppDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PDtlsSession pDtlsSession = NULL;
    PDtlsSessionCertificateInfo pCertInfo;
    UINT32 i, certCount;

    CHK(ppDtlsSession != NULL && pDtlsSessionCallbacks != NULL, STATUS_NULL_ARG);
    CHK_STATUS(dtlsValidateRtcCertificates(pRtcCertificates, &certCount));

    pDtlsSession = (PDtlsSession) MEMCALLOC(SIZEOF(DtlsSession), 1);
    CHK(pDtlsSession != NULL, STATUS_NOT_ENOUGH_MEMORY);

    // initialize mbedtls stuff with sane values
#if MBEDTLS_VERSION_MAJOR < 4
    mbedtls_entropy_init(&pDtlsSession->entropy);
    mbedtls_ctr_drbg_init(&pDtlsSession->ctrDrbg);
#endif
    mbedtls_ssl_config_init(&pDtlsSession->sslCtxConfig);
    mbedtls_ssl_init(&pDtlsSession->sslCtx);
    mbedtls_x509_crt_init(&pDtlsSession->trustedCaCert);
#if MBEDTLS_VERSION_MAJOR < 4
    mbedtls_ctr_drbg_set_prediction_resistance(&pDtlsSession->ctrDrbg, MBEDTLS_CTR_DRBG_PR_ON);
    CHK(mbedtls_ctr_drbg_seed(&pDtlsSession->ctrDrbg, mbedtls_entropy_func, &pDtlsSession->entropy, NULL, 0) == 0, STATUS_CREATE_SSL_FAILED);
#endif

    CHK_STATUS(createIOBuffer(DEFAULT_MTU_SIZE_BYTES, &pDtlsSession->pReadBuffer));
    pDtlsSession->timerQueueHandle = timerQueueHandle;
    pDtlsSession->timerId = MAX_UINT32;
    pDtlsSession->sslLock = MUTEX_CREATE(TRUE);
    pDtlsSession->dtlsSessionCallbacks = *pDtlsSessionCallbacks;
    CHK_STATUS(dtlsSessionCopyOptions(pDtlsSession, pDtlsSessionOptions));
    CHK_STATUS(dtlsSessionSetMbedtlsGroups(pDtlsSession));
    CHK_STATUS(dtlsSessionLoadTrustedCaCertificate(pDtlsSession));
    if (certificateBits == 0) {
        certificateBits = GENERATED_CERTIFICATE_BITS;
    }

    if (certCount == 0) {
        CHK_STATUS(createCertificateAndKey(certificateBits, generateRSACertificate, &pDtlsSession->certificates[0].cert,
                                           &pDtlsSession->certificates[0].privateKey));
        pDtlsSession->certificateCount = 1;
    } else {
        for (i = 0; i < certCount; i++) {
            CHK_STATUS(copyCertificateAndKey((mbedtls_x509_crt*) pRtcCertificates[i].pCertificate,
                                             (mbedtls_pk_context*) pRtcCertificates[i].pPrivateKey, &pDtlsSession->certificates[i],
                                             KVS_MBEDTLS_DRBG(pDtlsSession)));
            // in case of a failure in between, we'll only free up to current position
            pDtlsSession->certificateCount++;
        }
    }

    // Generate and store the certificate fingerprints
    for (i = 0; i < pDtlsSession->certificateCount; i++) {
        pCertInfo = pDtlsSession->certificates + i;
        CHK_STATUS(dtlsCertificateFingerprint(&pCertInfo->cert, pCertInfo->fingerprint));
    }
    *ppDtlsSession = pDtlsSession;

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus) && pDtlsSession != NULL) {
        freeDtlsSession(&pDtlsSession);
    }

    LEAVES();
    return retStatus;
}

STATUS freeDtlsSession(PDtlsSession* ppDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 i;
    PDtlsSessionCertificateInfo pCertInfo;
    PDtlsSession pDtlsSession;

    CHK(ppDtlsSession != NULL, STATUS_NULL_ARG);

    pDtlsSession = *ppDtlsSession;
    CHK(pDtlsSession != NULL, retStatus);

    if (pDtlsSession->timerId != MAX_UINT32) {
        timerQueueCancelTimer(pDtlsSession->timerQueueHandle, pDtlsSession->timerId, (UINT64) pDtlsSession);
    }

    for (i = 0; i < pDtlsSession->certificateCount; i++) {
        pCertInfo = pDtlsSession->certificates + i;
        freeCertificateAndKey(&pCertInfo->cert, &pCertInfo->privateKey);
    }
    mbedtls_x509_crt_free(&pDtlsSession->trustedCaCert);
#if MBEDTLS_VERSION_MAJOR < 4
    mbedtls_entropy_free(&pDtlsSession->entropy);
    mbedtls_ctr_drbg_free(&pDtlsSession->ctrDrbg);
#endif
    mbedtls_ssl_config_free(&pDtlsSession->sslCtxConfig);
    mbedtls_ssl_free(&pDtlsSession->sslCtx);

    freeIOBuffer(&pDtlsSession->pReadBuffer);
    if (IS_VALID_MUTEX_VALUE(pDtlsSession->sslLock)) {
        MUTEX_FREE(pDtlsSession->sslLock);
    }
    SAFE_MEMFREE(pDtlsSession->pExpectedServerHostname);
    SAFE_MEMFREE(pDtlsSession->pEarlyClientHello);
    SAFE_MEMFREE(*ppDtlsSession);

CleanUp:
    LEAVES();
    return retStatus;
}

INT32 dtlsSessionSendCallback(PVOID customData, const unsigned char* pBuf, ULONG len)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDtlsSession pDtlsSession = (PDtlsSession) customData;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    if (pDtlsSession->dtlsSessionCallbacks.handshakeFlightFn != NULL) {
        if (pDtlsSession->flightPacketCount == 0) {
            pDtlsSession->flightFirstSeq = dtlsPacketHandshakeSeq((PBYTE) pBuf, (UINT32) len);
        }
        pDtlsSession->flightPacketCount++;
    }
    pDtlsSession->dtlsSessionCallbacks.outboundPacketFn(pDtlsSession->dtlsSessionCallbacks.outBoundPacketFnCustomData, (PBYTE) pBuf, len);

CleanUp:
    return STATUS_FAILED(retStatus) ? -retStatus : len;
}

INT32 dtlsSessionReceiveCallback(PVOID customData, unsigned char* pBuf, ULONG len)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PDtlsSession pDtlsSession = (PDtlsSession) customData;
    PIOBuffer pBuffer;
    UINT32 readBytes = MBEDTLS_ERR_SSL_WANT_READ;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    pBuffer = pDtlsSession->pReadBuffer;

    if (pBuffer->off < pBuffer->len) {
        CHK_STATUS(ioBufferRead(pBuffer, pBuf, len, &readBytes));
    }

CleanUp:
    LEAVES();
    return STATUS_FAILED(retStatus) ? -retStatus : readBytes;
}

static INT32 dtlsSessionHandshakeState(PDtlsSession pDtlsSession)
{
#if MBEDTLS_BEFORE_V3
    return (INT32) pDtlsSession->sslCtx.state;
#else
    return (INT32) pDtlsSession->sslCtx.MBEDTLS_PRIVATE(state);
#endif
}

// Provide mbedtls timer functionality for retransmission and timeout calculation
// Reference: https://tls.mbed.org/kb/how-to/dtls-tutorial
VOID dtlsSessionSetTimerCallback(PVOID customData, UINT32 intermediateDelayInMs, UINT32 finalDelayInMs)
{
    ENTERS();
    PDtlsSession pDtlsSession = (PDtlsSession) customData;
    PDtlsSessionTimer pTimer = &pDtlsSession->transmissionTimer;

    pTimer->intermediateDelay = intermediateDelayInMs * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
    pTimer->finalDelay = finalDelayInMs * HUNDREDS_OF_NANOS_IN_A_MILLISECOND;

    if (finalDelayInMs != 0) {
        pTimer->updatedTime = GETTIME();

        // mbedTLS arms the retransmission timer once a flight is out, and once before, when the flight is complete but
        // not sent yet. Without progress in the handshake since mbedTLS was last driven, it was the previous one again.
        if (pDtlsSession->flightPacketCount > 0 && pDtlsSession->dtlsSessionCallbacks.handshakeFlightFn != NULL) {
            pDtlsSession->flightPacketCount = 0;
            pDtlsSession->dtlsSessionCallbacks.handshakeFlightFn(
                pDtlsSession->dtlsSessionCallbacks.handshakeFlightFnCustomData,
                dtlsSessionFlightRepeats(pDtlsSession, dtlsSessionHandshakeState(pDtlsSession) == pDtlsSession->driveHandshakeState));
        }
    }
    LEAVES();
}

// Provide mbedtls timer functionality for retransmission and timeout calculation
// Reference: https://tls.mbed.org/kb/how-to/dtls-tutorial
//
// Returns:
//   -1: cancelled, set timer callback has been called with finalDelayInMs = 0;
//   0: no delays have passed
//   1: intermediate delay has passed
//   2: final delay has passed
INT32 dtlsSessionGetTimerCallback(PVOID customData)
{
    ENTERS();
    PDtlsSession pDtlsSession = (PDtlsSession) customData;
    PDtlsSessionTimer pTimer = &pDtlsSession->transmissionTimer;
    UINT64 elapsed = GETTIME() - pTimer->updatedTime;

    if (pTimer->finalDelay == 0) {
        return -1;
    } else if (ATOMIC_LOAD_BOOL(&pDtlsSession->retransmitHold)) {
        // Neither retransmit nor shrink the MTU, as mbedTLS does on repeated timeouts
        return 0;
    } else if (elapsed >= pTimer->finalDelay) {
        return 2;
    } else if (elapsed >= pTimer->intermediateDelay) {
        return 1;
    } else {
        return 0;
    }
    LEAVES();
}

// The smaller SPED MTU is for the handshake only; application data uses the full one
static VOID dtlsSessionRestoreMtu(PDtlsSession pDtlsSession)
{
    if (pDtlsSession->spedEnabled && !pDtlsSession->spedMtuRestored) {
        mbedtls_ssl_set_mtu(&pDtlsSession->sslCtx, DEFAULT_MTU_SIZE_BYTES);
        pDtlsSession->spedMtuRestored = TRUE;
    }
}

STATUS dtlsTransmissionTimerCallback(UINT32 timerID, UINT64 currentTime, UINT64 customData)
{
    UNUSED_PARAM(timerID);
    UNUSED_PARAM(currentTime);
    ENTERS();
    INT32 handshakeStatus;
    STATUS retStatus = STATUS_SUCCESS;
    PDtlsSession pDtlsSession = (PDtlsSession) customData;
    BOOL locked = FALSE;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    pDtlsSession->driveHandshakeState = dtlsSessionHandshakeState(pDtlsSession);
    pDtlsSession->flightPacketCount = 0;
    handshakeStatus = mbedtls_ssl_handshake(&pDtlsSession->sslCtx);
    switch (handshakeStatus) {
        case 0:
            // success.
            CHK_STATUS(dtlsSessionCheckRemoteCertificateVerification(pDtlsSession));
            dtlsSessionRestoreMtu(pDtlsSession);
            CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTED));
            CHK(FALSE, STATUS_TIMER_QUEUE_STOP_SCHEDULING);
            break;
        case MBEDTLS_ERR_SSL_WANT_READ:
        /* explicit fallthrough */
        case MBEDTLS_ERR_SSL_WANT_WRITE:
            // No need to do anything when mbedtls needs more data. Another thread will provide the data.
            CHK(FALSE, STATUS_SUCCESS);
            break;
        default:
            LOG_MBEDTLS_ERROR("mbedtls_ssl_handshake", handshakeStatus);
            retStatus = dtlsSessionGetCertificateVerificationFailureStatus(pDtlsSession, handshakeStatus);
            CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_FAILED));
            CHK(FALSE, STATUS_FAILED(retStatus) ? retStatus : STATUS_TIMER_QUEUE_STOP_SCHEDULING);
            break;
    }

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }

    LEAVES();
    return retStatus;
}

#if MBEDTLS_BEFORE_V3
INT32 dtlsSessionKeyDerivationCallback(PVOID customData, const unsigned char* pMasterSecret, const unsigned char* pKeyBlock, ULONG maclen,
                                       ULONG keylen, ULONG ivlen, const unsigned char clientRandom[MAX_DTLS_RANDOM_BYTES_LEN],
                                       const unsigned char serverRandom[MAX_DTLS_RANDOM_BYTES_LEN], mbedtls_tls_prf_types tlsProfile)
{
    ENTERS();
    UNUSED_PARAM(pKeyBlock);
    UNUSED_PARAM(maclen);
    UNUSED_PARAM(keylen);
    UNUSED_PARAM(ivlen);
    PDtlsSession pDtlsSession = (PDtlsSession) customData;
    PTlsKeys pKeys = &pDtlsSession->tlsKeys;
    MEMCPY(pKeys->masterSecret, pMasterSecret, SIZEOF(pKeys->masterSecret));
    MEMCPY(pKeys->randBytes, clientRandom, MAX_DTLS_RANDOM_BYTES_LEN);
    MEMCPY(pKeys->randBytes + MAX_DTLS_RANDOM_BYTES_LEN, serverRandom, MAX_DTLS_RANDOM_BYTES_LEN);
    pKeys->tlsProfile = tlsProfile;
    LEAVES();
    return 0;
}
#else
VOID dtlsSessionKeyDerivationCallback(PVOID customData, mbedtls_ssl_key_export_type secret_type, const unsigned char* pMasterSecret,
                                      size_t pMasterSecretLen, const unsigned char clientRandom[MAX_DTLS_RANDOM_BYTES_LEN],
                                      const unsigned char serverRandom[MAX_DTLS_RANDOM_BYTES_LEN], mbedtls_tls_prf_types tlsProfile)
{
    ENTERS();

    /* We're only interested in the TLS 1.2 master secret */
    if (secret_type != MBEDTLS_SSL_KEY_EXPORT_TLS12_MASTER_SECRET) {
        DLOGE("SRTP only supports TLS 1.2 master secret, bailing out for type %d", secret_type);
        goto CleanUp;
    }

    PDtlsSession pDtlsSession = (PDtlsSession) customData;
    PTlsKeys pKeys = &pDtlsSession->tlsKeys;

    if (pMasterSecretLen != SIZEOF(pKeys->masterSecret)) {
        DLOGE("Secret length check failed, pMasterSecretLen = %d, sizeof(pKeys->masterSecret) = %d", pMasterSecretLen, SIZEOF(pKeys->masterSecret));
        MEMSET(pKeys->masterSecret, 0, SIZEOF(pKeys->masterSecret));
        goto CleanUp;
    }

    MEMCPY(pKeys->masterSecret, pMasterSecret, pMasterSecretLen);
    MEMCPY(pKeys->randBytes, clientRandom, MAX_DTLS_RANDOM_BYTES_LEN);
    MEMCPY(pKeys->randBytes + MAX_DTLS_RANDOM_BYTES_LEN, serverRandom, MAX_DTLS_RANDOM_BYTES_LEN);
    pKeys->tlsProfile = tlsProfile;

CleanUp:
    LEAVES();
}
#endif
/* mbedTLS 4: SRTP keying material pulled via mbedtls_ssl_export_keying_material()
 * post-handshake; no key-derivation callback needed. */

STATUS dtlsSessionHandshakeInThread(PDtlsSession pDtlsSession, BOOL isServer)
{
    DLOGI("Threadpool based DTLS handshake not supported for mbedtls");
    return STATUS_SUCCESS;
}

BOOL dtlsSpedSupported()
{
    return TRUE;
}

STATUS dtlsSessionEnableSped(PDtlsSession pDtlsSession)
{
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;
    // The handshake MTU is set when the session starts
    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isStarted), STATUS_INVALID_OPERATION);
    pDtlsSession->spedEnabled = TRUE;

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    return retStatus;
}

STATUS dtlsSessionSetRetransmitHold(PDtlsSession pDtlsSession, BOOL hold)
{
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pDtlsSession->sslLock);
    if (ATOMIC_EXCHANGE_BOOL(&pDtlsSession->retransmitHold, hold) && !hold) {
        // A full retransmission interval from now, not from when the flight was first sent
        pDtlsSession->transmissionTimer.updatedTime = GETTIME();
    }
    MUTEX_UNLOCK(pDtlsSession->sslLock);

CleanUp:
    return retStatus;
}

STATUS dtlsSessionStart(PDtlsSession pDtlsSession, BOOL isServer)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    INT32 handshakeStatus;
    UINT32 i;
    BOOL locked = FALSE;
    PDtlsSessionCertificateInfo pCertInfo;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;
    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isStarted), retStatus);

    // Need to set isStarted to TRUE after acquiring the lock to make sure dtlsSessionProcessPacket
    // dont proceed before dtlsSessionStart finish
    ATOMIC_STORE_BOOL(&pDtlsSession->isStarted, TRUE);
    CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTING));

    // Initialize ssl config
    CHK(mbedtls_ssl_config_defaults(&pDtlsSession->sslCtxConfig, isServer ? MBEDTLS_SSL_IS_SERVER : MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_DATAGRAM, MBEDTLS_SSL_PRESET_DEFAULT) == 0,
        STATUS_CREATE_SSL_FAILED);
    if (pDtlsSession->pCipherSuites != NULL) {
        mbedtls_ssl_conf_ciphersuites(&pDtlsSession->sslCtxConfig, pDtlsSession->pCipherSuites);
    }
    // Relaxed mode is only intended for peer DTLS flows that verify identity later via SDP fingerprint.
    // Do not use it when production-style server certificate validation is required.
    mbedtls_ssl_conf_authmode(&pDtlsSession->sslCtxConfig, MBEDTLS_SSL_VERIFY_OPTIONAL);
    CHK_STATUS(dtlsSessionConfigureRemoteCertificateValidation(pDtlsSession));
#if !MBEDTLS_V4_OR_LATER
    /* mbedTLS 4 removes mbedtls_ssl_conf_rng() — PSA Crypto handles RNG internally. */
    mbedtls_ssl_conf_rng(&pDtlsSession->sslCtxConfig, mbedtls_ctr_drbg_random, &pDtlsSession->ctrDrbg);
#endif

    for (i = 0; i < pDtlsSession->certificateCount; i++) {
        pCertInfo = pDtlsSession->certificates + i;
        CHK(mbedtls_ssl_conf_own_cert(&pDtlsSession->sslCtxConfig, &pCertInfo->cert, &pCertInfo->privateKey) == 0, STATUS_CREATE_SSL_FAILED);
    }
    mbedtls_ssl_conf_dtls_cookies(&pDtlsSession->sslCtxConfig, NULL, NULL, NULL);
    CHK(mbedtls_ssl_conf_dtls_srtp_protection_profiles(&pDtlsSession->sslCtxConfig, DTLS_SRTP_SUPPORTED_PROFILES) == 0, STATUS_CREATE_SSL_FAILED);
    if (pDtlsSession->keyExchangeGroups[0] != 0) {
#if DTLS_MBEDTLS_CONF_GROUPS
        mbedtls_ssl_conf_groups(&pDtlsSession->sslCtxConfig, pDtlsSession->mbedtlsGroups);
#else
        mbedtls_ssl_conf_curves(&pDtlsSession->sslCtxConfig, pDtlsSession->mbedtlsGroups);
#endif
    }

#if MBEDTLS_BEFORE_V3
    mbedtls_ssl_conf_export_keys_ext_cb(&pDtlsSession->sslCtxConfig, dtlsSessionKeyDerivationCallback, pDtlsSession);
#endif

    CHK(mbedtls_ssl_setup(&pDtlsSession->sslCtx, &pDtlsSession->sslCtxConfig) == 0, STATUS_SSL_CTX_CREATION_FAILED);
    mbedtls_ssl_set_mtu(&pDtlsSession->sslCtx, pDtlsSession->spedEnabled ? DTLS_SPED_MTU_SIZE_BYTES : DEFAULT_MTU_SIZE_BYTES);
    mbedtls_ssl_set_bio(&pDtlsSession->sslCtx, pDtlsSession, dtlsSessionSendCallback, dtlsSessionReceiveCallback, NULL);
    CHK_STATUS(dtlsSessionConfigureExpectedServerHostname(pDtlsSession, isServer));

#if !MBEDTLS_BEFORE_V3
    /* Register a key-export callback to capture the master secret + client/server
     * randoms at handshake time, then derive SRTP keying material post-handshake
     * with mbedtls_ssl_tls_prf(). This path is used for both mbedTLS 3.x and 4.x.
     *
     * We deliberately do NOT use the post-handshake mbedtls_ssl_export_keying_material()
     * for DTLS: mbedTLS defers promoting ssl->transform (it keeps the last flight
     * buffered) while already reporting the handshake as over, so the exporter reads
     * a NULL ssl->transform->randbytes and crashes. The callback+tls_prf path avoids
     * that by capturing the material during the handshake. */
    mbedtls_ssl_set_export_keys_cb(&pDtlsSession->sslCtx, dtlsSessionKeyDerivationCallback, pDtlsSession);
#endif
    mbedtls_ssl_set_timer_cb(&pDtlsSession->sslCtx, pDtlsSession, dtlsSessionSetTimerCallback, dtlsSessionGetTimerCallback);

    // Start non-blocking handshaking. A client sends its ClientHello right away rather than on the first timer tick.
    pDtlsSession->dtlsSessionStartTime = GETTIME();
    // A server answers a ClientHello that came before the start; a client drops it
    if (pDtlsSession->pEarlyClientHello != NULL) {
        if (!isServer) {
            DLOGW("Dropping a ClientHello that arrived before the start: this session is the DTLS client, and so may be the peer");
        } else if (STATUS_FAILED(ioBufferWrite(pDtlsSession->pReadBuffer, pDtlsSession->pEarlyClientHello, pDtlsSession->earlyClientHelloLen))) {
            DLOGW("Failed to pass the early ClientHello to mbedTLS");
        }
        SAFE_MEMFREE(pDtlsSession->pEarlyClientHello);
        pDtlsSession->earlyClientHelloLen = 0;
    }
    pDtlsSession->driveHandshakeState = dtlsSessionHandshakeState(pDtlsSession);
    pDtlsSession->flightPacketCount = 0;
    handshakeStatus = mbedtls_ssl_handshake(&pDtlsSession->sslCtx);
    if (handshakeStatus != MBEDTLS_ERR_SSL_WANT_READ && handshakeStatus != MBEDTLS_ERR_SSL_WANT_WRITE) {
        LOG_MBEDTLS_ERROR("mbedtls_ssl_handshake", handshakeStatus);
        // A server's first step works on the peer's early ClientHello, and an error there is handled as
        // dtlsSessionProcessPacket() handles one: logged, without failing the start
        if (!isServer) {
            CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_FAILED));
            CHK(FALSE, STATUS_SSL_CTX_CREATION_FAILED);
        }
    }
    CHK_STATUS(timerQueueAddTimer(pDtlsSession->timerQueueHandle, DTLS_TRANSMISSION_INTERVAL, DTLS_TRANSMISSION_INTERVAL,
                                  dtlsTransmissionTimerCallback, (UINT64) pDtlsSession, &pDtlsSession->timerId));

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionIsInitFinished(PDtlsSession pDtlsSession, PBOOL pIsFinished)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    CHK(pDtlsSession != NULL && pIsFinished != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pDtlsSession->sslLock);
    *pIsFinished = pDtlsSession->state == RTC_DTLS_TRANSPORT_STATE_CONNECTED;
    MUTEX_UNLOCK(pDtlsSession->sslLock);

CleanUp:
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionGetMaxRecordPayloadSize(PDtlsSession pDtlsSession, PUINT32 pSize)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;
    INT32 recordExpansion;

    CHK(pDtlsSession != NULL && pSize != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;
    CHK(pDtlsSession->state == RTC_DTLS_TRANSPORT_STATE_CONNECTED, STATUS_INVALID_OPERATION);

    // Subtract the record overhead of the negotiated cipher suite from the MTU set in dtlsSessionStart().
    // mbedtls_ssl_get_max_out_record_payload() is not used: until the peer's first application data arrives, it can still
    // apply the smaller MTU that mbedTLS falls back to when it retransmits the handshake.
    recordExpansion = mbedtls_ssl_get_record_expansion(&pDtlsSession->sslCtx);
    CHK_ERR(recordExpansion > 0 && recordExpansion < DEFAULT_MTU_SIZE_BYTES, STATUS_INTERNAL_ERROR, "mbedtls_ssl_get_record_expansion returned %d",
            recordExpansion);
    *pSize = (UINT32) MIN(DEFAULT_MTU_SIZE_BYTES - recordExpansion, MBEDTLS_SSL_OUT_CONTENT_LEN);
    DLOGD("DTLS cipher suite %s carries up to %u bytes of application data per record", mbedtls_ssl_get_ciphersuite(&pDtlsSession->sslCtx), *pSize);

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionProcessPacket(PDtlsSession pDtlsSession, PBYTE pData, PINT32 pDataLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;
    INT32 sslRet, readBytes = 0;
    PIOBuffer pReadBuffer;
    BOOL iterate = TRUE;

    CHK(pDtlsSession != NULL && pData != NULL && pDataLen != NULL, STATUS_NULL_ARG);
    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isShutdown), retStatus);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    // Under the lock dtlsSessionStart() holds: a ClientHello is either kept for the start or processed
    if (!ATOMIC_LOAD_BOOL(&pDtlsSession->isStarted)) {
        CHK_STATUS(dtlsSessionKeepEarlyClientHello(pDtlsSession, pData, *pDataLen > 0 ? (UINT32) *pDataLen : 0));
        CHK(FALSE, retStatus);
    }

    pReadBuffer = pDtlsSession->pReadBuffer;
    CHK_STATUS(ioBufferWrite(pReadBuffer, pData, *pDataLen));
    pDtlsSession->driveHandshakeState = dtlsSessionHandshakeState(pDtlsSession);
    pDtlsSession->flightPacketCount = 0;

    // read application data
    while (iterate && pReadBuffer->off < pReadBuffer->len) {
        sslRet = mbedtls_ssl_read(&pDtlsSession->sslCtx, pData + readBytes, pReadBuffer->len - pReadBuffer->off);
        if (sslRet > 0) {
            readBytes += sslRet;
        } else if (sslRet == 0 || sslRet == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
            // if sslRet is 0, the connection is closed already.
            // if sslRet is MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY, the client notified us that the connection is going to be closed.
            // In either case, we'll make sure that the state will change to CLOSED. If it's already closed, it'll be just a noop.
            DLOGD("Detected DTLS close_notify alert");
            CHK_STATUS(dtlsSessionShutdown(pDtlsSession));
            iterate = FALSE;
        } else if (sslRet == MBEDTLS_ERR_SSL_WANT_READ || sslRet == MBEDTLS_ERR_SSL_WANT_WRITE) {
            iterate = FALSE;
        } else {
            LOG_MBEDTLS_ERROR("mbedtls_ssl_read", sslRet);
            readBytes = 0;
            retStatus = dtlsSessionGetCertificateVerificationFailureStatus(pDtlsSession, sslRet);
            if (STATUS_FAILED(retStatus)) {
                CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_FAILED));
            } else {
                retStatus = STATUS_INTERNAL_ERROR;
            }
            iterate = FALSE;
        }
    }

#if MBEDTLS_BEFORE_V3
    if (pDtlsSession->sslCtx.state == MBEDTLS_SSL_HANDSHAKE_OVER) {
#elif MBEDTLS_VERSION_NUMBER < 0x03040000
    if (pDtlsSession->sslCtx.MBEDTLS_PRIVATE(state) == MBEDTLS_SSL_HANDSHAKE_OVER) {
#else
    if (mbedtls_ssl_is_handshake_over(&pDtlsSession->sslCtx) != 0) {
#endif
        CHK_STATUS(dtlsSessionCheckRemoteCertificateVerification(pDtlsSession));
        dtlsSessionRestoreMtu(pDtlsSession);
        CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTED));
    }

CleanUp:
    if (pDataLen != NULL) {
        *pDataLen = readBytes;
    }

    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionPutApplicationData(PDtlsSession pDtlsSession, PBYTE pData, INT32 dataLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    INT32 writtenBytes = 0, writeLen = 0;
    BOOL locked = FALSE;
    INT32 sslRet;
    BOOL iterate = TRUE;

    CHK(pData != NULL, STATUS_NULL_ARG);
    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isShutdown), retStatus);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    while (iterate && writtenBytes < dataLen) {
        // In Dtls, we need to make sure that the packet is smaller than the mtu or MBEDTLS_SSL_OUT_CONTENT_LEN constant
        writeLen = MIN(dataLen - writtenBytes, mbedtls_ssl_get_max_out_record_payload(&pDtlsSession->sslCtx));
        sslRet = mbedtls_ssl_write(&pDtlsSession->sslCtx, pData + writtenBytes, writeLen);
        if (sslRet > 0) {
            writtenBytes += sslRet;
        } else if (sslRet == MBEDTLS_ERR_SSL_WANT_READ || sslRet == MBEDTLS_ERR_SSL_WANT_WRITE) {
            iterate = FALSE;
        } else {
            LOG_MBEDTLS_ERROR("mbedtls_ssl_write", sslRet);
            writtenBytes = 0;
            retStatus = STATUS_INTERNAL_ERROR;
            iterate = FALSE;
        }
    }

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionGetLocalCertificateFingerprint(PDtlsSession pDtlsSession, PCHAR pBuff, UINT32 buffLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    CHK(pDtlsSession != NULL && pBuff != NULL, STATUS_NULL_ARG);
    CHK(buffLen >= CERTIFICATE_FINGERPRINT_LENGTH, STATUS_INVALID_ARG_LEN);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    // TODO: Use the 0th certificate for now
    MEMCPY(pBuff, pDtlsSession->certificates[0].fingerprint, buffLen);

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionVerifyRemoteCertificateFingerprint(PDtlsSession pDtlsSession, PCHAR pExpectedFingerprint)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    CHAR actualFingerprint[CERTIFICATE_FINGERPRINT_LENGTH];
    mbedtls_x509_crt* pRemoteCertificate = NULL;
    BOOL locked = FALSE;

    CHK(pDtlsSession != NULL && pExpectedFingerprint != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    CHK((pRemoteCertificate = (mbedtls_x509_crt*) mbedtls_ssl_get_peer_cert(&pDtlsSession->sslCtx)) != NULL, STATUS_INTERNAL_ERROR);
    CHK_STATUS(dtlsCertificateFingerprint(pRemoteCertificate, actualFingerprint));

    CHK(STRCMP(pExpectedFingerprint, actualFingerprint) == 0, STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionPopulateKeyingMaterial(PDtlsSession pDtlsSession, PDtlsKeyingMaterial pDtlsKeyingMaterial)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 offset = 0;
    BOOL locked = FALSE;
    BYTE keyingMaterialBuffer[MAX_SRTP_MASTER_KEY_LEN * 2 + MAX_SRTP_SALT_KEY_LEN * 2];
    mbedtls_dtls_srtp_info negotiatedSRTPProfile;
    PTlsKeys pKeys;

    CHK(pDtlsSession != NULL && pDtlsKeyingMaterial != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    pKeys = &pDtlsSession->tlsKeys;
    CHK(mbedtls_ssl_tls_prf(pKeys->tlsProfile, pKeys->masterSecret, ARRAY_SIZE(pKeys->masterSecret), KEYING_EXTRACTOR_LABEL, pKeys->randBytes,
                            ARRAY_SIZE(pKeys->randBytes), keyingMaterialBuffer, ARRAY_SIZE(keyingMaterialBuffer)) == 0,
        STATUS_INTERNAL_ERROR);

    pDtlsKeyingMaterial->key_length = MAX_SRTP_MASTER_KEY_LEN + MAX_SRTP_SALT_KEY_LEN;

    MEMCPY(pDtlsKeyingMaterial->clientWriteKey, &keyingMaterialBuffer[offset], MAX_SRTP_MASTER_KEY_LEN);
    offset += MAX_SRTP_MASTER_KEY_LEN;

    MEMCPY(pDtlsKeyingMaterial->serverWriteKey, &keyingMaterialBuffer[offset], MAX_SRTP_MASTER_KEY_LEN);
    offset += MAX_SRTP_MASTER_KEY_LEN;

    MEMCPY(pDtlsKeyingMaterial->clientWriteKey + MAX_SRTP_MASTER_KEY_LEN, &keyingMaterialBuffer[offset], MAX_SRTP_SALT_KEY_LEN);
    offset += MAX_SRTP_SALT_KEY_LEN;

    MEMCPY(pDtlsKeyingMaterial->serverWriteKey + MAX_SRTP_MASTER_KEY_LEN, &keyingMaterialBuffer[offset], MAX_SRTP_SALT_KEY_LEN);

    mbedtls_ssl_get_dtls_srtp_negotiation_result(&pDtlsSession->sslCtx, &negotiatedSRTPProfile);
#if MBEDTLS_BEFORE_V3
    switch (negotiatedSRTPProfile.chosen_dtls_srtp_profile) {
#else
    switch (negotiatedSRTPProfile.MBEDTLS_PRIVATE(chosen_dtls_srtp_profile)) {
#endif
        case MBEDTLS_TLS_SRTP_AES128_CM_HMAC_SHA1_80:
            pDtlsKeyingMaterial->srtpProfile = KVS_SRTP_PROFILE_AES128_CM_HMAC_SHA1_80;
            break;
        case MBEDTLS_TLS_SRTP_AES128_CM_HMAC_SHA1_32:
            pDtlsKeyingMaterial->srtpProfile = KVS_SRTP_PROFILE_AES128_CM_HMAC_SHA1_32;
            break;
        default:
            CHK(FALSE, STATUS_SSL_UNKNOWN_SRTP_PROFILE);
    }

CleanUp:

    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionShutdown(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isShutdown), retStatus);

    while (mbedtls_ssl_close_notify(&pDtlsSession->sslCtx) == MBEDTLS_ERR_SSL_WANT_WRITE) {
        // keep flushing outgoing buffer until nothing left
    }

    ATOMIC_STORE_BOOL(&pDtlsSession->isShutdown, TRUE);
    CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CLOSED));

CleanUp:

    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    LEAVES();
    return retStatus;
}

STATUS copyCertificateAndKey(mbedtls_x509_crt* pCert, mbedtls_pk_context* pKey, PDtlsSessionCertificateInfo pDst, mbedtls_ctr_drbg_context* pCtrDrbg)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL initialized = FALSE;
#if !MBEDTLS_V4_OR_LATER
    mbedtls_ecp_keypair *pSrcECP, *pDstECP;
#endif

    CHK(pCert != NULL && pKey != NULL && pDst != NULL, STATUS_NULL_ARG);
#if MBEDTLS_BEFORE_V3 || MBEDTLS_V4_OR_LATER
    /* v2.x and v4 use the 2-arg signature; only v3.2..v3.6 takes (f_rng, p_rng). */
    UNUSED_PARAM(pCtrDrbg);
    CHK(mbedtls_pk_check_pair(&pCert->pk, pKey) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);
#else
    CHK(mbedtls_pk_check_pair(&pCert->pk, pKey, mbedtls_ctr_drbg_random, pCtrDrbg) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);
#endif

    mbedtls_x509_crt_init(&pDst->cert);
    mbedtls_pk_init(&pDst->privateKey);
    initialized = TRUE;

    CHK(mbedtls_x509_crt_parse_der(&pDst->cert, pCert->raw.p, pCert->raw.len) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);

#if MBEDTLS_V4_OR_LATER
    /* Clone via PSA: import the source pk into a fresh PSA key, then wrap that
     * key id into the destination pk_context. */
    {
        psa_status_t psaStatus;
        psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
        mbedtls_svc_key_id_t newKeyId = MBEDTLS_SVC_KEY_ID_INIT;
        BOOL keyWrapped = FALSE;

        CHK(psa_crypto_init() == PSA_SUCCESS, STATUS_CERTIFICATE_GENERATION_FAILED);
        /* mbedtls_pk_get_psa_attributes takes a SINGLE usage enum (its internal
         * switch rejects OR'd flags with PK_TYPE_MISMATCH) and itself adds
         * EXPORT|COPY. Derive from SIGN_HASH, then add SIGN_MESSAGE so the clone
         * matches createCertificateAndKey's policy (v3 prehash + v1.3 message).
         * The source key must permit export for mbedtls_pk_import_into_psa;
         * SDK-generated keys set PSA_KEY_USAGE_EXPORT — a caller-provided key
         * without it will fail here. */
        if (mbedtls_pk_get_psa_attributes(pKey, PSA_KEY_USAGE_SIGN_HASH, &attr) != 0) {
            DLOGE("mbedtls_pk_get_psa_attributes failed; the source key may lack PSA_KEY_USAGE_EXPORT");
            CHK(FALSE, STATUS_CERTIFICATE_GENERATION_FAILED);
        }
        psa_set_key_usage_flags(&attr, psa_get_key_usage_flags(&attr) | PSA_KEY_USAGE_SIGN_MESSAGE);
        psaStatus = mbedtls_pk_import_into_psa(pKey, &attr, &newKeyId);
        if (psaStatus != 0) {
            DLOGE("mbedtls_pk_import_into_psa failed (status %d); source key likely lacks PSA_KEY_USAGE_EXPORT", (int) psaStatus);
            CHK(FALSE, STATUS_CERTIFICATE_GENERATION_FAILED);
        }
        if (mbedtls_pk_wrap_psa(&pDst->privateKey, newKeyId) != 0) {
            (void) psa_destroy_key(newKeyId);
            CHK(FALSE, STATUS_CERTIFICATE_GENERATION_FAILED);
        }
        keyWrapped = TRUE;
        (void) keyWrapped; /* lifecycle invariant: pk_free destroys the wrapped key */
    }
#else
#if MBEDTLS_BEFORE_V3
    CHK(mbedtls_pk_setup(&pDst->privateKey, pKey->pk_info) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);
#else
    CHK(mbedtls_pk_setup(&pDst->privateKey, pKey->MBEDTLS_PRIVATE(pk_info)) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);
#endif

    switch (mbedtls_pk_get_type(pKey)) {
        case MBEDTLS_PK_RSA:
            CHK(mbedtls_rsa_copy(mbedtls_pk_rsa(pDst->privateKey), mbedtls_pk_rsa(*pKey)) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);
            break;
        case MBEDTLS_PK_ECKEY:
        case MBEDTLS_PK_ECDSA:
            pSrcECP = mbedtls_pk_ec(*pKey);
            pDstECP = mbedtls_pk_ec(pDst->privateKey);
#if MBEDTLS_BEFORE_V3
            CHK(mbedtls_ecp_group_copy(&pDstECP->grp, &pSrcECP->grp) == 0 && mbedtls_ecp_copy(&pDstECP->Q, &pSrcECP->Q) == 0 &&
                    mbedtls_mpi_copy(&pDstECP->d, &pSrcECP->d) == 0,
                STATUS_CERTIFICATE_GENERATION_FAILED);
#else
            CHK(mbedtls_ecp_group_copy(&pDstECP->MBEDTLS_PRIVATE(grp), &pSrcECP->MBEDTLS_PRIVATE(grp)) == 0 &&
                    mbedtls_ecp_copy(&pDstECP->MBEDTLS_PRIVATE(Q), &pSrcECP->MBEDTLS_PRIVATE(Q)) == 0 &&
                    mbedtls_mpi_copy(&pDstECP->MBEDTLS_PRIVATE(d), &pSrcECP->MBEDTLS_PRIVATE(d)) == 0,
                STATUS_CERTIFICATE_GENERATION_FAILED);
#endif
            break;
        default:
            CHK(FALSE, STATUS_CERTIFICATE_GENERATION_FAILED);
    }
#endif /* MBEDTLS_V4_OR_LATER */

CleanUp:

    if (STATUS_FAILED(retStatus) && initialized) {
        mbedtls_x509_crt_free(&pDst->cert);
        mbedtls_pk_free(&pDst->privateKey);
    }

    LEAVES();
    return retStatus;
}

#if !(defined(MBEDTLS_BIGNUM_C) && !defined(MBEDTLS_DEPRECATED_REMOVED))
int mbedtls_x509write_crt_set_serial(mbedtls_x509write_cert* ctx, const mbedtls_mpi* serial)
{
    int ret;
    size_t tmp_len;

    /* Ensure that the MPI value fits into the buffer */
    tmp_len = mbedtls_mpi_size(serial);
    if (tmp_len > MBEDTLS_X509_RFC5280_MAX_SERIAL_LEN) {
        return MBEDTLS_ERR_X509_BAD_INPUT_DATA;
    }

    ctx->MBEDTLS_PRIVATE(serial_len) = tmp_len;

    ret = mbedtls_mpi_write_binary(serial, ctx->MBEDTLS_PRIVATE(serial), tmp_len);
    if (ret != 0) {
        return ret;
    }

    return 0;
}
#endif // MBEDTLS_BIGNUM_C && !MBEDTLS_DEPRECATED_REMOVED

/**
 * createCertificateAndKey generates a new certificate and a key
 * If generateRSACertificate is true, RSA is going to be used for the key generation. Otherwise, ECDSA is going to be used.
 * certificateBits is only being used when generateRSACertificate is true.
 */
#if MBEDTLS_V4_OR_LATER
/* mbedTLS 4 drops the public mbedtls_pk_setup() + MBEDTLS_PK_* / mbedtls_rsa_gen_key /
 * mbedtls_ecp_gen_key / mbedtls_ctr_drbg_seed / mbedtls_x509write_crt_set_serial(mpi)
 * surface. Key material now lives behind PSA Crypto; the pk_context wraps a PSA key id
 * via mbedtls_pk_wrap_psa(). RNG for x509write_crt_der is taken from PSA's internal RNG. */
STATUS createCertificateAndKey(INT32 certificateBits, BOOL generateRSACertificate, mbedtls_x509_crt* pCert, mbedtls_pk_context* pKey)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL initialized = FALSE;
    PCHAR pCertBuf = NULL;
    CHAR notBeforeBuf[MBEDTLS_X509_RFC5280_UTC_TIME_LEN + 1], notAfterBuf[MBEDTLS_X509_RFC5280_UTC_TIME_LEN + 1];
    UINT64 now, notAfter;
    UINT32 written;
    INT32 len;
    mbedtls_x509write_cert* pWriteCert = NULL;
    BYTE certSn[DTLS_CERT_MAX_SERIAL_NUM_SIZE];
    psa_status_t psaStatus;
    psa_key_attributes_t keyAttr = PSA_KEY_ATTRIBUTES_INIT;
    mbedtls_svc_key_id_t keyId = MBEDTLS_SVC_KEY_ID_INIT;
    BOOL keyWrapped = FALSE;

    CHK(pCert != NULL && pKey != NULL, STATUS_NULL_ARG);
    CHK(NULL != (pCertBuf = (PCHAR) MEMALLOC(GENERATED_CERTIFICATE_MAX_SIZE)), STATUS_NOT_ENOUGH_MEMORY);
    CHK(NULL != (pWriteCert = (mbedtls_x509write_cert*) MEMALLOC(SIZEOF(mbedtls_x509write_cert))), STATUS_NOT_ENOUGH_MEMORY);
    CHK_STATUS(dtlsFillPseudoRandomBits(certSn, SIZEOF(certSn)));

    CHK((psaStatus = psa_crypto_init()) == PSA_SUCCESS, STATUS_CERTIFICATE_GENERATION_FAILED);

    mbedtls_x509write_crt_init(pWriteCert);
    mbedtls_x509_crt_init(pCert);
    mbedtls_pk_init(pKey);
    initialized = TRUE;

    /* SIGN_HASH + SIGN_MESSAGE covers both v3 prehash and v1.3 message-signing.
     * EXPORT is required so this key can be cloned into each DTLS session via
     * copyCertificateAndKey() -> mbedtls_pk_import_into_psa(): apps that
     * pre-generate a cert (createRtcCertificate) and pass it back in
     * RtcConfiguration hit that path, and without EXPORT the clone fails. */
    if (generateRSACertificate) {
        psa_set_key_type(&keyAttr, PSA_KEY_TYPE_RSA_KEY_PAIR);
        psa_set_key_bits(&keyAttr, (size_t) certificateBits);
        psa_set_key_usage_flags(&keyAttr, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_EXPORT);
        psa_set_key_algorithm(&keyAttr, PSA_ALG_RSA_PKCS1V15_SIGN(PSA_ALG_ANY_HASH));
    } else {
        psa_set_key_type(&keyAttr, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
        psa_set_key_bits(&keyAttr, 256);
        psa_set_key_usage_flags(&keyAttr, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_EXPORT);
        /* MBEDTLS_PK_ALG_ECDSA resolves to deterministic ECDSA when available
         * (the v4 default for TLS); set the enrollment alg to plain ECDSA so
         * the key matches both flavours during ssl_pick_cert. */
        psa_set_key_algorithm(&keyAttr, MBEDTLS_PK_ALG_ECDSA(PSA_ALG_ANY_HASH));
        psa_set_key_enrollment_algorithm(&keyAttr, PSA_ALG_ECDSA(PSA_ALG_ANY_HASH));
    }
    if ((psaStatus = psa_generate_key(&keyAttr, &keyId)) != PSA_SUCCESS) {
        DLOGE("psa_generate_key failed (status %d)", (int) psaStatus);
        CHK(FALSE, STATUS_CERTIFICATE_GENERATION_FAILED);
    }
    if (mbedtls_pk_wrap_psa(pKey, keyId) != 0) {
        DLOGE("mbedtls_pk_wrap_psa failed");
        CHK(FALSE, STATUS_CERTIFICATE_GENERATION_FAILED);
    }
    keyWrapped = TRUE; /* pKey now owns keyId; freeCertificateAndKey will destroy it */

    now = GETTIME();
    CHK(generateTimestampStr(now, "%Y%m%d%H%M%S", notBeforeBuf, SIZEOF(notBeforeBuf), &written) == STATUS_SUCCESS,
        STATUS_CERTIFICATE_GENERATION_FAILED);
    notAfter = now + GENERATED_CERTIFICATE_DAYS * HUNDREDS_OF_NANOS_IN_A_DAY;
    CHK(generateTimestampStr(notAfter, "%Y%m%d%H%M%S", notAfterBuf, SIZEOF(notAfterBuf), &written) == STATUS_SUCCESS,
        STATUS_CERTIFICATE_GENERATION_FAILED);

    CHK(mbedtls_x509write_crt_set_serial_raw(pWriteCert, certSn, SIZEOF(certSn)) == 0 &&
            mbedtls_x509write_crt_set_validity(pWriteCert, notBeforeBuf, notAfterBuf) == 0 &&
            mbedtls_x509write_crt_set_subject_name(pWriteCert, "O=" GENERATED_CERTIFICATE_NAME ",CN=" GENERATED_CERTIFICATE_NAME) == 0 &&
            mbedtls_x509write_crt_set_issuer_name(pWriteCert, "O=" GENERATED_CERTIFICATE_NAME ",CN=" GENERATED_CERTIFICATE_NAME) == 0,
        STATUS_CERTIFICATE_GENERATION_FAILED);
    mbedtls_x509write_crt_set_version(pWriteCert, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_subject_key(pWriteCert, pKey);
    mbedtls_x509write_crt_set_issuer_key(pWriteCert, pKey);
    /* SHA-1 is deprecated in v4; switch the self-signed cert digest to SHA-256. */
    mbedtls_x509write_crt_set_md_alg(pWriteCert, MBEDTLS_MD_SHA256);

    MEMSET(pCertBuf, 0, GENERATED_CERTIFICATE_MAX_SIZE);
    /* v4 mbedtls_x509write_crt_der takes (ctx, buf, size) only — no RNG callback. */
    len = mbedtls_x509write_crt_der(pWriteCert, (unsigned char*) pCertBuf, GENERATED_CERTIFICATE_MAX_SIZE);
    if (len < 0) {
        DLOGE("mbedtls_x509write_crt_der failed (ret %d)", (int) len);
        CHK(FALSE, STATUS_CERTIFICATE_GENERATION_FAILED);
    }

    CHK(mbedtls_x509_crt_parse_der(pCert, (PVOID) (pCertBuf + GENERATED_CERTIFICATE_MAX_SIZE - len), len) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);

CleanUp:
    if (initialized) {
        mbedtls_x509write_crt_free(pWriteCert);
        if (STATUS_FAILED(retStatus)) {
            if (!keyWrapped) {
                /* PSA key generated but not wrapped — destroy it manually. */
                (void) psa_destroy_key(keyId);
            }
            freeCertificateAndKey(pCert, pKey);
        }
    }
    SAFE_MEMFREE(pCertBuf);
    SAFE_MEMFREE(pWriteCert);
    LEAVES();
    return retStatus;
}
#else
STATUS createCertificateAndKey(INT32 certificateBits, BOOL generateRSACertificate, mbedtls_x509_crt* pCert, mbedtls_pk_context* pKey)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL initialized = FALSE;
    PCHAR pCertBuf = NULL;
    CHAR notBeforeBuf[MBEDTLS_X509_RFC5280_UTC_TIME_LEN + 1], notAfterBuf[MBEDTLS_X509_RFC5280_UTC_TIME_LEN + 1];
    UINT64 now, notAfter;
    UINT32 written;
    INT32 len;
    mbedtls_entropy_context* pEntropy = NULL;
    mbedtls_ctr_drbg_context* pCtrDrbg = NULL;
    mbedtls_mpi serial;
    mbedtls_x509write_cert* pWriteCert = NULL;
    BYTE certSn[DTLS_CERT_MAX_SERIAL_NUM_SIZE];

    CHK(pCert != NULL && pKey != NULL, STATUS_NULL_ARG);

    CHK(NULL != (pCertBuf = (PCHAR) MEMALLOC(GENERATED_CERTIFICATE_MAX_SIZE)), STATUS_NOT_ENOUGH_MEMORY);
    CHK(NULL != (pEntropy = (mbedtls_entropy_context*) MEMALLOC(SIZEOF(mbedtls_entropy_context))), STATUS_NOT_ENOUGH_MEMORY);
    CHK(NULL != (pCtrDrbg = (mbedtls_ctr_drbg_context*) MEMALLOC(SIZEOF(mbedtls_ctr_drbg_context))), STATUS_NOT_ENOUGH_MEMORY);
    CHK(NULL != (pWriteCert = (mbedtls_x509write_cert*) MEMALLOC(SIZEOF(mbedtls_x509write_cert))), STATUS_NOT_ENOUGH_MEMORY);
    CHK_STATUS(dtlsFillPseudoRandomBits(certSn, SIZEOF(certSn)));

    // initialize to sane values
    mbedtls_entropy_init(pEntropy);
    mbedtls_ctr_drbg_init(pCtrDrbg);
    mbedtls_mpi_init(&serial);
    mbedtls_x509write_crt_init(pWriteCert);
    mbedtls_x509_crt_init(pCert);
    mbedtls_pk_init(pKey);
    initialized = TRUE;
    CHK(mbedtls_ctr_drbg_seed(pCtrDrbg, mbedtls_entropy_func, pEntropy, NULL, 0) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);

    // generate a key
    if (generateRSACertificate) {
        CHK(mbedtls_pk_setup(pKey, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA)) == 0 &&
                mbedtls_rsa_gen_key(mbedtls_pk_rsa(*pKey), mbedtls_ctr_drbg_random, pCtrDrbg, certificateBits, KVS_RSA_F4) == 0,
            STATUS_CERTIFICATE_GENERATION_FAILED);
    } else {
        CHK(mbedtls_pk_setup(pKey, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) == 0 &&
                mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(*pKey), mbedtls_ctr_drbg_random, pCtrDrbg) == 0,
            STATUS_CERTIFICATE_GENERATION_FAILED);
    }

    // generate a new certificate
    CHK(mbedtls_mpi_read_binary(&serial, certSn, SIZEOF(certSn)) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);

    now = GETTIME();
    CHK(generateTimestampStr(now, "%Y%m%d%H%M%S", notBeforeBuf, SIZEOF(notBeforeBuf), &written) == STATUS_SUCCESS,
        STATUS_CERTIFICATE_GENERATION_FAILED);
    notAfter = now + GENERATED_CERTIFICATE_DAYS * HUNDREDS_OF_NANOS_IN_A_DAY;
    CHK(generateTimestampStr(notAfter, "%Y%m%d%H%M%S", notAfterBuf, SIZEOF(notAfterBuf), &written) == STATUS_SUCCESS,
        STATUS_CERTIFICATE_GENERATION_FAILED);

    CHK(mbedtls_x509write_crt_set_serial(pWriteCert, &serial) == 0 &&
            mbedtls_x509write_crt_set_validity(pWriteCert, notBeforeBuf, notAfterBuf) == 0 &&
            mbedtls_x509write_crt_set_subject_name(pWriteCert, "O=" GENERATED_CERTIFICATE_NAME ",CN=" GENERATED_CERTIFICATE_NAME) == 0 &&
            mbedtls_x509write_crt_set_issuer_name(pWriteCert, "O=" GENERATED_CERTIFICATE_NAME ",CN=" GENERATED_CERTIFICATE_NAME) == 0,
        STATUS_CERTIFICATE_GENERATION_FAILED);
    // void functions, it must succeed
    mbedtls_x509write_crt_set_version(pWriteCert, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_subject_key(pWriteCert, pKey);
    mbedtls_x509write_crt_set_issuer_key(pWriteCert, pKey);
    mbedtls_x509write_crt_set_md_alg(pWriteCert, MBEDTLS_MD_SHA1);

    MEMSET(pCertBuf, 0, GENERATED_CERTIFICATE_MAX_SIZE);
    len = mbedtls_x509write_crt_der(pWriteCert, (PVOID) pCertBuf, GENERATED_CERTIFICATE_MAX_SIZE, mbedtls_ctr_drbg_random, pCtrDrbg);
    CHK(len >= 0, STATUS_CERTIFICATE_GENERATION_FAILED);

    // mbedtls_x509write_crt_der starts writing from behind, so we need to use the return len
    // to figure out where the data actually starts:
    //
    //         -----------------------------------------
    //         |  padding      |       certificate     |
    //         -----------------------------------------
    //         ^               ^
    //       pCertBuf   pCertBuf + (SIZEOF(pCertBuf) - len)
    CHK(mbedtls_x509_crt_parse_der(pCert, (PVOID) (pCertBuf + GENERATED_CERTIFICATE_MAX_SIZE - len), len) == 0, STATUS_CERTIFICATE_GENERATION_FAILED);

CleanUp:
    if (initialized) {
        mbedtls_x509write_crt_free(pWriteCert);
        mbedtls_mpi_free(&serial);
        mbedtls_ctr_drbg_free(pCtrDrbg);
        mbedtls_entropy_free(pEntropy);

        if (STATUS_FAILED(retStatus)) {
            freeCertificateAndKey(pCert, pKey);
        }
    }
    SAFE_MEMFREE(pCertBuf);
    SAFE_MEMFREE(pEntropy);
    SAFE_MEMFREE(pCtrDrbg);
    SAFE_MEMFREE(pWriteCert);
    LEAVES();
    return retStatus;
}
#endif

STATUS freeCertificateAndKey(mbedtls_x509_crt* pCert, mbedtls_pk_context* pKey)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pCert != NULL && pKey != NULL, STATUS_NULL_ARG);

    mbedtls_x509_crt_free(pCert);
    mbedtls_pk_free(pKey);

CleanUp:

    LEAVES();
    return retStatus;
}

STATUS dtlsCertificateFingerprint(mbedtls_x509_crt* pCert, PCHAR pBuff)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BYTE fingerprint[MBEDTLS_MD_MAX_SIZE];
    INT32 sslRet, i, size;
    // const is not pure C, but mbedtls_md_info_from_type requires the param to be const
    const mbedtls_md_info_t* pMdInfo;

    CHK(pBuff != NULL, STATUS_NULL_ARG);

    pMdInfo = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    CHK(pMdInfo != NULL, STATUS_INTERNAL_ERROR);

    /* Go through the generic message-digest layer rather than the SHA-256 module
     * directly. */
    sslRet = mbedtls_md(pMdInfo, pCert->raw.p, pCert->raw.len, fingerprint);
    CHK(sslRet == 0, STATUS_INTERNAL_ERROR);

    size = mbedtls_md_get_size(pMdInfo);
    for (i = 0; i < size; i++) {
        SPRINTF(pBuff, "%.2X:", fingerprint[i]);
        pBuff += 3;
    }
    *(pBuff - 1) = '\0';

CleanUp:

    LEAVES();
    return retStatus;
}
