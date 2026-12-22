#define LOG_CLASS "DTLS_openssl"
#include "../Include_i.h"

// The key exchange groups by IANA id and OpenSSL NID
static const struct {
    UINT16 iana;
    INT32 nid;
} DTLS_OPENSSL_KEY_EXCHANGE_GROUPS[] = {
    {DTLS_KEY_EXCHANGE_GROUP_SECP256R1, NID_X9_62_prime256v1},
    {DTLS_KEY_EXCHANGE_GROUP_SECP384R1, NID_secp384r1},
    {DTLS_KEY_EXCHANGE_GROUP_SECP521R1, NID_secp521r1},
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
    {DTLS_KEY_EXCHANGE_GROUP_X25519, NID_X25519},
#endif
#if (OPENSSL_VERSION_NUMBER >= 0x10101000L)
    {DTLS_KEY_EXCHANGE_GROUP_X448, NID_X448},
#endif
};

// Maps the key exchange groups (IANA ids, ending at the first 0) to OpenSSL NIDs; a group this OpenSSL lacks fails with
// STATUS_INVALID_ARG
static STATUS dtlsKeyExchangeGroupNids(PUINT16 pGroups, PINT32 pNids, PUINT32 pCount)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 i, j;

    for (i = 0; i < MAX_DTLS_KEY_EXCHANGE_GROUPS && pGroups[i] != 0; i++) {
        for (j = 0; j < ARRAY_SIZE(DTLS_OPENSSL_KEY_EXCHANGE_GROUPS) && DTLS_OPENSSL_KEY_EXCHANGE_GROUPS[j].iana != pGroups[i]; j++) {
        }
        CHK_ERR(j < ARRAY_SIZE(DTLS_OPENSSL_KEY_EXCHANGE_GROUPS), STATUS_INVALID_ARG, "DTLS key exchange group %u is not in this OpenSSL",
                pGroups[i]);
        pNids[i] = DTLS_OPENSSL_KEY_EXCHANGE_GROUPS[j].nid;
    }
    *pCount = i;

CleanUp:
    return retStatus;
}

INT32 dtlsCertificateVerifyCallback(INT32 preverify_ok, X509_STORE_CTX* ctx)
{
    SSL* pSsl = NULL;
    PDtlsSession pDtlsSession = NULL;

    if (ctx != NULL) {
        pSsl = X509_STORE_CTX_get_ex_data(ctx, SSL_get_ex_data_X509_STORE_CTX_idx());
    }

    if (pSsl != NULL) {
        pDtlsSession = (PDtlsSession) SSL_get_app_data(pSsl);
    }

    if (pDtlsSession != NULL && pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER) {
        if (!preverify_ok) {
            ATOMIC_STORE_BOOL(&pDtlsSession->remoteCertVerificationFailed, TRUE);
        }

        return preverify_ok;
    }

    // Allow all certificates in the default peer DTLS path since identity is verified later via SDP fingerprint.
    return 1;
}

STATUS dtlsSessionConfigureStrictHostnameValidation(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    X509_VERIFY_PARAM* pVerifyParam = NULL;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    CHK(pDtlsSession->pExpectedServerHostname != NULL && pDtlsSession->pExpectedServerHostname[0] != '\0', STATUS_INVALID_ARG);

#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
    CHK(SSL_set1_host(pDtlsSession->pSsl, pDtlsSession->pExpectedServerHostname) == 1, STATUS_SSL_CTX_CREATION_FAILED);
#elif (OPENSSL_VERSION_NUMBER >= 0x10002000L)
    pVerifyParam = SSL_get0_param(pDtlsSession->pSsl);
    CHK(pVerifyParam != NULL, STATUS_SSL_CTX_CREATION_FAILED);
    CHK(X509_VERIFY_PARAM_set1_host(pVerifyParam, pDtlsSession->pExpectedServerHostname, 0) == 1, STATUS_SSL_CTX_CREATION_FAILED);
#else
    DLOGW("Strict DTLS server hostname validation for %s is not supported with OpenSSL versions older than 1.0.2",
          pDtlsSession->pExpectedServerHostname);
    CHK(FALSE, STATUS_NOT_IMPLEMENTED);
#endif

CleanUp:
    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionConfigureRemoteCertificateValidation(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    CHK(pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER, retStatus);
    CHK(pDtlsSession->pExpectedServerHostname != NULL && pDtlsSession->pExpectedServerHostname[0] != '\0', STATUS_INVALID_ARG);
    DLOGD("Configuring strict DTLS server certificate validation for %s using CA bundle %s", pDtlsSession->pExpectedServerHostname, KVS_CA_CERT_PATH);
    CHK(SSL_CTX_load_verify_locations(pDtlsSession->pSslCtx, KVS_CA_CERT_PATH, NULL) == 1, STATUS_SSL_CTX_CREATION_FAILED);
    CHK(SSL_set_tlsext_host_name(pDtlsSession->pSsl, pDtlsSession->pExpectedServerHostname) == 1, STATUS_SSL_CTX_CREATION_FAILED);
    CHK_STATUS(dtlsSessionConfigureStrictHostnameValidation(pDtlsSession));

CleanUp:
    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionCheckRemoteCertificateVerification(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    X509* pRemoteCertificate = NULL;
    LONG verifyResult = X509_V_OK;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    CHK(pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER, retStatus);
    verifyResult = SSL_get_verify_result(pDtlsSession->pSsl);
    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->remoteCertVerificationFailed), STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);
    CHK((pRemoteCertificate = KVS_SSL_GET_PEER_CERTIFICATE(pDtlsSession->pSsl)) != NULL, STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);
    CHK(verifyResult == X509_V_OK, STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);
    DLOGD("DTLS strict server certificate verification passed for %s using CA bundle %s", pDtlsSession->pExpectedServerHostname, KVS_CA_CERT_PATH);

CleanUp:
    if (pRemoteCertificate != NULL) {
        X509_free(pRemoteCertificate);
    }

    if (retStatus == STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED && pDtlsSession != NULL &&
        pDtlsSession->validationMode == DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER) {
        DLOGW("DTLS strict server certificate verification failed for %s. OpenSSL verify result: %ld",
              pDtlsSession->pExpectedServerHostname != NULL ? pDtlsSession->pExpectedServerHostname : "(null)", verifyResult);
    }

    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

VOID acquireDtlsSession(PDtlsSession pDtlsSession)
{
    if (pDtlsSession != NULL) {
        ATOMIC_INCREMENT(&pDtlsSession->objRefCount);
    }
}

VOID releaseDtlsSession(PDtlsSession pDtlsSession)
{
    if (pDtlsSession != NULL) {
        ATOMIC_DECREMENT(&pDtlsSession->objRefCount);
    }
}

STATUS dtlsCertificateFingerprint(X509* pCertificate, PCHAR pBuff)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BYTE fingerprint[EVP_MAX_MD_SIZE];
    UINT32 size, i;

    CHK(X509_digest(pCertificate, EVP_sha256(), fingerprint, &size) != 0, STATUS_INTERNAL_ERROR);
    for (i = 0; i < size; i++) {
        SPRINTF(pBuff, "%.2X:", fingerprint[i]);
        pBuff += 3;
    }
    *(pBuff - 1) = '\0';

CleanUp:

    LEAVES();
    return retStatus;
}

// OpenSSL's initial DTLS retransmission timeout, which starts over when a SPED retransmission hold is released
#define DTLS_RETRANSMIT_RESUME_DELAY (1 * HUNDREDS_OF_NANOS_IN_A_SECOND)

