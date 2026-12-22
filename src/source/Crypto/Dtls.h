//
// Dtls
//

#ifndef __KINESIS_VIDEO_WEBRTC_CLIENT_DTLS_DTLS__
#define __KINESIS_VIDEO_WEBRTC_CLIENT_DTLS_DTLS__

#pragma once

#include "Tls.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_SRTP_MASTER_KEY_LEN   16
#define MAX_SRTP_SALT_KEY_LEN     14
#define MAX_DTLS_RANDOM_BYTES_LEN 32
#define MAX_DTLS_MASTER_KEY_LEN   48

#define GENERATED_CERTIFICATE_MAX_SIZE 4096
#define GENERATED_CERTIFICATE_BITS     2048
#define DTLS_CERT_MIN_SERIAL_NUM_SIZE  8
#define DTLS_CERT_MAX_SERIAL_NUM_SIZE  20
#define GENERATED_CERTIFICATE_DAYS     365
#define GENERATED_CERTIFICATE_NAME     "KVS-WebRTC-Client"
#define KEYING_EXTRACTOR_LABEL         "EXTRACTOR-dtls_srtp"

// All DTLS certificate fingerprints emitted and validated by this SDK use
// SHA-256 (see `dtlsCertificateFingerprint` in both Dtls_mbedtls.c and
// Dtls_openssl.c). The corresponding `a=fingerprint:` SDP attribute value is
// therefore prefixed by "sha-256 " (RFC 8122 §5).
#define DTLS_FINGERPRINT_SHA256_HASH_NAME  "sha-256"
#define DTLS_FINGERPRINT_SHA256_PREFIX     DTLS_FINGERPRINT_SHA256_HASH_NAME " "
#define DTLS_FINGERPRINT_SHA256_PREFIX_LEN (SIZEOF(DTLS_FINGERPRINT_SHA256_PREFIX) - 1)

/*
 * DTLS transmission interval timer (in 100ns)
 */
#define DTLS_TRANSMISSION_INTERVAL (200 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND)

// The record header (13 bytes) and handshake header (12 bytes) of a ClientHello
#define DTLS_CLIENT_HELLO_MIN_LEN 25
/*
 * Handshake MTU while the handshake is embedded in STUN (SPED): leaves room for the STUN and TURN
 * overhead around a DTLS packet, the value libwebrtc uses
 */
#define DTLS_SPED_MTU_SIZE_BYTES 900

#define SECONDS_IN_A_DAY (24 * 60 * 60LL)

#define HUNDREDS_OF_NANOS_IN_A_DAY (HUNDREDS_OF_NANOS_IN_AN_HOUR * 24LL)

typedef enum {
    RTC_DTLS_TRANSPORT_STATE_NEW,
    RTC_DTLS_TRANSPORT_STATE_CONNECTING, /* DTLS is in the process of negotiating a secure connection and verifying the remote fingerprint. */
    RTC_DTLS_TRANSPORT_STATE_CONNECTED,  /* DTLS has completed negotiation of a secure connection and verified the remote fingerprint. */
    RTC_DTLS_TRANSPORT_STATE_CLOSED,     /* The transport has been closed intentionally as the result of receipt of a close_notify alert */
    RTC_DTLS_TRANSPORT_STATE_FAILED,     /* The transport has failed as the result of an error */
} RTC_DTLS_TRANSPORT_STATE;

typedef enum {
    DTLS_STATE_HANDSHAKE_NEW,
    DTLS_STATE_HANDSHAKE_IN_PROGRESS,
    DTLS_STATE_HANDSHAKE_COMPLETED,
    DTLS_STATE_HANDSHAKE_ERROR,
} DTLS_HANDSHAKE_STATE;

/* Callback that is fired when Dtls Server wishes to send packet */
typedef VOID (*DtlsSessionOutboundPacketFunc)(UINT64, PBYTE, UINT32);

/*  Callback that is fired when Dtls state has changed */
typedef VOID (*DtlsSessionOnStateChange)(UINT64, RTC_DTLS_TRANSPORT_STATE);

/*
 * Callback that is fired once all packets of a handshake flight went to the outbound callback. The BOOL is TRUE when
 * the flight was the previous one sent again.
 */
typedef VOID (*DtlsSessionOnHandshakeFlight)(UINT64, BOOL);