#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
// SPED: each DTLS packet goes out on its own, as OpenSSL writes it, so that it fits a STUN attribute. The memory BIO
// used otherwise hands out the packets of a flight merged.
static int dtlsSessionSpedBioWrite(BIO* pBio, const char* pData, int dataLen)
{
    PDtlsSession pDtlsSession = (PDtlsSession) BIO_get_data(pBio);

    if (pDtlsSession == NULL || pData == NULL || dataLen <= 0) {
        return -1;
    }
    if (pDtlsSession->driveInHandshake) {
        if (pDtlsSession->flightPacketCount == 0) {
            pDtlsSession->flightFirstSeq = dtlsPacketHandshakeSeq((PBYTE) pData, (UINT32) dataLen);
        }
        pDtlsSession->flightPacketCount++;
    }
    pDtlsSession->dtlsSessionCallbacks.outboundPacketFn(pDtlsSession->dtlsSessionCallbacks.outBoundPacketFnCustomData, (PBYTE) pData,
                                                        (UINT32) dataLen);
    return dataLen;
}

static long dtlsSessionSpedBioCtrl(BIO* pBio, int cmd, long num, void* ptr)
{
    UNUSED_PARAM(pBio);
    UNUSED_PARAM(num);
    UNUSED_PARAM(ptr);
    // Nothing is buffered, so a flush has nothing to do; nothing else is supported
    return cmd == BIO_CTRL_FLUSH ? 1 : 0;
}

static int dtlsSessionSpedBioCreate(BIO* pBio)
{
    BIO_set_init(pBio, 1);
    return 1;
}

// AWS-LC has no public once-init for a shared method, so each session has its own
static BIO_METHOD* dtlsSessionCreateSpedBioMethod(VOID)
{
    BIO_METHOD* pMethod = BIO_meth_new(BIO_TYPE_SOURCE_SINK, "kvs-dtls-sped");

    if (pMethod != NULL &&
        (BIO_meth_set_write(pMethod, dtlsSessionSpedBioWrite) != 1 || BIO_meth_set_ctrl(pMethod, dtlsSessionSpedBioCtrl) != 1 ||
         BIO_meth_set_create(pMethod, dtlsSessionSpedBioCreate) != 1)) {
        BIO_meth_free(pMethod);
        pMethod = NULL;
    }
    return pMethod;
}
#endif

// SPED: what one drive of the handshake (its start, a packet of the peer, a timeout) sends is a flight
VOID dtlsSessionBeginDrive(PDtlsSession pDtlsSession)
{
    pDtlsSession->flightPacketCount = 0;
    pDtlsSession->driveInHandshake = pDtlsSession->spedEnabled && !SSL_is_init_finished(pDtlsSession->pSsl);
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
    pDtlsSession->driveHandshakeState = (INT32) SSL_get_state(pDtlsSession->pSsl);
#endif
}

VOID dtlsSessionEndDrive(PDtlsSession pDtlsSession, BOOL timeout)
{
    BOOL retransmission = timeout;

    if (pDtlsSession->driveInHandshake && pDtlsSession->flightPacketCount > 0 && pDtlsSession->dtlsSessionCallbacks.handshakeFlightFn != NULL) {
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
        // Without progress in the handshake it was the previous flight again
        retransmission =
            dtlsSessionFlightRepeats(pDtlsSession, (INT32) SSL_get_state(pDtlsSession->pSsl) == pDtlsSession->driveHandshakeState) || retransmission;
#endif
        pDtlsSession->dtlsSessionCallbacks.handshakeFlightFn(pDtlsSession->dtlsSessionCallbacks.handshakeFlightFnCustomData, retransmission);
    }
    pDtlsSession->driveInHandshake = FALSE;
    pDtlsSession->flightPacketCount = 0;
    // The smaller SPED MTU is for the handshake only; application data uses the full one
    if (pDtlsSession->spedEnabled && !pDtlsSession->spedMtuRestored && SSL_is_init_finished(pDtlsSession->pSsl)) {
        SSL_set_mtu(pDtlsSession->pSsl, DEFAULT_MTU_SIZE_BYTES);
        pDtlsSession->spedMtuRestored = TRUE;
    }
}

STATUS dtlsTransmissionTimerCallback(UINT32 timerID, UINT64 currentTime, UINT64 customData)
{
    UNUSED_PARAM(timerID);
    UNUSED_PARAM(currentTime);
    STATUS retStatus = STATUS_SUCCESS;
    PDtlsSession pDtlsSession = (PDtlsSession) customData;
    BOOL locked = FALSE;
    struct timeval timeout;
    UINT64 timeoutValDefaultTimeUnit = 0;
    LONG dtlsTimeoutRet = 0;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    MEMSET(&timeout, 0x00, SIZEOF(struct timeval));

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    if (ATOMIC_LOAD_BOOL(&pDtlsSession->remoteCertVerificationFailed)) {
        DLOGW("DTLS strict server certificate verification failed for %s during timer-driven handshake processing",
              pDtlsSession->pExpectedServerHostname != NULL ? pDtlsSession->pExpectedServerHostname : "(null)");
        CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_FAILED));
        CHK(FALSE, STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);
    }

    if (SSL_is_init_finished(pDtlsSession->pSsl)) {
        CHK_STATUS(dtlsSessionCheckRemoteCertificateVerification(pDtlsSession));
        CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTED));
        ATOMIC_STORE_BOOL(&pDtlsSession->sslInitFinished, TRUE);
        CHK(FALSE, STATUS_TIMER_QUEUE_STOP_SCHEDULING);
    }

    /* In case we need to initiate the handshake */
    CHK_STATUS(dtlsCheckOutgoingDataBuffer(pDtlsSession));

    // SPED: whoever carries the handshake retransmits it meanwhile, and after a hold a full interval passes first
    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->retransmitHold) && GETTIME() >= pDtlsSession->retransmitResumeTime, retStatus);

    /* https://commondatastorage.googleapis.com/chromium-boringssl-docs/ssl.h.html#DTLSv1_get_timeout */
    dtlsTimeoutRet = DTLSv1_get_timeout(pDtlsSession->pSsl, &timeout);
    if (dtlsTimeoutRet == 0) {
        /* try again on next iteration */
        CHK(FALSE, retStatus);
    } else if (dtlsTimeoutRet < 0) {
        CHK_ERR(FALSE, STATUS_TIMER_QUEUE_STOP_SCHEDULING, "DTLS handshake timed out too many times. Terminating dtls session timer.");
    }

    timeoutValDefaultTimeUnit =
        (UINT64) timeout.tv_sec * HUNDREDS_OF_NANOS_IN_A_SECOND + (UINT64) timeout.tv_usec * HUNDREDS_OF_NANOS_IN_A_MICROSECOND;

    if (timeoutValDefaultTimeUnit == 0) {
        DLOGD("DTLS handshake timeout event, retransmit");
        /* Retransmit the packet */
        dtlsSessionBeginDrive(pDtlsSession);
        DTLSv1_handle_timeout(pDtlsSession->pSsl);
        dtlsSessionEndDrive(pDtlsSession, TRUE);
        CHK_STATUS(dtlsCheckOutgoingDataBuffer(pDtlsSession));
    }

CleanUp:

    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    return retStatus;
}

#ifdef KVS_USE_AWS_LC
/*
 * In an AWS-LC FIPS build, EVP_PKEY_keygen generates the key with the
 * FIPS-approved EC_KEY_generate_key_fips or RSA_generate_key_fips. The FIPS
 * security policy lists EC_KEY_generate_key and RSA_generate_key_ex as not
 * approved. RSA_generate_key_fips accepts only RSA sizes of 2048 bits or more
 * that are a multiple of 128. In a non-FIPS build, EVP_PKEY_keygen calls
 * EC_KEY_generate_key or RSA_generate_key_ex.
 */
STATUS awsLcGenerateCertificateKey(INT32 certificateBits, BOOL generateRSACertificate, EVP_PKEY** ppPkey)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    EVP_PKEY_CTX* pKeyCtx = NULL;
    EVP_PKEY* pPkey = NULL;

    CHK(ppPkey != NULL, STATUS_NULL_ARG);
    CHK((pKeyCtx = EVP_PKEY_CTX_new_id(generateRSACertificate ? EVP_PKEY_RSA : EVP_PKEY_EC, NULL)) != NULL, STATUS_CERTIFICATE_GENERATION_FAILED);
    CHK(EVP_PKEY_keygen_init(pKeyCtx) == 1, STATUS_CERTIFICATE_GENERATION_FAILED);
    if (generateRSACertificate) {
        CHK(EVP_PKEY_CTX_set_rsa_keygen_bits(pKeyCtx, certificateBits) == 1, STATUS_CERTIFICATE_GENERATION_FAILED);
    } else {
        CHK(EVP_PKEY_CTX_set_ec_paramgen_curve_nid(pKeyCtx, NID_X9_62_prime256v1) == 1, STATUS_CERTIFICATE_GENERATION_FAILED);
    }
    CHK_ERR(EVP_PKEY_keygen(pKeyCtx, &pPkey) == 1, STATUS_CERTIFICATE_GENERATION_FAILED, "Certificate key generation failed (RSA: %d, bits: %d)",
            generateRSACertificate, certificateBits);

    *ppPkey = pPkey;
    pPkey = NULL;

CleanUp:
    if (pPkey != NULL) {
        EVP_PKEY_free(pPkey);
    }
    if (pKeyCtx != NULL) {
        EVP_PKEY_CTX_free(pKeyCtx);
    }

    LEAVES();
    return retStatus;
}
#endif

STATUS createCertificateAndKey(INT32 certificateBits, BOOL generateRSACertificate, X509** ppCert, EVP_PKEY** ppPkey)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    X509_NAME* pX509Name = NULL;
    UINT64 certSn;

    CHK(ppCert != NULL && ppPkey != NULL, STATUS_NULL_ARG);
    CHK_STATUS(dtlsFillPseudoRandomBits((PBYTE) &certSn, SIZEOF(UINT64)));

#if defined(KVS_USE_AWS_LC)
    CHK_STATUS(awsLcGenerateCertificateKey(certificateBits, generateRSACertificate, ppPkey));
#elif OPENSSL_VERSION_NUMBER >= 0x30000000L
    /* OpenSSL 3.x: use EVP_PKEY_Q_keygen for key generation */
    if (generateRSACertificate) {
        *ppPkey = EVP_PKEY_Q_keygen(NULL, NULL, "RSA", (size_t) certificateBits);
    } else {
        *ppPkey = EVP_PKEY_Q_keygen(NULL, NULL, "EC", "prime256v1");
    }
    CHK(*ppPkey != NULL, STATUS_CERTIFICATE_GENERATION_FAILED);
#else
    /* OpenSSL 1.1.x: use legacy RSA/EC_KEY APIs */
    {
        BIGNUM* pBne = NULL;
        RSA* pRsa = NULL;
        EC_KEY* eccKey = NULL;
        UINT32 eccGroup = 0;

        CHK((*ppPkey = EVP_PKEY_new()) != NULL, STATUS_CERTIFICATE_GENERATION_FAILED);

        if (generateRSACertificate) {
            CHK((pBne = BN_new()) != NULL, STATUS_CERTIFICATE_GENERATION_FAILED);
            CHK(BN_set_word(pBne, KVS_RSA_F4) != 0, STATUS_CERTIFICATE_GENERATION_FAILED);
            CHK((pRsa = RSA_new()) != NULL, STATUS_CERTIFICATE_GENERATION_FAILED);
            CHK(RSA_generate_key_ex(pRsa, certificateBits, pBne, NULL) != 0, STATUS_CERTIFICATE_GENERATION_FAILED);
            CHK((EVP_PKEY_assign_RSA(*ppPkey, pRsa)) != 0, STATUS_CERTIFICATE_GENERATION_FAILED);
            pRsa = NULL; /* ownership transferred to pPkey */
        } else {
            CHK((eccGroup = OBJ_txt2nid("prime256v1")) != NID_undef, STATUS_CERTIFICATE_GENERATION_FAILED);
            CHK((eccKey = EC_KEY_new_by_curve_name(eccGroup)) != NULL, STATUS_CERTIFICATE_GENERATION_FAILED);
            EC_KEY_set_asn1_flag(eccKey, OPENSSL_EC_NAMED_CURVE);
            CHK(EC_KEY_generate_key(eccKey) != 0, STATUS_CERTIFICATE_GENERATION_FAILED);
            CHK(EVP_PKEY_assign_EC_KEY(*ppPkey, eccKey) != 0, STATUS_CERTIFICATE_GENERATION_FAILED);
        }

        if (pBne != NULL) {
            BN_free(pBne);
        }
        if (STATUS_FAILED(retStatus) && pRsa != NULL) {
            RSA_free(pRsa);
        }
    }
#endif

    CHK((*ppCert = X509_new()) != NULL, STATUS_CERTIFICATE_GENERATION_FAILED);
    X509_set_version(*ppCert, 2);
    ASN1_INTEGER_set_uint64(X509_get_serialNumber(*ppCert), certSn);
    X509_gmtime_adj(X509_getm_notBefore(*ppCert), -1 * GENERATED_CERTIFICATE_DAYS * SECONDS_IN_A_DAY);
    X509_gmtime_adj(X509_getm_notAfter(*ppCert), GENERATED_CERTIFICATE_DAYS * SECONDS_IN_A_DAY);
    CHK(X509_set_pubkey(*ppCert, *ppPkey) != 0, STATUS_CERTIFICATE_GENERATION_FAILED);

    CHK((pX509Name = X509_get_subject_name(*ppCert)) != NULL, STATUS_CERTIFICATE_GENERATION_FAILED);
    X509_NAME_add_entry_by_txt(pX509Name, "O", MBSTRING_ASC, (PUINT8) GENERATED_CERTIFICATE_NAME, -1, -1, 0);
    X509_NAME_add_entry_by_txt(pX509Name, "CN", MBSTRING_ASC, (PUINT8) GENERATED_CERTIFICATE_NAME, -1, -1, 0);

    CHK(X509_set_issuer_name(*ppCert, pX509Name) != 0, STATUS_CERTIFICATE_GENERATION_FAILED);
    /* FIPS does not approve SHA-1 signatures. Peers identify this certificate by
     * its SDP fingerprint, not by this signature. */
    CHK(X509_sign(*ppCert, *ppPkey, EVP_sha256()) != 0, STATUS_CERTIFICATE_GENERATION_FAILED);

CleanUp:
    if (STATUS_FAILED(retStatus)) {
        freeCertificateAndKey(ppCert, ppPkey);
    }

    LEAVES();
    return retStatus;
}