typedef struct {
    UINT64 outBoundPacketFnCustomData;
    DtlsSessionOutboundPacketFunc outboundPacketFn;
    UINT64 stateChangeFnCustomData;
    DtlsSessionOnStateChange stateChangeFn;
    UINT64 handshakeFlightFnCustomData;
    DtlsSessionOnHandshakeFlight handshakeFlightFn;
} DtlsSessionCallbacks, *PDtlsSessionCallbacks;

typedef enum {
    DTLS_SESSION_VALIDATION_MODE_RELAXED,       /* Default peer DTLS flow. Identity is validated later via SDP fingerprint and is not
                                                 * recommended for production server certificate validation. */
    DTLS_SESSION_VALIDATION_MODE_STRICT_SERVER, /* Require the remote certificate chain and hostname to validate against
                                                 * pExpectedServerHostname and the configured CA bundle. */
} DTLS_SESSION_VALIDATION_MODE;

typedef struct {
    DTLS_SESSION_VALIDATION_MODE validationMode;
    PCHAR pExpectedServerHostname;
    UINT16 keyExchangeGroups[MAX_DTLS_KEY_EXCHANGE_GROUPS]; /* DTLS_KEY_EXCHANGE_GROUP_* values, most preferred first, ending at the first
                                                             * 0. All 0 keeps the crypto library's defaults. */
} DtlsSessionOptions, *PDtlsSessionOptions;

#ifdef KVS_USE_MBEDTLS
// mbedtls_ssl_conf_groups() with IANA group ids arrived in mbedTLS 3.1; before, mbedtls_ssl_conf_curves() takes ecp group ids
#if defined(MBEDTLS_VERSION_NUMBER) && (MBEDTLS_VERSION_NUMBER >= 0x03010000)
#define DTLS_MBEDTLS_CONF_GROUPS 1
typedef UINT16 DtlsMbedtlsGroup;
#else
#define DTLS_MBEDTLS_CONF_GROUPS 0
typedef mbedtls_ecp_group_id DtlsMbedtlsGroup;
#endif
#endif

// DtlsKeyingMaterial is information extracted via https://tools.ietf.org/html/rfc5705
// also includes the use_srtp value from Handshake
typedef struct {
    BYTE clientWriteKey[MAX_SRTP_MASTER_KEY_LEN + MAX_SRTP_SALT_KEY_LEN];
    BYTE serverWriteKey[MAX_SRTP_MASTER_KEY_LEN + MAX_SRTP_SALT_KEY_LEN];
    UINT8 key_length;

    KVS_SRTP_PROFILE srtpProfile;
} DtlsKeyingMaterial, *PDtlsKeyingMaterial;

#ifdef KVS_USE_OPENSSL
typedef struct {
    BOOL created;
    X509* pCert;
    EVP_PKEY* pKey;
} DtlsSessionCertificateInfo, *PDtlsSessionCertificateInfo;

#elif KVS_USE_MBEDTLS
typedef struct {
    mbedtls_x509_crt cert;
    mbedtls_pk_context privateKey;
    CHAR fingerprint[CERTIFICATE_FINGERPRINT_LENGTH + 1];
} DtlsSessionCertificateInfo, *PDtlsSessionCertificateInfo;

typedef struct {
    UINT64 updatedTime;
    UINT32 intermediateDelay, finalDelay;
} DtlsSessionTimer, *PDtlsSessionTimer;

typedef struct {
    BYTE masterSecret[MAX_DTLS_MASTER_KEY_LEN];
    // client random bytes + server random bytes
    BYTE randBytes[2 * MAX_DTLS_RANDOM_BYTES_LEN];
    mbedtls_tls_prf_types tlsProfile;
} TlsKeys, *PTlsKeys;

// mbedTLS 4 takes its RNG from PSA, so sessions keep no DRBG of their own
#if MBEDTLS_VERSION_MAJOR < 4
#define KVS_MBEDTLS_DRBG(pSession) (&(pSession)->ctrDrbg)
#else
#define KVS_MBEDTLS_DRBG(pSession) (NULL)
#endif
#else
#error "A Crypto implementation is required."
#endif