STATUS createSslCtx(PDtlsSessionCertificateInfo pCertificates, UINT32 certCount, SSL_CTX** ppSslCtx)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    SSL_CTX* pSslCtx = NULL;
    EC_KEY* pEcKey = NULL;
    UINT32 i;

    CHK(pCertificates != NULL && ppSslCtx != NULL, STATUS_NULL_ARG);
    CHK(certCount > 0, STATUS_INTERNAL_ERROR);

    // Version less than 1.0.2
#if (OPENSSL_VERSION_NUMBER < 0x10002000L)
    EC_KEY* ecdh = NULL;
#endif

    // Version greater than or equal to 1.1.0
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
    pSslCtx = SSL_CTX_new(DTLS_method());

    // Version greater than or equal to 1.0.1
#elif (OPENSSL_VERSION_NUMBER >= 0x10001000L)
    pSslCtx = SSL_CTX_new(DTLSv1_method());
#else
#error "Unsupported OpenSSL Version"
#endif

    CHK(pSslCtx != NULL, STATUS_SSL_CTX_CREATION_FAILED);

    // Version greater than or equal to 1.0.2
#if (OPENSSL_VERSION_NUMBER >= 0x10002000L) && (OPENSSL_VERSION_NUMBER < 0x30000000L)
    SSL_CTX_set_ecdh_auto(pSslCtx, TRUE);
#elif (OPENSSL_VERSION_NUMBER < 0x10002000L)
    CHK((ecdh = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1)) != NULL, STATUS_SSL_CTX_CREATION_FAILED);
    CHK(SSL_CTX_set_tmp_ecdh(pSslCtx, ecdh) == 1, STATUS_SSL_CTX_CREATION_FAILED);
#endif
    // On OpenSSL 3.x, ECDH is always auto-negotiated — no call needed.

    SSL_CTX_set_verify(pSslCtx, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, dtlsCertificateVerifyCallback);
    CHK(SSL_CTX_set_tlsext_use_srtp(pSslCtx, "SRTP_AES128_CM_SHA1_32:SRTP_AES128_CM_SHA1_80") == 0, STATUS_SSL_CTX_CREATION_FAILED);

    for (i = 0; i < certCount; i++) {
        CHK(SSL_CTX_use_certificate(pSslCtx, pCertificates[i].pCert) == 1, STATUS_SSL_CTX_CREATION_FAILED);
        CHK(SSL_CTX_use_PrivateKey(pSslCtx, pCertificates[i].pKey) == 1 || SSL_CTX_check_private_key(pSslCtx) == 1, STATUS_SSL_CTX_CREATION_FAILED);
    }

    CHK(SSL_CTX_set_cipher_list(pSslCtx, "HIGH:!aNULL:!MD5:!RC4") == 1, STATUS_SSL_CTX_CREATION_FAILED);
    *ppSslCtx = pSslCtx;

CleanUp:
    if (STATUS_FAILED(retStatus) && pSslCtx != NULL) {
        SSL_CTX_free(pSslCtx);
    }

    if (pEcKey != NULL) {
        EC_KEY_free(pEcKey);
    }

    LEAVES();
    return retStatus;
}

STATUS createSsl(SSL_CTX* pSslCtx, SSL** ppSsl)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BIO *pReadBIO = NULL, *pWriteBIO = NULL;
    SSL* pSsl = NULL;
    BOOL freeBios = TRUE;

    CHK(pSslCtx != NULL && ppSsl != NULL, STATUS_NULL_ARG);

    CHK((pSsl = SSL_new(pSslCtx)) != NULL, STATUS_SSL_CTX_CREATION_FAILED);
    CHK((pReadBIO = BIO_new(BIO_s_mem())) != NULL, STATUS_SSL_CTX_CREATION_FAILED);
    CHK((pWriteBIO = BIO_new(BIO_s_mem())) != NULL, STATUS_SSL_CTX_CREATION_FAILED);

    BIO_set_mem_eof_return(pReadBIO, -1);
    BIO_set_mem_eof_return(pWriteBIO, -1);
    SSL_set_bio(pSsl, pReadBIO, pWriteBIO);
    freeBios = FALSE;

    *ppSsl = pSsl;

CleanUp:
    if (STATUS_FAILED(retStatus)) {
        if (pSsl != NULL) {
            SSL_free(pSsl);
        }
        if (freeBios && pReadBIO != NULL) {
            BIO_free(pReadBIO);
        }
        if (freeBios && pWriteBIO != NULL) {
            BIO_free(pWriteBIO);
        }
    }

    return STATUS_SUCCESS;
}

STATUS freeCertificateAndKey(X509** ppCert, EVP_PKEY** ppPkey)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    CHK(ppCert != NULL && ppPkey != NULL, STATUS_NULL_ARG);

    if (*ppCert != NULL) {
        X509_free(*ppCert);
    }
    if (*ppPkey != NULL) {
        EVP_PKEY_free(*ppPkey);
    }

    *ppCert = NULL;
    *ppPkey = NULL;

CleanUp:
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
    UINT32 i, certCount;
    UINT64 startTimeInMacro = 0;
    BOOL acquired = FALSE;
    DtlsSessionCertificateInfo certInfos[MAX_RTCCONFIGURATION_CERTIFICATES];
    INT32 groupNids[MAX_DTLS_KEY_EXCHANGE_GROUPS];
    UINT32 groupCount = 0;
    MEMSET(certInfos, 0x00, SIZEOF(certInfos));

    CHK(ppDtlsSession != NULL, STATUS_NULL_ARG);
    CHK_STATUS(dtlsValidateRtcCertificates(pRtcCertificates, &certCount));
    // Checked before anything is allocated, so a list this OpenSSL cannot use fails at once
    if (pDtlsSessionOptions != NULL) {
        CHK_STATUS(dtlsKeyExchangeGroupNids(pDtlsSessionOptions->keyExchangeGroups, groupNids, &groupCount));
    }

    pDtlsSession = MEMCALLOC(SIZEOF(DtlsSession), 1);
    acquireDtlsSession(pDtlsSession);
    acquired = TRUE;
    CHK(pDtlsSession != NULL, STATUS_NOT_ENOUGH_MEMORY);

    pDtlsSession->timerQueueHandle = timerQueueHandle;
    pDtlsSession->timerId = MAX_UINT32;
    pDtlsSession->sslLock = MUTEX_CREATE(TRUE);
    pDtlsSession->state = RTC_DTLS_TRANSPORT_STATE_NEW;
    pDtlsSession->handshakeState = DTLS_STATE_HANDSHAKE_NEW;
    pDtlsSession->receivePacketCvar = CVAR_CREATE();
    ATOMIC_STORE_BOOL(&pDtlsSession->isStarted, FALSE);
    ATOMIC_STORE_BOOL(&pDtlsSession->sslInitFinished, FALSE);
    ATOMIC_STORE_BOOL(&pDtlsSession->remoteCertVerificationFailed, FALSE);

    pDtlsSession->dtlsSessionCallbacks = *pDtlsSessionCallbacks;
    CHK_STATUS(dtlsSessionCopyOptions(pDtlsSession, pDtlsSessionOptions));

    if (certificateBits == 0) {
        certificateBits = GENERATED_CERTIFICATE_BITS;
    }

    if (certCount == 0) {
        PROFILE_CALL(CHK_STATUS(createCertificateAndKey(certificateBits, generateRSACertificate, &certInfos[0].pCert, &certInfos[0].pKey)),
                     "Certificate creation time");
        certInfos[0].created = TRUE;
        pDtlsSession->certificateCount = 1;
    } else {
        pDtlsSession->certificateCount = certCount;
        for (i = 0; i < certCount; i++) {
            certInfos[i].pCert = (X509*) pRtcCertificates[i].pCertificate;
            certInfos[i].pKey = (EVP_PKEY*) pRtcCertificates[i].pPrivateKey;
            certInfos[i].created = FALSE;
        }
    }

    PROFILE_CALL(CHK_STATUS(createSslCtx(certInfos, pDtlsSession->certificateCount, &pDtlsSession->pSslCtx)), "Create SSL Context");
    PROFILE_CALL(CHK_STATUS(createSsl(pDtlsSession->pSslCtx, &pDtlsSession->pSsl)), "Create SSL session");
    SSL_set_app_data(pDtlsSession->pSsl, pDtlsSession);
    if (groupCount > 0) {
        CHK_ERR(SSL_set1_groups(pDtlsSession->pSsl, groupNids, groupCount) == 1, STATUS_INVALID_ARG, "OpenSSL rejected the DTLS key exchange groups");
    }
    CHK_STATUS(dtlsSessionConfigureRemoteCertificateValidation(pDtlsSession));

    // Generate and store the certificate fingerprints
    CHK_STATUS(dtlsGenerateCertificateFingerprints(pDtlsSession, certInfos));

    *ppDtlsSession = pDtlsSession;

CleanUp:

    CHK_LOG_ERR(retStatus);

    // Free the created cert and private key
    for (i = 0; i < MAX_RTCCONFIGURATION_CERTIFICATES; i++) {
        if (certInfos[i].created) {
            freeCertificateAndKey(&certInfos[i].pCert, &certInfos[i].pKey);
        }
    }

    // Release before a free on failure: freeDtlsSession() waits for the reference count to drop to 0
    if (acquired) {
        releaseDtlsSession(pDtlsSession);
    }

    if (STATUS_FAILED(retStatus)) {
        freeDtlsSession(&pDtlsSession);
    }
    LEAVES();
    return retStatus;
}

STATUS dtlsGenerateCertificateFingerprints(PDtlsSession pDtlsSession, PDtlsSessionCertificateInfo pDtlsSessionCertificateInfo)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 i;

    CHK(pDtlsSession != NULL && pDtlsSessionCertificateInfo != NULL, STATUS_NULL_ARG);

    for (i = 0; i < pDtlsSession->certificateCount; i++) {
        CHK_STATUS(dtlsCertificateFingerprint(pDtlsSessionCertificateInfo[i].pCert, pDtlsSession->certFingerprints[i]));
    }

CleanUp:

    LEAVES();
    return retStatus;
}

STATUS beginHandshakeProcess(PDtlsSession pDtlsSession, BOOL isServer, PINT32 sslRet)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isStarted), retStatus);

    CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTING));

    /* Need to set isStarted to TRUE after acquiring the lock to make sure dtlsSessionProcessPacket
     * dont proceed before dtlsSessionStart finish */
    ATOMIC_STORE_BOOL(&pDtlsSession->isStarted, TRUE);

    if (isServer) {
        SSL_set_accept_state(pDtlsSession->pSsl);
    } else {
        SSL_set_connect_state(pDtlsSession->pSsl);
    }

    if (!isServer) {
        pDtlsSession->dtlsSessionStartTime = GETTIME();
    }
    // A server answers a ClientHello that came before the start; a client drops it
    if (pDtlsSession->pEarlyClientHello != NULL) {
        if (!isServer) {
            DLOGW("Dropping a ClientHello that arrived before the start: this session is the DTLS client, and so may be the peer");
        } else if (BIO_write(SSL_get_rbio(pDtlsSession->pSsl), pDtlsSession->pEarlyClientHello, (INT32) pDtlsSession->earlyClientHelloLen) <= 0) {
            DLOGW("Failed to pass the early ClientHello to OpenSSL");
        }
        SAFE_MEMFREE(pDtlsSession->pEarlyClientHello);
        pDtlsSession->earlyClientHelloLen = 0;
    }
    dtlsSessionBeginDrive(pDtlsSession);
    *sslRet = SSL_do_handshake(pDtlsSession->pSsl);
    dtlsSessionEndDrive(pDtlsSession, FALSE);
CleanUp:
    CHK_LOG_ERR(retStatus);
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionStart(PDtlsSession pDtlsSession, BOOL isServer)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;
    INT32 sslRet = 1, sslErr;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    ERR_clear_error();
    CHK_STATUS(beginHandshakeProcess(pDtlsSession, isServer, &sslRet));
    // A server's first step works on an early ClientHello and can fail, e.g. without a shared cipher
    if (sslRet <= 0) {
        LOG_OPENSSL_ERROR("SSL_do_handshake");
    }
    pDtlsSession->dtlsSessionStartTime = GETTIME();
    // A client sends its ClientHello right away rather than on the first timer tick
    CHK_STATUS(dtlsCheckOutgoingDataBuffer(pDtlsSession));
    CHK_STATUS(timerQueueAddTimer(pDtlsSession->timerQueueHandle, DTLS_TRANSMISSION_INTERVAL, DTLS_TRANSMISSION_INTERVAL,
                                  dtlsTransmissionTimerCallback, (UINT64) pDtlsSession, &pDtlsSession->timerId));
CleanUp:
    CHK_LOG_ERR(retStatus);
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}

// SPED needs one DTLS packet per write, which the per-datagram BIO of dtlsSessionEnableSped() gives from OpenSSL 1.1.0 on
BOOL dtlsSpedSupported()
{
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
    return TRUE;
#else
    return FALSE;
#endif
}

STATUS dtlsSessionEnableSped(PDtlsSession pDtlsSession)
{
    STATUS retStatus = STATUS_SUCCESS;
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
    BOOL locked = FALSE;
    BIO* pBio = NULL;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;
    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isStarted), STATUS_INVALID_OPERATION);
    CHK(!pDtlsSession->spedEnabled, retStatus);

    // Freed with the session; a retry after a failure below reuses it
    CHK(pDtlsSession->pSpedBioMethod != NULL || (pDtlsSession->pSpedBioMethod = dtlsSessionCreateSpedBioMethod()) != NULL, STATUS_NOT_ENOUGH_MEMORY);
    CHK((pBio = BIO_new(pDtlsSession->pSpedBioMethod)) != NULL, STATUS_NOT_ENOUGH_MEMORY);
    BIO_set_data(pBio, pDtlsSession);
    SSL_set_options(pDtlsSession->pSsl, SSL_OP_NO_QUERY_MTU);
    // Returns the MTU set, 0 if it is too small
    if (SSL_set_mtu(pDtlsSession->pSsl, DTLS_SPED_MTU_SIZE_BYTES) <= 0) {
        SSL_clear_options(pDtlsSession->pSsl, SSL_OP_NO_QUERY_MTU);
        CHK(FALSE, STATUS_INTERNAL_ERROR);
    }
    // Last, so that a failure leaves the session as it was. The memory BIO this replaces is freed.
    SSL_set0_wbio(pDtlsSession->pSsl, pBio);
    pBio = NULL;
    pDtlsSession->spedEnabled = TRUE;