typedef struct __DtlsSession DtlsSession, *PDtlsSession;
struct __DtlsSession {
    volatile ATOMIC_BOOL isStarted;
    volatile ATOMIC_BOOL isShutdown;
    volatile ATOMIC_BOOL isCleanUp;
    UINT32 certificateCount;
    UINT16 keyExchangeGroups[MAX_DTLS_KEY_EXCHANGE_GROUPS];
    DtlsSessionCallbacks dtlsSessionCallbacks;
    TIMER_QUEUE_HANDLE timerQueueHandle;
    UINT32 timerId;
    UINT64 dtlsSessionStartTime;
    UINT64 dtlsSessionSetupTime;
    RTC_DTLS_TRANSPORT_STATE state;
    DTLS_HANDSHAKE_STATE handshakeState;
    MUTEX sslLock;
    volatile ATOMIC_BOOL remoteCertVerificationFailed;
    DTLS_SESSION_VALIDATION_MODE validationMode;
    PCHAR pExpectedServerHostname;
    // A ClientHello that arrived before dtlsSessionStart(), for a server to answer when it starts (RFC 8842 section 5.2)
    PBYTE pEarlyClientHello;
    UINT32 earlyClientHelloLen;
    // The handshake travels in STUN (SPED): smaller MTU while handshaking
    BOOL spedEnabled;
    // Retransmissions are left to whoever carries the handshake, e.g. STUN before ICE has a pair
    volatile ATOMIC_BOOL retransmitHold;
    // Handshake state when the handshake was last driven, to tell a new flight from a retransmission
    INT32 driveHandshakeState;
    // Packets sent since the last flight was reported
    UINT32 flightPacketCount;
    // message_seq + 1 of the first plaintext handshake record of this flight and of the last one reported, 0 if none
    UINT32 flightFirstSeq;
    UINT32 lastFlightFirstSeq;
    // The full MTU is back after the handshake
    BOOL spedMtuRestored;

#ifdef KVS_USE_OPENSSL
    volatile ATOMIC_BOOL sslInitFinished;
    volatile SIZE_T objRefCount;
    CVAR receivePacketCvar;
    // dtls message must fit into a UDP packet
    BYTE outgoingDataBuffer[MAX_UDP_PACKET_SIZE];
    UINT32 outgoingDataLen;
    CHAR certFingerprints[MAX_RTCCONFIGURATION_CERTIFICATES][CERTIFICATE_FINGERPRINT_LENGTH + 1];
    SSL_CTX* pSslCtx;
    SSL* pSsl;
    // The write BIO's method while the handshake travels in STUN (SPED)
    BIO_METHOD* pSpedBioMethod;
    // SPED: the handshake is being driven, so what is written belongs to a flight
    BOOL driveInHandshake;
    // SPED: no retransmission before this time, after a hold was released
    UINT64 retransmitResumeTime;
#elif KVS_USE_MBEDTLS
    DtlsSessionTimer transmissionTimer;
    TlsKeys tlsKeys;
    PIOBuffer pReadBuffer;

#if MBEDTLS_VERSION_MAJOR < 4
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctrDrbg;
#endif
    mbedtls_ssl_config sslCtxConfig;
    mbedtls_ssl_context sslCtx;
    // Zero-terminated list of the cipher suites to offer, set by tests to force one; NULL offers the mbedTLS defaults
    const int* pCipherSuites;
    mbedtls_x509_crt trustedCaCert;
    DtlsSessionCertificateInfo certificates[MAX_RTCCONFIGURATION_CERTIFICATES];
    // keyExchangeGroups in mbedTLS's form and terminated, for the config to point at
    DtlsMbedtlsGroup mbedtlsGroups[MAX_DTLS_KEY_EXCHANGE_GROUPS + 1];
#else
#error "A Crypto implementation is required."
#endif
};

/**
 * Create DTLS session. Not thread safe.
 * @param PDtlsSessionCallbacks - callbacks
 * @param TIMER_QUEUE_HANDLE - timer handle to schedule timer task with
 * @param INT32 - size of generated certificate
 * @param BOOL - whether to generate certificate or not
 * @param PRtcCertificate - user provided certificate
 * @param PDtlsSession* - pointer to created DtlsSession object
 *
 * @return STATUS - status of operation
 */