CleanUp:
    if (pBio != NULL) {
        BIO_free(pBio);
    }
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
#else
    // SPED needs each DTLS packet on its own: OpenSSL before 1.1.0 lacks the BIO API for it
    UNUSED_PARAM(pDtlsSession);
    retStatus = STATUS_NOT_IMPLEMENTED;
#endif

    return retStatus;
}

STATUS dtlsSessionSetRetransmitHold(PDtlsSession pDtlsSession, BOOL hold)
{
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pDtlsSession->sslLock);
    if (ATOMIC_EXCHANGE_BOOL(&pDtlsSession->retransmitHold, hold) && !hold) {
        // A full retransmission interval from now, not from when the flight was first sent
        pDtlsSession->retransmitResumeTime = GETTIME() + DTLS_RETRANSMIT_RESUME_DELAY;
    }
    MUTEX_UNLOCK(pDtlsSession->sslLock);

CleanUp:
    return retStatus;
}

STATUS dtlsSessionHandshakeInThread(PDtlsSession pDtlsSession, BOOL isServer)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;
    INT32 sslRet, sslErr;
    struct timeval timeout;
    int dtlsTimeoutRet = 0, dtlsHandleTimeoutRet = 0;
    BOOL firstMsg = TRUE;
    UINT64 waitTime = 1 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    BOOL dtlsHandshakeErrored = FALSE;
    BOOL timedOut = FALSE;
    MEMSET(&timeout, 0x00, SIZEOF(struct timeval));

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isCleanUp), STATUS_DTLS_SESSION_ALREADY_FREED);
    CHK_STATUS(beginHandshakeProcess(pDtlsSession, isServer, &sslRet));
    while (!(ATOMIC_LOAD_BOOL(&pDtlsSession->sslInitFinished)) && !dtlsHandshakeErrored && !(ATOMIC_LOAD_BOOL(&pDtlsSession->isCleanUp))) {
        switch (pDtlsSession->handshakeState) {
            case DTLS_STATE_HANDSHAKE_NEW:
                if (sslRet <= 0) {
                    sslErr = SSL_get_error(pDtlsSession->pSsl, sslRet);
                    if (sslErr == SSL_ERROR_WANT_READ || sslErr == SSL_ERROR_WANT_WRITE) {
                        // If OpenSSL wants to read or write, it's an indication we should check the BIO
                        DLOGD("Handshake want READ/WRITE");
                        CHK_STATUS(dtlsCheckOutgoingDataBuffer(pDtlsSession));
                    } else {
                        if (ATOMIC_LOAD_BOOL(&pDtlsSession->remoteCertVerificationFailed)) {
                            DLOGW("DTLS strict server certificate verification failed for %s during threaded handshake processing",
                                  pDtlsSession->pExpectedServerHostname != NULL ? pDtlsSession->pExpectedServerHostname : "(null)");
                            CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_FAILED));
                            retStatus = STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED;
                            dtlsHandshakeErrored = TRUE;
                            break;
                        }
                        DLOGI("Failed to complete handshake..but let it go on");
                        // Handle other errors
                        LOG_OPENSSL_ERROR("SSL_do_handshake");
                    }
                    pDtlsSession->handshakeState = DTLS_STATE_HANDSHAKE_IN_PROGRESS;
                } else {
                    pDtlsSession->handshakeState = DTLS_STATE_HANDSHAKE_COMPLETED;
                    ATOMIC_STORE_BOOL(&pDtlsSession->sslInitFinished, TRUE);
                    CHK_STATUS(dtlsSessionCheckRemoteCertificateVerification(pDtlsSession));
                    CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTED));
                }
                pDtlsSession->handshakeState = DTLS_STATE_HANDSHAKE_IN_PROGRESS;
                break;
            case DTLS_STATE_HANDSHAKE_IN_PROGRESS:
                if (SSL_is_init_finished(pDtlsSession->pSsl)) {
                    pDtlsSession->handshakeState = DTLS_STATE_HANDSHAKE_COMPLETED;
                    ATOMIC_STORE_BOOL(&pDtlsSession->sslInitFinished, TRUE);
                    CHK_STATUS(dtlsSessionCheckRemoteCertificateVerification(pDtlsSession));
                    CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTED));
                } else {
                    // We check for timeout here. If the timeout is 0, it is likely it
                    // is in Server mode at which point it is basically waiting on the first message
                    // from DTLS client. So, we need to wait on the CVAR. Even if timeout is 0, there is no
                    // guarantee that handshake was complete. It just means that no retransmission is required
                    // We always rely on sslInitFinished to be set to truly confirm handshake was complete

                    // DTLSv1_handle_timeout: https://www.openssl.org/docs/manmaster/man3/DTLSv1_handle_timeout.html
                    // DTLSv1_get_timeout: https://www.openssl.org/docs/manmaster/man3/DTLSv1_get_timeout.html
                    dtlsTimeoutRet = DTLSv1_get_timeout(pDtlsSession->pSsl, &timeout);
                    if (dtlsTimeoutRet == 0) {
                        // Listening in on fatal errors only: https://www.openssl.org/docs/man1.1.1/man3/SSL_get_error.html
                        if (sslErr == SSL_ERROR_SYSCALL || sslErr == SSL_ERROR_SSL) {
                            DLOGW("FATAL ERROR encountered while getting timeout");
                            pDtlsSession->handshakeState = DTLS_STATE_HANDSHAKE_ERROR;
                            dtlsHandshakeErrored = TRUE;
                        } else {
                            DLOGI("No timeout is active, no retransmissions to handle");
                        }
                    } else {
                        waitTime = timeout.tv_sec * HUNDREDS_OF_NANOS_IN_A_SECOND + timeout.tv_usec * HUNDREDS_OF_NANOS_IN_A_MICROSECOND;
                    }
                    if (!dtlsHandshakeErrored) {
                        timedOut = (CVAR_WAIT(pDtlsSession->receivePacketCvar, pDtlsSession->sslLock, waitTime) == STATUS_OPERATION_TIMED_OUT);
                        if (timedOut) {
                            DLOGD("DTLS handshake timeout event occurred, going to retransmit");
                            dtlsHandleTimeoutRet = DTLSv1_handle_timeout(pDtlsSession->pSsl);
                            if (dtlsHandleTimeoutRet > 0) {
                                DLOGI("Timeout handled successfully, packet retransmitted");
                            } else if (dtlsHandleTimeoutRet == 0) {
                                DLOGI("No pending timeout event to handle");
                            } else {
                                sslErr = SSL_get_error(pDtlsSession->pSsl, sslRet);
                                if (sslErr == SSL_ERROR_SYSCALL || sslErr == SSL_ERROR_SSL) {
                                    DLOGE("A fatal error was encountered while handling timeout");
                                    pDtlsSession->handshakeState = DTLS_STATE_HANDSHAKE_ERROR;
                                    dtlsHandshakeErrored = TRUE;
                                } else {
                                    DLOGW("Non fatal error while handling timeout, will retry next time");
                                }
                            }
                        }
                        // We start calculating start of handshake DTLS handshake time taken in server mode only after clientHello
                        // is received, until then, we are only waiting, so we should not count that time into handshake latency
                        // calculation
                        if (isServer && firstMsg) {
                            pDtlsSession->dtlsSessionStartTime = GETTIME();
                            firstMsg = FALSE;
                        }
                        CHK_STATUS(dtlsCheckOutgoingDataBuffer(pDtlsSession));
                    }
                }
                break;
            case DTLS_STATE_HANDSHAKE_COMPLETED:
                // We would not hit this state because we would exit the while loop in the next iteration. But maintaining this state for
                // completeness
                DLOGI("Handshake completed");
                break;
            case DTLS_STATE_HANDSHAKE_ERROR:
                DLOGI("DTLS handshake could not be completed. Time outs in the handshake process");
                // We would not hit this state because we would exit the while loop in the next iteration. But maintaining this state for
                // completeness
                break;
            default:
                break;
        }
    }
    DLOGI("Done with handshake, exiting from this thread");
CleanUp:
    CHK_LOG_ERR(retStatus);
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}

STATUS freeDtlsSession(PDtlsSession* ppDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PDtlsSession pDtlsSession;

    CHK(ppDtlsSession != NULL, STATUS_NULL_ARG);

    pDtlsSession = *ppDtlsSession;

    CHK(pDtlsSession != NULL, retStatus);

    DLOGI("Freeing the DTLS session");
    ATOMIC_STORE_BOOL(&pDtlsSession->isCleanUp, TRUE);

    // Wait until refCount drops to 0 or add a timeout mechanism to avoid indefinite waits
    while (ATOMIC_LOAD(&pDtlsSession->objRefCount) > 0) {
        THREAD_SLEEP(100 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    if (pDtlsSession->timerId != MAX_UINT32) {
        timerQueueCancelTimer(pDtlsSession->timerQueueHandle, pDtlsSession->timerId, (UINT64) pDtlsSession);
    }

    // Lock SSL free as an additional protection to ensure SSL contexts are not being used in the callbacks
    // when actively freeing it
    MUTEX_LOCK(pDtlsSession->sslLock);

    if (pDtlsSession->pSsl != NULL) {
        SSL_free(pDtlsSession->pSsl);
    }
#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
    // After the SSL, which frees the BIO that uses it
    BIO_meth_free(pDtlsSession->pSpedBioMethod);
#endif
    if (pDtlsSession->pSslCtx != NULL) {
        SSL_CTX_free(pDtlsSession->pSslCtx);
    }
    if (IS_VALID_MUTEX_VALUE(pDtlsSession->sslLock)) {
        CVAR_BROADCAST(pDtlsSession->receivePacketCvar);
        MUTEX_UNLOCK(pDtlsSession->sslLock);
        MUTEX_FREE(pDtlsSession->sslLock);
    }
    if (IS_VALID_CVAR_VALUE(pDtlsSession->receivePacketCvar)) {
        CVAR_FREE(pDtlsSession->receivePacketCvar);
    }

    SAFE_MEMFREE(pDtlsSession->pExpectedServerHostname);
    SAFE_MEMFREE(pDtlsSession->pEarlyClientHello);
    SAFE_MEMFREE(pDtlsSession);
    *ppDtlsSession = NULL;

CleanUp:

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionProcessPacket(PDtlsSession pDtlsSession, PBYTE pData, PINT32 pDataLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE, isClosed = FALSE;
    INT32 sslRet = 0, sslErr;
    INT32 dataLen = 0;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL && pDataLen != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    // Under the lock dtlsSessionStart() holds: a ClientHello is either kept for the start or processed
    if (!ATOMIC_LOAD_BOOL(&pDtlsSession->isStarted)) {
        CHK_STATUS(dtlsSessionKeepEarlyClientHello(pDtlsSession, pData, pData != NULL && *pDataLen > 0 ? (UINT32) *pDataLen : 0));
        CHK(FALSE, retStatus);
    }

    CVAR_BROADCAST(pDtlsSession->receivePacketCvar);

    if (!ATOMIC_LOAD_BOOL(&pDtlsSession->isCleanUp)) {
        sslRet = BIO_write(SSL_get_rbio(pDtlsSession->pSsl), pData, *pDataLen);
        if (sslRet <= 0) {
            LOG_OPENSSL_ERROR("BIO_write");
        }

        // should clear error before SSL_read: https://stackoverflow.com/a/47218133
        ERR_clear_error();
        dtlsSessionBeginDrive(pDtlsSession);
        sslRet = SSL_read(pDtlsSession->pSsl, pData, *pDataLen);
        dtlsSessionEndDrive(pDtlsSession, FALSE);

        if (ATOMIC_LOAD_BOOL(&pDtlsSession->remoteCertVerificationFailed)) {
            DLOGW("DTLS strict server certificate verification failed for %s while processing handshake packets",
                  pDtlsSession->pExpectedServerHostname != NULL ? pDtlsSession->pExpectedServerHostname : "(null)");
            CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_FAILED));
            CHK(FALSE, STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);
        }

        if (sslRet == 0 && SSL_get_error(pDtlsSession->pSsl, sslRet) == SSL_ERROR_ZERO_RETURN) {
            DLOGI("Detected DTLS close_notify alert");
            isClosed = TRUE;
        } else if (sslRet <= 0) {
            LOG_OPENSSL_ERROR("SSL_read");
        }

        // SPED: the handshake may complete in a STUN message, and what is carried in STUN needs to know at once, not on the
        // next timer tick. The packets went out as they were written, so the write BIO holds nothing.
        if (pDtlsSession->spedEnabled && !ATOMIC_LOAD_BOOL(&pDtlsSession->sslInitFinished) && SSL_is_init_finished(pDtlsSession->pSsl)) {
            CHK_STATUS(dtlsSessionCheckRemoteCertificateVerification(pDtlsSession));
            CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTED));
            ATOMIC_STORE_BOOL(&pDtlsSession->sslInitFinished, TRUE);
        }

        if (!ATOMIC_LOAD_BOOL(&pDtlsSession->sslInitFinished)) {
            CHK_STATUS(dtlsCheckOutgoingDataBuffer(pDtlsSession));
        }

        /* if SSL_read failed then set to 0 */
        dataLen = sslRet < 0 ? 0 : sslRet;

        if (isClosed) {
            ATOMIC_STORE_BOOL(&pDtlsSession->isShutdown, TRUE);
            CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CLOSED));
        }
    } else {
        DLOGW("DTLS session being cleaned up...ignoring the incoming packet");
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (pDataLen != NULL) {
        *pDataLen = dataLen;
    }

    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);

    LEAVES();
    return retStatus;
}

STATUS dtlsSessionPutApplicationData(PDtlsSession pDtlsSession, PBYTE pData, INT32 dataLen)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    INT32 amountWritten;
    BYTE buf[MAX_UDP_PACKET_SIZE];
    BIO* wbio;
    SIZE_T pending;
    BOOL locked = FALSE;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL && pData != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isShutdown), retStatus);
    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isCleanUp), retStatus);

    if ((amountWritten = SSL_write(pDtlsSession->pSsl, pData, dataLen)) != dataLen &&
        SSL_get_error(pDtlsSession->pSsl, amountWritten) == SSL_ERROR_SSL) {
        DLOGW("SSL_write failed with %s", ERR_error_string(SSL_get_error(pDtlsSession->pSsl, dataLen), NULL));
        CHK(FALSE, STATUS_INTERNAL_ERROR);
    }

    wbio = SSL_get_wbio(pDtlsSession->pSsl);
    if ((pending = BIO_ctrl_pending(wbio)) > 0) {
        pending = BIO_read(wbio, buf, pending);
        pDtlsSession->dtlsSessionCallbacks.outboundPacketFn(pDtlsSession->dtlsSessionCallbacks.outBoundPacketFnCustomData, buf, (UINT32) pending);
    }

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionShutdown(PDtlsSession pDtlsSession)
{
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    CHK(!ATOMIC_LOAD_BOOL(&pDtlsSession->isShutdown), retStatus);
    CHK(ATOMIC_LOAD_BOOL(&pDtlsSession->sslInitFinished), retStatus);

    SSL_shutdown(pDtlsSession->pSsl);
    ATOMIC_STORE_BOOL(&pDtlsSession->isShutdown, TRUE);
    CHK_STATUS(dtlsCheckOutgoingDataBuffer(pDtlsSession));
    CHK_STATUS(dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CLOSED));