STATUS createDtlsSession(PDtlsSessionCallbacks, TIMER_QUEUE_HANDLE, INT32, BOOL, PRtcCertificate, PDtlsSession*);
STATUS createDtlsSessionWithOptions(PDtlsSessionCallbacks, TIMER_QUEUE_HANDLE, INT32, BOOL, PRtcCertificate, PDtlsSessionOptions, PDtlsSession*);

/**
 * Free DTLS session. Not thread safe.
 * @param PDtlsSession - DtlsSession object to free
 * @return STATUS - status of operation
 */
STATUS freeDtlsSession(PDtlsSession*);

/**
 * Start DTLS handshake. Not thread safe.
 * @param PDtlsSession - DtlsSession object
 * @param BOOL - is server
 * @return STATUS - status of operation
 */
STATUS dtlsSessionStart(PDtlsSession, BOOL);
STATUS dtlsSessionProcessPacket(PDtlsSession, PBYTE, PINT32);
STATUS dtlsSessionIsInitFinished(PDtlsSession, PBOOL);
STATUS dtlsSessionPopulateKeyingMaterial(PDtlsSession, PDtlsKeyingMaterial);
STATUS dtlsSessionGetLocalCertificateFingerprint(PDtlsSession, PCHAR, UINT32);
STATUS dtlsSessionVerifyRemoteCertificateFingerprint(PDtlsSession, PCHAR);
STATUS dtlsSessionPutApplicationData(PDtlsSession, PBYTE, INT32);
// Largest application data, in bytes, that dtlsSessionPutApplicationData() sends in one DTLS record with the negotiated
// cipher suite. Call it once the handshake is finished.
STATUS dtlsSessionGetMaxRecordPayloadSize(PDtlsSession, PUINT32);
STATUS dtlsSessionShutdown(PDtlsSession);

STATUS dtlsSessionOnOutBoundData(PDtlsSession, UINT64, DtlsSessionOutboundPacketFunc);
STATUS dtlsSessionOnStateChange(PDtlsSession, UINT64, DtlsSessionOnStateChange);
STATUS dtlsSessionOnHandshakeFlight(PDtlsSession, UINT64, DtlsSessionOnHandshakeFlight);

/**
 * Whether the crypto backend can have the handshake embedded in STUN (SPED)
 */
BOOL dtlsSpedSupported();

/**
 * Prepare the session to have its handshake embedded in STUN (SPED). Call before dtlsSessionStart.
 * @param PDtlsSession - DtlsSession object
 * @return STATUS - STATUS_NOT_IMPLEMENTED where the crypto backend can not do it
 */
STATUS dtlsSessionEnableSped(PDtlsSession);

/**
 * Hold or release handshake retransmissions. On release the retransmission timer starts over.
 * @param PDtlsSession - DtlsSession object
 * @param BOOL - hold
 * @return STATUS - status of operation
 */
STATUS dtlsSessionSetRetransmitHold(PDtlsSession, BOOL);
STATUS dtlsSessionHandshakeInThread(PDtlsSession, BOOL);

/******** Internal Functions **********/
STATUS dtlsValidateRtcCertificates(PRtcCertificate, PUINT32);
STATUS dtlsSessionChangeState(PDtlsSession, RTC_DTLS_TRANSPORT_STATE);

/**
 * Whether a DTLS datagram starts with an unencrypted ClientHello (epoch 0), from its first fragment
 */
BOOL dtlsPacketIsClientHello(PBYTE, UINT32);

/**
 * message_seq + 1 of a DTLS packet's first record if it is an unencrypted handshake record (epoch 0), else 0
 */
UINT32 dtlsPacketHandshakeSeq(PBYTE, UINT32);

/**
 * SPED: whether the flight just sent repeats the last one, for a handshake that did not move. A ClientHello sent again
 * with a cookie after a HelloVerifyRequest leaves the state as it was, but is a new message, so a new flight.
 */
BOOL dtlsSessionFlightRepeats(PDtlsSession, BOOL);

/**
 * Keeps a ClientHello that arrived before dtlsSessionStart() for the session to answer when it starts, replacing one kept
 * before (RFC 8842 section 5.2: the answerer may send it as soon as its own ICE is ready). Call with sslLock held, before
 * the session started.
 *
 * @return - STATUS - STATUS_SUCCESS if the packet was kept, STATUS_SSL_PACKET_BEFORE_DTLS_READY if it does not start a
 *                    ClientHello and is dropped, STATUS_NOT_ENOUGH_MEMORY if it could not be copied (one kept before stays),
 *                    STATUS_NULL_ARG
 */
STATUS dtlsSessionKeepEarlyClientHello(PDtlsSession, PBYTE, UINT32);
/**
 * Copy DTLS options into the session, defaulting to relaxed validation and the crypto library's key exchange groups when
 * options are omitted. Strict server validation requires a non-empty expected hostname.
 */
STATUS dtlsSessionCopyOptions(PDtlsSession, PDtlsSessionOptions);

STATUS dtlsFillPseudoRandomBits(PBYTE, UINT32);

#ifdef KVS_USE_OPENSSL
STATUS dtlsCheckOutgoingDataBuffer(PDtlsSession);
STATUS dtlsCertificateFingerprint(X509*, PCHAR);
STATUS dtlsGenerateCertificateFingerprints(PDtlsSession, PDtlsSessionCertificateInfo);
STATUS createCertificateAndKey(INT32, BOOL, X509** ppCert, EVP_PKEY** ppPkey);
STATUS freeCertificateAndKey(X509** ppCert, EVP_PKEY** ppPkey);
#ifdef KVS_USE_AWS_LC
STATUS awsLcGenerateCertificateKey(INT32, BOOL, EVP_PKEY**);
#endif
STATUS dtlsValidateRtcCertificates(PRtcCertificate, PUINT32);
STATUS createSslCtx(PDtlsSessionCertificateInfo, UINT32, SSL_CTX**);
/**
 * SPED: what one drive of the handshake (its start, a packet of the peer, a timeout) writes is a flight. Call with sslLock
 * held, before and after the call to OpenSSL.
 * @param PDtlsSession - DtlsSession object
 * @param BOOL - (End only) whether a timeout drove it, which only resends the last flight
 */
VOID dtlsSessionBeginDrive(PDtlsSession);
VOID dtlsSessionEndDrive(PDtlsSession, BOOL);
#elif KVS_USE_MBEDTLS
STATUS dtlsCertificateFingerprint(mbedtls_x509_crt*, PCHAR);
STATUS copyCertificateAndKey(mbedtls_x509_crt*, mbedtls_pk_context*, PDtlsSessionCertificateInfo, mbedtls_ctr_drbg_context*);
STATUS createCertificateAndKey(INT32, BOOL, mbedtls_x509_crt*, mbedtls_pk_context*);
STATUS freeCertificateAndKey(mbedtls_x509_crt*, mbedtls_pk_context*);

// following are required callbacks for mbedtls
// NOTE: const is not a pure C qualifier, they're here because there's no way to type cast
//       a callback signature.
INT32 dtlsSessionSendCallback(PVOID, const unsigned char*, ULONG);
INT32 dtlsSessionReceiveCallback(PVOID, unsigned char*, ULONG);
VOID dtlsSessionSetTimerCallback(PVOID, UINT32, UINT32);
INT32 dtlsSessionGetTimerCallback(PVOID);

#if MBEDTLS_BEFORE_V3
INT32 dtlsSessionKeyDerivationCallback(PVOID, const unsigned char*, const unsigned char*, ULONG, ULONG, ULONG,
                                       const unsigned char[MAX_DTLS_RANDOM_BYTES_LEN], const unsigned char[MAX_DTLS_RANDOM_BYTES_LEN],
                                       mbedtls_tls_prf_types);
#elif !MBEDTLS_V4_OR_LATER
VOID dtlsSessionKeyDerivationCallback(PVOID customData, mbedtls_ssl_key_export_type secret_type, const unsigned char* pMasterSecret,
                                      size_t pMasterSecretLen, const unsigned char clientRandom[MAX_DTLS_RANDOM_BYTES_LEN],
                                      const unsigned char serverRandom[MAX_DTLS_RANDOM_BYTES_LEN], mbedtls_tls_prf_types tlsProfile);
#endif
/* mbedTLS 4 uses mbedtls_ssl_export_keying_material() in dtlsSessionPopulateKeyingMaterial(),
 * so no key-derivation callback is needed. */

#else
#error "A Crypto implementation is required."
#endif

#ifdef __cplusplus
}
#endif
#endif //__KINESIS_VIDEO_WEBRTC_CLIENT_DTLS_DTLS__