CleanUp:

    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    return retStatus;
}

STATUS dtlsCheckOutgoingDataBuffer(PDtlsSession pDtlsSession)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BIO* pWriteBIO = NULL;
    INT32 dataLenWritten = 0, sslErr = 0;

    CHK(!(ATOMIC_LOAD_BOOL(&pDtlsSession->isCleanUp)), STATUS_DTLS_SESSION_ALREADY_FREED);

    pWriteBIO = SSL_get_wbio(pDtlsSession->pSsl);
    // proceed if write BIO is not empty
    CHK(BIO_ctrl_pending(pWriteBIO) > 0, retStatus);

    // BIO_read removes read data from the write BIO
    dataLenWritten = BIO_read(pWriteBIO, pDtlsSession->outgoingDataBuffer, ARRAY_SIZE(pDtlsSession->outgoingDataBuffer));
    if (dataLenWritten > 0) {
        pDtlsSession->outgoingDataLen = (UINT32) dataLenWritten;
        pDtlsSession->dtlsSessionCallbacks.outboundPacketFn(pDtlsSession->dtlsSessionCallbacks.outBoundPacketFnCustomData,
                                                            pDtlsSession->outgoingDataBuffer, pDtlsSession->outgoingDataLen);
    } else {
        LOG_OPENSSL_ERROR("BIO_read");
    }

CleanUp:
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionIsInitFinished(PDtlsSession pDtlsSession, PBOOL pIsConnected)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL && pIsConnected != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;
    *pIsConnected = SSL_is_init_finished(pDtlsSession->pSsl);

    // The state change happens in the timer callback anyways. But the callback is invoked every
    // 200 ms, hence by the time the state change occurs, it could be 200ms later worst case.
    // This does not reduce any start up timing, but it helps in getting the accurate DTLS setup time
    if (*pIsConnected) {
        dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_CONNECTED);
    }

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionGetMaxRecordPayloadSize(PDtlsSession pDtlsSession, PUINT32 pSize)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL && pSize != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;
    CHK(SSL_is_init_finished(pDtlsSession->pSsl), STATUS_INVALID_OPERATION);

    // No DTLS MTU is set, so OpenSSL sends each write of up to SSL3_RT_MAX_PLAIN_LENGTH bytes in one record
    *pSize = SSL3_RT_MAX_PLAIN_LENGTH;
    DLOGD("DTLS cipher suite %s carries up to %u bytes of application data per record", SSL_get_cipher_name(pDtlsSession->pSsl), *pSize);

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionPopulateKeyingMaterial(PDtlsSession pDtlsSession, PDtlsKeyingMaterial pDtlsKeyingMaterial)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 offset = 0;
    BYTE keyingMaterialBuffer[MAX_SRTP_MASTER_KEY_LEN * 2 + MAX_SRTP_SALT_KEY_LEN * 2];
    BOOL locked = FALSE;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL && pDtlsKeyingMaterial != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    CHK(SSL_export_keying_material(pDtlsSession->pSsl, keyingMaterialBuffer, SIZEOF(keyingMaterialBuffer), KEYING_EXTRACTOR_LABEL,
                                   ARRAY_SIZE(KEYING_EXTRACTOR_LABEL) - 1, NULL, 0, 0),
        STATUS_INTERNAL_ERROR);

    pDtlsKeyingMaterial->key_length = MAX_SRTP_MASTER_KEY_LEN + MAX_SRTP_SALT_KEY_LEN;

    MEMCPY(pDtlsKeyingMaterial->clientWriteKey, &keyingMaterialBuffer[offset], MAX_SRTP_MASTER_KEY_LEN);
    offset += MAX_SRTP_MASTER_KEY_LEN;

    MEMCPY(pDtlsKeyingMaterial->serverWriteKey, &keyingMaterialBuffer[offset], MAX_SRTP_MASTER_KEY_LEN);
    offset += MAX_SRTP_MASTER_KEY_LEN;

    MEMCPY(pDtlsKeyingMaterial->clientWriteKey + MAX_SRTP_MASTER_KEY_LEN, &keyingMaterialBuffer[offset], MAX_SRTP_SALT_KEY_LEN);
    offset += MAX_SRTP_SALT_KEY_LEN;

    MEMCPY(pDtlsKeyingMaterial->serverWriteKey + MAX_SRTP_MASTER_KEY_LEN, &keyingMaterialBuffer[offset], MAX_SRTP_SALT_KEY_LEN);

    switch (SSL_get_selected_srtp_profile(pDtlsSession->pSsl)->id) {
        case KVS_SRTP_PROFILE_AES128_CM_HMAC_SHA1_32:
        case KVS_SRTP_PROFILE_AES128_CM_HMAC_SHA1_80:
            pDtlsKeyingMaterial->srtpProfile = SSL_get_selected_srtp_profile(pDtlsSession->pSsl)->id;
            break;
        default:
            CHK(FALSE, STATUS_SSL_UNKNOWN_SRTP_PROFILE);
    }

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionGetLocalCertificateFingerprint(PDtlsSession pDtlsSession, PCHAR pBuff, UINT32 buffLen)
{
    UNUSED_PARAM(buffLen);
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL && pBuff != NULL, STATUS_NULL_ARG);

    CHK(buffLen >= CERTIFICATE_FINGERPRINT_LENGTH, STATUS_INVALID_ARG_LEN);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    // Use the 0th certificate for now
    MEMCPY(pBuff, pDtlsSession->certFingerprints[0], CERTIFICATE_FINGERPRINT_LENGTH * SIZEOF(CHAR));

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}

STATUS dtlsSessionVerifyRemoteCertificateFingerprint(PDtlsSession pDtlsSession, PCHAR pExpectedFingerprint)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    CHAR actualFingerprint[CERTIFICATE_FINGERPRINT_LENGTH];
    X509* pRemoteCertificate = NULL;
    BOOL locked = FALSE;

    acquireDtlsSession(pDtlsSession);
    CHK(pDtlsSession != NULL && pExpectedFingerprint != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pDtlsSession->sslLock);
    locked = TRUE;

    CHK((pRemoteCertificate = KVS_SSL_GET_PEER_CERTIFICATE(pDtlsSession->pSsl)) != NULL, STATUS_INTERNAL_ERROR);
    CHK_STATUS(dtlsCertificateFingerprint(pRemoteCertificate, actualFingerprint));

    CHK(STRCMP(pExpectedFingerprint, actualFingerprint) == 0, STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED);

CleanUp:
    if (pRemoteCertificate != NULL) {
        X509_free(pRemoteCertificate);
    }

    if (retStatus == STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED) {
        dtlsSessionChangeState(pDtlsSession, RTC_DTLS_TRANSPORT_STATE_FAILED);
    }

    if (locked) {
        MUTEX_UNLOCK(pDtlsSession->sslLock);
    }
    releaseDtlsSession(pDtlsSession);
    LEAVES();
    return retStatus;
}
