/*
 * Main public include file
 */
#ifndef __KINESIS_VIDEO_WEBRTC_CLIENT_INCLUDE__
#define __KINESIS_VIDEO_WEBRTC_CLIENT_INCLUDE__

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

////////////////////////////////////////////////////
// Public headers
////////////////////////////////////////////////////
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wgnu-zero-variadic-macro-arguments"
#endif
#include <com/amazonaws/kinesis/video/client/Include.h>
#include <com/amazonaws/kinesis/video/common/Include.h>
#include <com/amazonaws/kinesis/video/webrtcclient/NullableDefs.h>
#include <com/amazonaws/kinesis/video/webrtcclient/Stats.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

/* TODO: Potentially move these call to PIC instead. Moving to PIC in the future would not cause any backward compatibility issues */

#ifdef INCREASE_PRECISION_TIMING_LOGS

/**
 * @brief Executes f and logs the elapsed time. Requires external startTimeInMacro variable, which will be set to the startTime in 100ns units.
 * @param[in] f   Function call or expression to profile.
 * @param[in] msg Log message string.
 */
#define PROFILE_CALL(f, msg)                                                                                                                         \
    do {                                                                                                                                             \
        startTimeInMacro = GETTIME();                                                                                                                \
        f;                                                                                                                                           \
        UINT64 __dt = GETTIME() - startTimeInMacro;                                                                                                  \
        DLOGP("[%s] Time taken: %" PRIu64 ".%02" PRIu64 " ms", (msg), __dt / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,                                     \
              (__dt % HUNDREDS_OF_NANOS_IN_A_MILLISECOND) / (HUNDREDS_OF_NANOS_IN_A_MILLISECOND / 100));                                             \
    } while (FALSE)

/**
 * @brief Executes f, stores elapsed time in t, and logs it. Requires external startTimeInMacro variable, which will be set to the startTime in 100ns
 * units.
 * @param[in]  f   Function call or expression to profile.
 * @param[out] t   Output elapsed time in milliseconds.
 * @param[in]  msg Log message string.
 */
#define PROFILE_CALL_WITH_T_OBJ(f, t, msg)                                                                                                           \
    do {                                                                                                                                             \
        startTimeInMacro = GETTIME();                                                                                                                \
        f;                                                                                                                                           \
        UINT64 __dt = GETTIME() - startTimeInMacro;                                                                                                  \
        t = __dt / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;                                                                                               \
        DLOGP("[%s] Time taken: %" PRIu64 ".%02" PRIu64 " ms", (msg), __dt / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,                                     \
              (__dt % HUNDREDS_OF_NANOS_IN_A_MILLISECOND) / (HUNDREDS_OF_NANOS_IN_A_MILLISECOND / 100));                                             \
    } while (FALSE)

/**
 * @brief Logs elapsed time since a given start time. Does not store the result.
 * @param[in] t   Input start time in 100ns units. Not modified.
 * @param[in] msg Log message string.
 */
#define PROFILE_WITH_START_TIME(t, msg)                                                                                                              \
    do {                                                                                                                                             \
        UINT64 __dt = GETTIME() - (t);                                                                                                               \
        DLOGP("[%s] Time taken: %" PRIu64 ".%02" PRIu64 " ms", msg, __dt / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,                                       \
              (__dt % HUNDREDS_OF_NANOS_IN_A_MILLISECOND) / (HUNDREDS_OF_NANOS_IN_A_MILLISECOND / 100));                                             \
    } while (FALSE)

/**
 * @brief Executes f, stores start/end/delta times, and logs elapsed time.
 * @param[in]  f   Function call or expression to profile.
 * @param[out] s   Output start time in milliseconds.
 * @param[out] e   Output end time in milliseconds.
 * @param[out] d   Output elapsed time in milliseconds (e - s).
 * @param[in]  msg Log message string.
 */
#define PROFILE_CALL_WITH_START_END_T_OBJ(f, s, e, d, msg)                                                                                           \
    do {                                                                                                                                             \
        UINT64 __s = GETTIME();                                                                                                                      \
        f;                                                                                                                                           \
        UINT64 __e = GETTIME();                                                                                                                      \
        UINT64 __dt = __e - __s;                                                                                                                     \
        s = __s / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;                                                                                                \
        e = __e / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;                                                                                                \
        d = ((e) - (s));                                                                                                                             \
        DLOGP("[%s] Time taken: %" PRIu64 ".%02" PRIu64 " ms", (msg), __dt / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,                                     \
              (__dt % HUNDREDS_OF_NANOS_IN_A_MILLISECOND) / (HUNDREDS_OF_NANOS_IN_A_MILLISECOND / 100));                                             \
    } while (FALSE)

/**
 * @brief Profiles elapsed time from a given start time, storing start (converted to ms), end, and delta.
 * @param[in,out] t1 Input start time in 100ns units. Modified: converted to milliseconds.
 * @param[out]    t2 Output end time in milliseconds, calculated via GETTIME().
 * @param[out]    d  Output elapsed time in milliseconds (t2 - t1).
 * @param[in]     msg Log message string.
 */
#define PROFILE_WITH_START_END_TIME_OBJ(t1, t2, d, msg)                                                                                              \
    do {                                                                                                                                             \
        UINT64 __dt = GETTIME() - (t1);                                                                                                              \
        t1 = (t1 / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);                                                                                              \
        t2 = (GETTIME() / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);                                                                                       \
        d = ((t2) - (t1));                                                                                                                           \
        DLOGP("[%s] Time taken: %" PRIu64 ".%02" PRIu64 " ms", (msg), __dt / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,                                     \
              (__dt % HUNDREDS_OF_NANOS_IN_A_MILLISECOND) / (HUNDREDS_OF_NANOS_IN_A_MILLISECOND / 100));                                             \
    } while (FALSE)

/**
 * @brief Profiles elapsed time from a given start time, storing the delta in t2.
 * @param[in]  t1 Input start time in 100ns units. Not modified.
 * @param[out] t2 Output elapsed time in milliseconds.
 * @param[in]  msg Log message string.
 */
#define PROFILE_WITH_START_TIME_OBJ(t1, t2, msg)                                                                                                     \
    do {                                                                                                                                             \
        UINT64 __dt = GETTIME() - (t1);                                                                                                              \
        t2 = __dt / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;                                                                                              \
        DLOGP("[%s] Time taken: %" PRIu64 ".%02" PRIu64 " ms", (msg), __dt / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,                                     \
              (__dt % HUNDREDS_OF_NANOS_IN_A_MILLISECOND) / (HUNDREDS_OF_NANOS_IN_A_MILLISECOND / 100));                                             \
    } while (FALSE)

#else // INCREASE_PRECISION_TIMING_LOGS

/**
 * @brief Executes f and logs the elapsed time. Requires external startTimeInMacro variable, which will be set to the startTime in 100ns units.
 * @param[in] f   Function call or expression to profile.
 * @param[in] msg Log message string.
 */
#define PROFILE_CALL(f, msg)                                                                                                                         \
    do {                                                                                                                                             \
        startTimeInMacro = GETTIME();                                                                                                                \
        f;                                                                                                                                           \
        DLOGP("[%s] Time taken: %" PRIu64 " ms", (msg), (GETTIME() - startTimeInMacro) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);                        \
    } while (FALSE)

/**
 * @brief Executes f, stores elapsed time in t, and logs it. Requires external startTimeInMacro variable, which will be set to the startTime in 100ns
 * units.
 * @param[in]  f   Function call or expression to profile.
 * @param[out] t   Output elapsed time in milliseconds.
 * @param[in]  msg Log message string.
 */
#define PROFILE_CALL_WITH_T_OBJ(f, t, msg)                                                                                                           \
    do {                                                                                                                                             \
        startTimeInMacro = GETTIME();                                                                                                                \
        f;                                                                                                                                           \
        t = (GETTIME() - startTimeInMacro) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;                                                                     \
        DLOGP("[%s] Time taken: %" PRIu64 " ms", (msg), (t));                                                                                        \
    } while (FALSE)

/**
 * @brief Logs elapsed time since a given start time. Does not store the result.
 * @param[in] t   Input start time in 100ns units. Not modified.
 * @param[in] msg Log message string.
 */
#define PROFILE_WITH_START_TIME(t, msg)                                                                                                              \
    do {                                                                                                                                             \
        DLOGP("[%s] Time taken: %" PRIu64 " ms", msg, (GETTIME() - (t)) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);                                       \
    } while (FALSE)

/**
 * @brief Executes f, stores start/end/delta times, and logs elapsed time.
 * @param[in]  f   Function call or expression to profile.
 * @param[out] s   Output start time in milliseconds.
 * @param[out] e   Output end time in milliseconds.
 * @param[out] d   Output elapsed time in milliseconds (e - s).
 * @param[in]  msg Log message string.
 */
#define PROFILE_CALL_WITH_START_END_T_OBJ(f, s, e, d, msg)                                                                                           \
    do {                                                                                                                                             \
        s = GETTIME() / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;                                                                                          \
        f;                                                                                                                                           \
        e = GETTIME() / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;                                                                                          \
        d = ((e) - (s));                                                                                                                             \
        DLOGP("[%s] Time taken: %" PRIu64 " ms", (msg), (d));                                                                                        \
    } while (FALSE)

/**
 * @brief Profiles elapsed time from a given start time, storing start (converted to ms), end, and delta.
 * @param[in,out] t1 Input start time in 100ns units. Modified: converted to milliseconds.
 * @param[out]    t2 Output end time in milliseconds, calculated via GETTIME().
 * @param[out]    d  Output elapsed time in milliseconds (t2 - t1).
 * @param[in]     msg Log message string.
 */
#define PROFILE_WITH_START_END_TIME_OBJ(t1, t2, d, msg)                                                                                              \
    do {                                                                                                                                             \
        t1 = (t1 / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);                                                                                              \
        t2 = (GETTIME() / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);                                                                                       \
        d = ((t2) - (t1));                                                                                                                           \
        DLOGP("[%s] Time taken: %" PRIu64 " ms", (msg), (d));                                                                                        \
    } while (FALSE)

/**
 * @brief Profiles elapsed time from a given start time, storing the delta in t2.
 * @param[in]  t1 Input start time in 100ns units. Not modified.
 * @param[out] t2 Output elapsed time in milliseconds.
 * @param[in]  msg Log message string.
 */
#define PROFILE_WITH_START_TIME_OBJ(t1, t2, msg)                                                                                                     \
    do {                                                                                                                                             \
        t2 = (GETTIME() - (t1)) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;                                                                                \
        DLOGP("[%s] Time taken: %" PRIu64 " ms", (msg), t2);                                                                                         \
    } while (FALSE)

#endif // INCREASE_PRECISION_TIMING_LOGS

/*! \addtogroup StatusCodes
 * WEBRTC related status codes. Each value is an positive integer formed by adding
 * a base integer indicating the category to an index. Users may run scripts/parse_status.py
 * to print a list of all status codes and their hex value.
 *  @{
 */
#define STATUS_WEBRTC_BASE 0x55000000

/////////////////////////////////////////////////////
/// Session description init related status codes
/////////////////////////////////////////////////////

/*! \addtogroup SessionDescriptionInitStatusCodes
 * WEBRTC Session Description initialization related codes. Values are derived
 * from STATUS_WEBRTC_BASE (0x55000000)
 *  @{
 */
#define STATUS_SESSION_DESCRIPTION_INIT_NOT_OBJECT                 STATUS_WEBRTC_BASE + 0x00000001
#define STATUS_SESSION_DESCRIPTION_INIT_MISSING_SDP_OR_TYPE_MEMBER STATUS_WEBRTC_BASE + 0x00000002
#define STATUS_SESSION_DESCRIPTION_INIT_INVALID_TYPE               STATUS_WEBRTC_BASE + 0x00000003
#define STATUS_SESSION_DESCRIPTION_INIT_MISSING_SDP                STATUS_WEBRTC_BASE + 0x00000004
#define STATUS_SESSION_DESCRIPTION_INIT_MISSING_TYPE               STATUS_WEBRTC_BASE + 0x00000005
#define STATUS_SESSION_DESCRIPTION_INIT_MAX_SDP_LEN_EXCEEDED       STATUS_WEBRTC_BASE + 0x00000006
#define STATUS_SESSION_DESCRIPTION_INVALID_SESSION_DESCRIPTION     STATUS_WEBRTC_BASE + 0x00000007
#define STATUS_SESSION_DESCRIPTION_MISSING_ICE_VALUES              STATUS_WEBRTC_BASE + 0x00000008
#define STATUS_SESSION_DESCRIPTION_MISSING_CERTIFICATE_FINGERPRINT STATUS_WEBRTC_BASE + 0x00000009
#define STATUS_SESSION_DESCRIPTION_MAX_MEDIA_COUNT                 STATUS_WEBRTC_BASE + 0x0000000A
#define STATUS_SESSION_DESCRIPTION_CODEC_NOT_MAPPED_TO_RTX         STATUS_WEBRTC_BASE + 0x0000000B
#define STATUS_SESSION_DESCRIPTION_RTX_MAPPING_MAX_EXCEEDED        STATUS_WEBRTC_BASE + 0x0000000C
#define STATUS_SESSION_DESCRIPTION_MID_TOO_LONG                    STATUS_WEBRTC_BASE + 0x0000000D
#define STATUS_SESSION_DESCRIPTION_PAYLOAD_TYPE_TOO_LONG           STATUS_WEBRTC_BASE + 0x0000000E
/*!@} */

/////////////////////////////////////////////////////
/// SDP related status codes
/////////////////////////////////////////////////////

/*! \addtogroup SDPStatusCodes
 * WEBRTC SDP packet related codes. Values are derived from STATUS_SDP_BASE
 * (0x56000000)
 *  @{
 */
#define STATUS_SDP_BASE                         STATUS_WEBRTC_BASE + 0x01000000
#define STATUS_SDP_MISSING_ITEMS                STATUS_SDP_BASE + 0x00000001
#define STATUS_SDP_ATTRIBUTES_ERROR             STATUS_SDP_BASE + 0x00000002
#define STATUS_SDP_BANDWIDTH_ERROR              STATUS_SDP_BASE + 0x00000003
#define STATUS_SDP_CONNECTION_INFORMATION_ERROR STATUS_SDP_BASE + 0x00000004
#define STATUS_SDP_EMAIL_ADDRESS_ERROR          STATUS_SDP_BASE + 0x00000005
#define STATUS_SDP_ENCYRPTION_KEY_ERROR         STATUS_SDP_BASE + 0x00000006
#define STATUS_SDP_INFORMATION_ERROR            STATUS_SDP_BASE + 0x00000007
#define STATUS_SDP_MEDIA_NAME_ERROR             STATUS_SDP_BASE + 0x00000008
#define STATUS_SDP_ORIGIN_ERROR                 STATUS_SDP_BASE + 0x00000009
#define STATUS_SDP_PHONE_NUMBER_ERROR           STATUS_SDP_BASE + 0x0000000A
#define STATUS_SDP_TIME_DECRYPTION_ERROR        STATUS_SDP_BASE + 0x0000000B
#define STATUS_SDP_TIMEZONE_ERROR               STATUS_SDP_BASE + 0x0000000C
#define STATUS_SDP_URI_ERROR                    STATUS_SDP_BASE + 0x0000000D
#define STATUS_SDP_VERSION_ERROR                STATUS_SDP_BASE + 0x0000000E
#define STATUS_SDP_ATTRIBUTE_MAX_EXCEEDED       STATUS_SDP_BASE + 0x0000000F
/*!@} */

/////////////////////////////////////////////////////
/// STUN related status codes
/////////////////////////////////////////////////////

/*! \addtogroup STUNStatusCodes
 * WEBRTC STUN related codes. Values are derived from STATUS_STUN_BASE (0x57000000)
 *  @{
 */
#define STATUS_STUN_BASE                                           STATUS_SDP_BASE + 0x01000000
#define STATUS_STUN_MESSAGE_INTEGRITY_NOT_LAST                     STATUS_STUN_BASE + 0x00000001
#define STATUS_STUN_MESSAGE_INTEGRITY_SIZE_ALIGNMENT               STATUS_STUN_BASE + 0x00000002
#define STATUS_STUN_FINGERPRINT_NOT_LAST                           STATUS_STUN_BASE + 0x00000003
#define STATUS_STUN_MAGIC_COOKIE_MISMATCH                          STATUS_STUN_BASE + 0x00000004
#define STATUS_STUN_INVALID_ADDRESS_ATTRIBUTE_LENGTH               STATUS_STUN_BASE + 0x00000005
#define STATUS_STUN_INVALID_USERNAME_ATTRIBUTE_LENGTH              STATUS_STUN_BASE + 0x00000006
#define STATUS_STUN_INVALID_MESSAGE_INTEGRITY_ATTRIBUTE_LENGTH     STATUS_STUN_BASE + 0x00000007
#define STATUS_STUN_INVALID_FINGERPRINT_ATTRIBUTE_LENGTH           STATUS_STUN_BASE + 0x00000008
#define STATUS_STUN_MULTIPLE_MESSAGE_INTEGRITY_ATTRIBUTES          STATUS_STUN_BASE + 0x00000009
#define STATUS_STUN_MULTIPLE_FINGERPRINT_ATTRIBUTES                STATUS_STUN_BASE + 0x0000000A
#define STATUS_STUN_ATTRIBUTES_AFTER_FINGERPRINT_MESSAGE_INTEGRITY STATUS_STUN_BASE + 0x0000000B
#define STATUS_STUN_MESSAGE_INTEGRITY_AFTER_FINGERPRINT            STATUS_STUN_BASE + 0x0000000C
#define STATUS_STUN_MAX_ATTRIBUTE_COUNT                            STATUS_STUN_BASE + 0x0000000D
#define STATUS_STUN_MESSAGE_INTEGRITY_MISMATCH                     STATUS_STUN_BASE + 0x0000000E
#define STATUS_STUN_FINGERPRINT_MISMATCH                           STATUS_STUN_BASE + 0x0000000F
#define STATUS_STUN_INVALID_PRIORITY_ATTRIBUTE_LENGTH              STATUS_STUN_BASE + 0x00000010
#define STATUS_STUN_INVALID_USE_CANDIDATE_ATTRIBUTE_LENGTH         STATUS_STUN_BASE + 0x00000011
#define STATUS_STUN_INVALID_LIFETIME_ATTRIBUTE_LENGTH              STATUS_STUN_BASE + 0x00000012
#define STATUS_STUN_INVALID_REQUESTED_TRANSPORT_ATTRIBUTE_LENGTH   STATUS_STUN_BASE + 0x00000013
#define STATUS_STUN_INVALID_REALM_ATTRIBUTE_LENGTH                 STATUS_STUN_BASE + 0x00000014
#define STATUS_STUN_INVALID_NONCE_ATTRIBUTE_LENGTH                 STATUS_STUN_BASE + 0x00000015
#define STATUS_STUN_INVALID_ERROR_CODE_ATTRIBUTE_LENGTH            STATUS_STUN_BASE + 0x00000016
#define STATUS_STUN_INVALID_ICE_CONTROL_ATTRIBUTE_LENGTH           STATUS_STUN_BASE + 0x00000017
#define STATUS_STUN_INVALID_CHANNEL_NUMBER_ATTRIBUTE_LENGTH        STATUS_STUN_BASE + 0x00000018
#define STATUS_STUN_INVALID_CHANGE_REQUEST_ATTRIBUTE_LENGTH        STATUS_STUN_BASE + 0x00000019
#define STATUS_STUN_ATTRIBUTE_LENGTH_EXCEEDED_BUFFER_SIZE          STATUS_STUN_BASE + 0x0000001A
#define STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND                    STATUS_STUN_BASE + 0x0000001B
#define STATUS_STUN_USERNAME_MISMATCH                              STATUS_STUN_BASE + 0x0000001C
#define STATUS_STUN_USERNAME_NOT_FOUND                             STATUS_STUN_BASE + 0x0000001D
/*!@} */

/////////////////////////////////////////////////////
/// Networking related status codes
/////////////////////////////////////////////////////

/*! \addtogroup NetworkingStatusCodes
 * WEBRTC Networking related codes. Values are derived from STATUS_NETWORKING_BASE (0x58000000)
 *  @{
 */
#define STATUS_NETWORKING_BASE                     STATUS_STUN_BASE + 0x01000000
#define STATUS_GET_LOCAL_IP_ADDRESSES_FAILED       STATUS_NETWORKING_BASE + 0x00000016
#define STATUS_CREATE_UDP_SOCKET_FAILED            STATUS_NETWORKING_BASE + 0x00000017
#define STATUS_BINDING_SOCKET_FAILED               STATUS_NETWORKING_BASE + 0x00000018
#define STATUS_GET_PORT_NUMBER_FAILED              STATUS_NETWORKING_BASE + 0x00000019
#define STATUS_SEND_DATA_FAILED                    STATUS_NETWORKING_BASE + 0x0000001a
#define STATUS_RESOLVE_HOSTNAME_FAILED             STATUS_NETWORKING_BASE + 0x0000001b
#define STATUS_HOSTNAME_NOT_FOUND                  STATUS_NETWORKING_BASE + 0x0000001c
#define STATUS_SOCKET_CONNECT_FAILED               STATUS_NETWORKING_BASE + 0x0000001d
#define STATUS_CREATE_SSL_FAILED                   STATUS_NETWORKING_BASE + 0x0000001e
#define STATUS_SSL_CONNECTION_FAILED               STATUS_NETWORKING_BASE + 0x0000001f
#define STATUS_SECURE_SOCKET_READ_FAILED           STATUS_NETWORKING_BASE + 0x00000020
#define STATUS_SOCKET_CONNECTION_NOT_READY_TO_SEND STATUS_NETWORKING_BASE + 0x00000021
#define STATUS_SOCKET_CONNECTION_CLOSED_ALREADY    STATUS_NETWORKING_BASE + 0x00000022
#define STATUS_SOCKET_SET_SEND_BUFFER_SIZE_FAILED  STATUS_NETWORKING_BASE + 0x00000023
#define STATUS_GET_SOCKET_FLAG_FAILED              STATUS_NETWORKING_BASE + 0x00000024
#define STATUS_SET_SOCKET_FLAG_FAILED              STATUS_NETWORKING_BASE + 0x00000025
#define STATUS_CLOSE_SOCKET_FAILED                 STATUS_NETWORKING_BASE + 0x00000026
#define STATUS_CREATE_SOCKET_PAIR_FAILED           STATUS_NETWORKING_BASE + 0x00000027
#define STATUS_SOCKET_WRITE_FAILED                 STATUS_NETWORKING_BASE + 0X00000028
#define STATUS_INVALID_ADDRESS_LENGTH              STATUS_NETWORKING_BASE + 0X00000029
#define STATUS_AWS_LC_FIPS_MODE_MISMATCH           STATUS_NETWORKING_BASE + 0x0000002a
#define STATUS_AWS_LC_TLS_LIBRARY_MISMATCH         STATUS_NETWORKING_BASE + 0x0000002b

/*!@} */

/////////////////////////////////////////////////////
/// DTLS related status codes
/////////////////////////////////////////////////////

/*! \addtogroup DTLSStatusCodes
 * WEBRTC DTLS related codes. Values are derived from STATUS_DTLS_BASE (0x59000000)
 *  @{
 */
#define STATUS_DTLS_BASE                                  STATUS_NETWORKING_BASE + 0x01000000
#define STATUS_CERTIFICATE_GENERATION_FAILED              STATUS_DTLS_BASE + 0x00000001
#define STATUS_SSL_CTX_CREATION_FAILED                    STATUS_DTLS_BASE + 0x00000002
#define STATUS_SSL_REMOTE_CERTIFICATE_VERIFICATION_FAILED STATUS_DTLS_BASE + 0x00000003
#define STATUS_SSL_PACKET_BEFORE_DTLS_READY               STATUS_DTLS_BASE + 0x00000004
#define STATUS_SSL_UNKNOWN_SRTP_PROFILE                   STATUS_DTLS_BASE + 0x00000005
#define STATUS_SSL_INVALID_CERTIFICATE_BITS               STATUS_DTLS_BASE + 0x00000006
#define STATUS_DTLS_SESSION_ALREADY_FREED                 STATUS_DTLS_BASE + 0x00000007
/*!@} */

/////////////////////////////////////////////////////
/// ICE/TURN related status codes
/////////////////////////////////////////////////////

/*! \addtogroup ICEStatusCodes
 * WEBRTC ICE related codes. Values are derived from STATUS_ICE_BASE (0x5a000000)
 *  @{
 */
#define STATUS_ICE_BASE                                                    STATUS_DTLS_BASE + 0x01000000
#define STATUS_ICE_AGENT_NO_SELECTED_CANDIDATE_AVAILABLE                   STATUS_ICE_BASE + 0x00000001
#define STATUS_ICE_CANDIDATE_STRING_MISSING_PORT                           STATUS_ICE_BASE + 0x00000002
#define STATUS_ICE_CANDIDATE_STRING_MISSING_IP                             STATUS_ICE_BASE + 0x00000003
#define STATUS_ICE_CANDIDATE_STRING_INVALID_IP                             STATUS_ICE_BASE + 0x00000004
#define STATUS_ICE_CANDIDATE_STRING_IS_TCP                                 STATUS_ICE_BASE + 0x00000005
#define STATUS_ICE_FAILED_TO_COMPUTE_MD5_FOR_LONG_TERM_CREDENTIAL          STATUS_ICE_BASE + 0x00000006
#define STATUS_ICE_URL_INVALID_PREFIX                                      STATUS_ICE_BASE + 0x00000007
#define STATUS_ICE_URL_TURN_MISSING_USERNAME                               STATUS_ICE_BASE + 0x00000008
#define STATUS_ICE_URL_TURN_MISSING_CREDENTIAL                             STATUS_ICE_BASE + 0x00000009
#define STATUS_ICE_AGENT_STATE_CHANGE_FAILED                               STATUS_ICE_BASE + 0x0000000a
#define STATUS_ICE_NO_LOCAL_CANDIDATE_AVAILABLE_AFTER_GATHERING_TIMEOUT    STATUS_ICE_BASE + 0x0000000b
#define STATUS_ICE_AGENT_TERMINATED_ALREADY                                STATUS_ICE_BASE + 0x0000000c
#define STATUS_ICE_NO_CONNECTED_CANDIDATE_PAIR                             STATUS_ICE_BASE + 0x0000000d
#define STATUS_ICE_CANDIDATE_PAIR_LIST_EMPTY                               STATUS_ICE_BASE + 0x0000000e
#define STATUS_ICE_NOMINATED_CANDIDATE_NOT_CONNECTED                       STATUS_ICE_BASE + 0x00000010
#define STATUS_ICE_CANDIDATE_INIT_MALFORMED                                STATUS_ICE_BASE + 0x00000011
#define STATUS_ICE_CANDIDATE_MISSING_CANDIDATE                             STATUS_ICE_BASE + 0x00000012
#define STATUS_ICE_FAILED_TO_NOMINATE_CANDIDATE_PAIR                       STATUS_ICE_BASE + 0x00000013
#define STATUS_ICE_MAX_REMOTE_CANDIDATE_COUNT_EXCEEDED                     STATUS_ICE_BASE + 0x00000014
#define STATUS_ICE_URL_MALFORMED                                           STATUS_ICE_BASE + 0x00000015
#define STATUS_ICE_URL_STUNS_IP_LITERAL_NOT_ALLOWED                        STATUS_ICE_BASE + 0x00000016
#define STATUS_ICE_INVALID_STATE                                           STATUS_ICE_BASE + 0x0000001c
#define STATUS_ICE_NO_LOCAL_HOST_CANDIDATE_AVAILABLE                       STATUS_ICE_BASE + 0x0000001d
#define STATUS_ICE_NO_NOMINATED_VALID_CANDIDATE_PAIR_AVAILABLE             STATUS_ICE_BASE + 0x0000001e
#define STATUS_TURN_CONNECTION_NO_HOST_INTERFACE_FOUND                     STATUS_ICE_BASE + 0x0000001f
#define STATUS_TURN_CONNECTION_STATE_TRANSITION_TIMEOUT                    STATUS_ICE_BASE + 0x00000020
#define STATUS_TURN_CONNECTION_FAILED_TO_CREATE_PERMISSION                 STATUS_ICE_BASE + 0x00000021
#define STATUS_TURN_CONNECTION_FAILED_TO_BIND_CHANNEL                      STATUS_ICE_BASE + 0x00000022
#define STATUS_TURN_NEW_DATA_CHANNEL_MSG_HEADER_BEFORE_PREVIOUS_MSG_FINISH STATUS_ICE_BASE + 0x00000023
#define STATUS_TURN_MISSING_CHANNEL_DATA_HEADER                            STATUS_ICE_BASE + 0x00000024
#define STATUS_ICE_FAILED_TO_RECOVER_FROM_DISCONNECTION                    STATUS_ICE_BASE + 0x00000025
#define STATUS_ICE_NO_AVAILABLE_ICE_CANDIDATE_PAIR                         STATUS_ICE_BASE + 0x00000026
#define STATUS_TURN_CONNECTION_PEER_NOT_USABLE                             STATUS_ICE_BASE + 0x00000027
#define STATUS_ICE_SERVER_INDEX_INVALID                                    STATUS_ICE_BASE + 0x00000028
#define STATUS_ICE_CANDIDATE_STRING_MISSING_TYPE                           STATUS_ICE_BASE + 0x00000029
#define STATUS_TURN_CONNECTION_ALLOCATION_FAILED                           STATUS_ICE_BASE + 0x0000002a
#define STATUS_TURN_INVALID_STATE                                          STATUS_ICE_BASE + 0x0000002b
#define STATUS_TURN_CONNECTION_GET_CREDENTIALS_FAILED                      STATUS_ICE_BASE + 0x0000002c
#define STATUS_FAILED_TO_INIT_RELAY_CANDIDATES                             STATUS_ICE_BASE + 0x0000002d
#define STATUS_TURN_CONNECTION_CREDENTIALS_REJECTED                        STATUS_ICE_BASE + 0x0000002e
#define STATUS_ICE_SERVERS_FINAL                                           STATUS_ICE_BASE + 0x0000002f
#define STATUS_ICE_CONSENT_EXPIRED                                         STATUS_ICE_BASE + 0x00000030
#define STATUS_ICE_RESTART_ALREADY_RUNNING                                 STATUS_ICE_BASE + 0x00000031
#define STATUS_ICE_RESTART_STALE_ANSWER                                    STATUS_ICE_BASE + 0x00000032

/*!@} */

/////////////////////////////////////////////////////
/// SRTP related status codes
/////////////////////////////////////////////////////

/*! \addtogroup SRTPStatusCodes
 * WEBRTC SRTP related codes. Values are derived from STATUS_SRTP_BASE (0x5b000000)
 *  @{
 */
#define STATUS_SRTP_BASE                             STATUS_ICE_BASE + 0x01000000
#define STATUS_SRTP_DECRYPT_FAILED                   STATUS_SRTP_BASE + 0x00000001
#define STATUS_SRTP_ENCRYPT_FAILED                   STATUS_SRTP_BASE + 0x00000002
#define STATUS_SRTP_TRANSMIT_SESSION_CREATION_FAILED STATUS_SRTP_BASE + 0x00000003
#define STATUS_SRTP_RECEIVE_SESSION_CREATION_FAILED  STATUS_SRTP_BASE + 0x00000004
#define STATUS_SRTP_INIT_FAILED                      STATUS_SRTP_BASE + 0x00000005
#define STATUS_SRTP_NOT_READY_YET                    STATUS_SRTP_BASE + 0x00000006
/*!@} */

/////////////////////////////////////////////////////
/// RTP related status codes
/////////////////////////////////////////////////////

/*! \addtogroup RTPStatusCodes
 * WEBRTC RTP related codes. Values are derived from STATUS_RTP_BASE (0x5c000000)
 *  @{
 */
#define STATUS_RTP_BASE                     STATUS_SRTP_BASE + 0x01000000
#define STATUS_RTP_INPUT_PACKET_TOO_SMALL   STATUS_RTP_BASE + 0x00000001
#define STATUS_RTP_INPUT_MTU_TOO_SMALL      STATUS_RTP_BASE + 0x00000002
#define STATUS_RTP_INVALID_NALU             STATUS_RTP_BASE + 0x00000003
#define STATUS_RTP_INVALID_EXTENSION_LEN    STATUS_RTP_BASE + 0x00000004
#define STATUS_RTP_OUTBOUND_FRAME_TOO_LARGE STATUS_RTP_BASE + 0x00000005
#define STATUS_RTP_INBOUND_FRAME_TOO_LARGE  STATUS_RTP_BASE + 0x00000006
/*!@} */

/////////////////////////////////////////////////////
/// Signaling related status codes
/////////////////////////////////////////////////////

/*! \addtogroup SignalingStatusCodes
 * WEBRTC Signaling related codes. Values are derived from STATUS_SIGNALING_BASE (0x5d000000)
 *  @{
 */
#define STATUS_SIGNALING_BASE                                      STATUS_RTP_BASE + 0x01000000
#define STATUS_SIGNALING_INVALID_READY_STATE                       STATUS_SIGNALING_BASE + 0x00000001
#define STATUS_SIGNALING_GET_TOKEN_CALL_FAILED                     STATUS_SIGNALING_BASE + 0x00000002
#define STATUS_SIGNALING_DESCRIBE_CALL_FAILED                      STATUS_SIGNALING_BASE + 0x00000003
#define STATUS_SIGNALING_CREATE_CALL_FAILED                        STATUS_SIGNALING_BASE + 0x00000004
#define STATUS_SIGNALING_GET_ENDPOINT_CALL_FAILED                  STATUS_SIGNALING_BASE + 0x00000005
#define STATUS_SIGNALING_GET_ICE_CONFIG_CALL_FAILED                STATUS_SIGNALING_BASE + 0x00000006
#define STATUS_SIGNALING_READY_CALLBACK_FAILED                     STATUS_SIGNALING_BASE + 0x00000007
#define STATUS_SIGNALING_CONNECT_CALL_FAILED                       STATUS_SIGNALING_BASE + 0x00000008
#define STATUS_SIGNALING_CONNECTED_CALLBACK_FAILED                 STATUS_SIGNALING_BASE + 0x00000009
#define STATUS_SIGNALING_INVALID_CHANNEL_INFO_VERSION              STATUS_SIGNALING_BASE + 0x0000000A
#define STATUS_SIGNALING_INVALID_SIGNALING_CALLBACKS_VERSION       STATUS_SIGNALING_BASE + 0x0000000B
#define STATUS_SIGNALING_INVALID_CHANNEL_NAME_LENGTH               STATUS_SIGNALING_BASE + 0x0000000C
#define STATUS_SIGNALING_INVALID_CHANNEL_ARN_LENGTH                STATUS_SIGNALING_BASE + 0x0000000D
#define STATUS_SIGNALING_INVALID_REGION_LENGTH                     STATUS_SIGNALING_BASE + 0x0000000E
#define STATUS_SIGNALING_INVALID_CPL_LENGTH                        STATUS_SIGNALING_BASE + 0x0000000F
#define STATUS_SIGNALING_INVALID_CERTIFICATE_PATH_LENGTH           STATUS_SIGNALING_BASE + 0x00000010
#define STATUS_SIGNALING_INVALID_AGENT_POSTFIX_LENGTH              STATUS_SIGNALING_BASE + 0x00000011
#define STATUS_SIGNALING_INVALID_AGENT_LENGTH                      STATUS_SIGNALING_BASE + 0x00000012
#define STATUS_SIGNALING_INVALID_KMS_KEY_LENGTH                    STATUS_SIGNALING_BASE + 0x00000013
#define STATUS_SIGNALING_LWS_CREATE_CONTEXT_FAILED                 STATUS_SIGNALING_BASE + 0x00000014
#define STATUS_SIGNALING_LWS_CLIENT_CONNECT_FAILED                 STATUS_SIGNALING_BASE + 0x00000015
#define STATUS_SIGNALING_CHANNEL_BEING_DELETED                     STATUS_SIGNALING_BASE + 0x00000016
#define STATUS_SIGNALING_INVALID_CLIENT_INFO_VERSION               STATUS_SIGNALING_BASE + 0x00000017
#define STATUS_SIGNALING_INVALID_CLIENT_INFO_CLIENT_LENGTH         STATUS_SIGNALING_BASE + 0x00000018
#define STATUS_SIGNALING_MAX_ICE_CONFIG_COUNT                      STATUS_SIGNALING_BASE + 0x00000019
#define STATUS_SIGNALING_MAX_ICE_URI_COUNT                         STATUS_SIGNALING_BASE + 0x0000001A
#define STATUS_SIGNALING_MAX_ICE_URI_LEN                           STATUS_SIGNALING_BASE + 0x0000001B
#define STATUS_SIGNALING_NO_CONFIG_SPECIFIED                       STATUS_SIGNALING_BASE + 0x0000001C
#define STATUS_SIGNALING_INVALID_ICE_CONFIG_INFO_VERSION           STATUS_SIGNALING_BASE + 0x0000001D
#define STATUS_SIGNALING_NO_CONFIG_URI_SPECIFIED                   STATUS_SIGNALING_BASE + 0x0000001E
#define STATUS_SIGNALING_NO_ARN_RETURNED_ON_CREATE                 STATUS_SIGNALING_BASE + 0x0000001F
#define STATUS_SIGNALING_MISSING_ENDPOINTS_IN_GET_ENDPOINT         STATUS_SIGNALING_BASE + 0x00000020
#define STATUS_SIGNALING_INVALID_MESSAGE_TYPE                      STATUS_SIGNALING_BASE + 0x00000021
#define STATUS_SIGNALING_INVALID_SIGNALING_MESSAGE_VERSION         STATUS_SIGNALING_BASE + 0x00000022
#define STATUS_SIGNALING_NO_PEER_CLIENT_ID_IN_MESSAGE              STATUS_SIGNALING_BASE + 0x00000023
#define STATUS_SIGNALING_MESSAGE_DELIVERY_FAILED                   STATUS_SIGNALING_BASE + 0x00000024
#define STATUS_SIGNALING_MAX_MESSAGE_LEN_AFTER_ENCODING            STATUS_SIGNALING_BASE + 0x00000025
#define STATUS_SIGNALING_RECEIVE_BINARY_DATA_NOT_SUPPORTED         STATUS_SIGNALING_BASE + 0x00000026
#define STATUS_SIGNALING_RECEIVE_EMPTY_DATA_NOT_SUPPORTED          STATUS_SIGNALING_BASE + 0x00000027
#define STATUS_SIGNALING_RECEIVED_MESSAGE_LARGER_THAN_MAX_DATA_LEN STATUS_SIGNALING_BASE + 0x00000028
#define STATUS_SIGNALING_INVALID_PAYLOAD_LEN_IN_MESSAGE            STATUS_SIGNALING_BASE + 0x00000029
#define STATUS_SIGNALING_NO_PAYLOAD_IN_MESSAGE                     STATUS_SIGNALING_BASE + 0x0000002A
#define STATUS_SIGNALING_DUPLICATE_MESSAGE_BEING_SENT              STATUS_SIGNALING_BASE + 0x0000002B
#define STATUS_SIGNALING_ICE_TTL_LESS_THAN_GRACE_PERIOD            STATUS_SIGNALING_BASE + 0x0000002C
#define STATUS_SIGNALING_DISCONNECTED_CALLBACK_FAILED              STATUS_SIGNALING_BASE + 0x0000002D
#define STATUS_SIGNALING_INVALID_MESSAGE_TTL_VALUE                 STATUS_SIGNALING_BASE + 0x0000002E
#define STATUS_SIGNALING_ICE_CONFIG_REFRESH_FAILED                 STATUS_SIGNALING_BASE + 0x0000002F
#define STATUS_SIGNALING_RECONNECT_FAILED                          STATUS_SIGNALING_BASE + 0x00000030
#define STATUS_SIGNALING_DELETE_CALL_FAILED                        STATUS_SIGNALING_BASE + 0x00000031
#define STATUS_SIGNALING_INVALID_METRICS_VERSION                   STATUS_SIGNALING_BASE + 0x00000032
#define STATUS_SIGNALING_INVALID_CLIENT_INFO_CACHE_FILE_PATH_LEN   STATUS_SIGNALING_BASE + 0x00000033
#define STATUS_SIGNALING_LWS_CALL_FAILED                           STATUS_SIGNALING_BASE + 0x00000034
#define STATUS_SIGNALING_INVALID_STREAM_ARN_LENGTH                 STATUS_SIGNALING_BASE + 0x00000035
#define STATUS_SIGNALING_MISMATCH_MEDIA_STORAGE_CONFIG             STATUS_SIGNALING_BASE + 0x00000036
#define STATUS_SIGNALING_UPDATE_MEDIA_STORAGE_CONFIG               STATUS_SIGNALING_BASE + 0x00000037
#define STATUS_SIGNALING_MEDIA_STORAGE_DISABLED                    STATUS_SIGNALING_BASE + 0x00000038
#define STATUS_SIGNALING_INVALID_CHANNEL_ARN                       STATUS_SIGNALING_BASE + 0x00000039
#define STATUS_SIGNALING_JOIN_SESSION_CALL_FAILED                  STATUS_SIGNALING_BASE + 0x0000004a
#define STATUS_SIGNALING_JOIN_SESSION_CONNECTED_FAILED             STATUS_SIGNALING_BASE + 0x0000004b
#define STATUS_SIGNALING_DESCRIBE_MEDIA_CALL_FAILED                STATUS_SIGNALING_BASE + 0x0000004c
#define STATUS_SIGNALING_FREE_FROM_CALLBACK                        STATUS_SIGNALING_BASE + 0x0000004d
#define STATUS_SIGNALING_FREE_IN_PROGRESS                          STATUS_SIGNALING_BASE + 0x0000004e

/*!@} */

/////////////////////////////////////////////////////
/// Peer connection related status codes
/////////////////////////////////////////////////////

/*! \addtogroup PeerConnectionStatusCodes
 * WEBRTC STUN related codes. Values are derived from STATUS_PEERCONNECTION_BASE
 * (0x5e000000)
 *  @{
 */
#define STATUS_PEERCONNECTION_BASE                                     STATUS_SIGNALING_BASE + 0x01000000
#define STATUS_PEERCONNECTION_CREATE_ANSWER_WITHOUT_REMOTE_DESCRIPTION STATUS_PEERCONNECTION_BASE + 0x00000001
#define STATUS_PEERCONNECTION_CODEC_INVALID                            STATUS_PEERCONNECTION_BASE + 0x00000002
#define STATUS_PEERCONNECTION_CODEC_MAX_EXCEEDED                       STATUS_PEERCONNECTION_BASE + 0x00000003
#define STATUS_PEERCONNECTION_EARLY_DNS_RESOLUTION_FAILED              STATUS_PEERCONNECTION_BASE + 0x00000004
/*!@} */

/////////////////////////////////////////////////////
/// SCTP related status codes
/////////////////////////////////////////////////////

/*! \addtogroup SCTPStatusCodes
 * WEBRTC SCTP related codes. Values are derived from STATUS_SCTP_BASE (0x5f000000)
 *  @{
 */
#define STATUS_SCTP_BASE                       STATUS_PEERCONNECTION_BASE + 0x01000000
#define STATUS_SCTP_SESSION_SETUP_FAILED       STATUS_SCTP_BASE + 0x00000001
#define STATUS_SCTP_INVALID_DCEP_PACKET        STATUS_SCTP_BASE + 0x00000002
#define STATUS_SCTP_SENDV_FAILED               STATUS_SCTP_BASE + 0x00000003
#define STATUS_SCTP_STREAM_ID_IN_USE           STATUS_SCTP_BASE + 0x00000004
#define STATUS_SCTP_OUTBOUND_MESSAGE_TOO_LARGE STATUS_SCTP_BASE + 0x00000005
/*!@} */

/////////////////////////////////////////////////////
/// RTCP related status codes
/////////////////////////////////////////////////////

/*! \addtogroup RTCPStatusCodes
 * WEBRTC RTCP related codes. Values are derived from STATUS_RTCP_BASE (0x60000000)
 *  @{
 */
#define STATUS_RTCP_BASE                         STATUS_SCTP_BASE + 0x01000000
#define STATUS_RTCP_INPUT_PACKET_TOO_SMALL       STATUS_RTCP_BASE + 0x00000001
#define STATUS_RTCP_INPUT_PACKET_INVALID_VERSION STATUS_RTCP_BASE + 0x00000002
#define STATUS_RTCP_INPUT_PACKET_LEN_MISMATCH    STATUS_RTCP_BASE + 0x00000003
#define STATUS_RTCP_INPUT_NACK_LIST_INVALID      STATUS_RTCP_BASE + 0x00000004
#define STATUS_RTCP_INPUT_SSRC_INVALID           STATUS_RTCP_BASE + 0x00000005
#define STATUS_RTCP_INPUT_PARTIAL_PACKET         STATUS_RTCP_BASE + 0x00000006
#define STATUS_RTCP_INPUT_REMB_TOO_SMALL         STATUS_RTCP_BASE + 0x00000007
#define STATUS_RTCP_INPUT_REMB_INVALID           STATUS_RTCP_BASE + 0x00000008
#define STATUS_RTCP_PLI_NOT_NEGOTIATED           STATUS_RTCP_BASE + 0x00000009
/*!@} */

/////////////////////////////////////////////////////
/// Rolling buffer related status codes
/////////////////////////////////////////////////////

/*! \addtogroup RollingBufferStatusCodes
 * WEBRTC Rolling Buffer related codes. Values are derived from STATUS_ROLLING_BUFFER_BASE
 * (0x61000000)
 *  @{
 */
#define STATUS_ROLLING_BUFFER_BASE         STATUS_RTCP_BASE + 0x01000000
#define STATUS_ROLLING_BUFFER_NOT_IN_RANGE STATUS_ROLLING_BUFFER_BASE + 0x00000001
/*!@} */

/////////////////////////////////////////////////////
/// Lengths of different character arrays
/////////////////////////////////////////////////////

/*! \addtogroup NameLengths
 * Lengths of some string members of different structures
 *  @{
 */

/**
 * Maximum allowed channel name length
 */
#define MAX_CHANNEL_NAME_LEN 256

/**
 * Maximum allowed signaling client ID length
 */
#define MAX_SIGNALING_CLIENT_ID_LEN 256

/**
 * Maximum allowed ICE configuration user name length
 * https://docs.aws.amazon.com/kinesisvideostreams/latest/dg/API_AWSAcuitySignalingService_GetIceServerConfig.html#API_AWSAcuitySignalingService_GetIceServerConfig_RequestSyntax
 */
#define MAX_ICE_CONFIG_USER_NAME_LEN 256

/**
 * Buffer length for ICE configuration user name, including null terminator.
 *
 * \sa MAX_ICE_CONFIG_USER_NAME_LEN
 */
#define MAX_ICE_CONFIG_USER_NAME_BUFFER_LEN (MAX_ICE_CONFIG_USER_NAME_LEN + 1)

/**
 * Maximum allowed ICE configuration password length
 *
 * \sa https://docs.aws.amazon.com/kinesisvideostreams/latest/dg/API_signaling_IceServer.html#KinesisVideo-Type-signaling_IceServer-Password
 */
#define MAX_ICE_CONFIG_CREDENTIAL_LEN 256

/**
 * Buffer length for ICE configuration password, including null terminator.
 *
 * \sa MAX_ICE_CONFIG_USER_NAME_LEN
 */
#define MAX_ICE_CONFIG_CREDENTIAL_BUFFER_LEN (MAX_ICE_CONFIG_CREDENTIAL_LEN + 1)

/**
 * Maximum allowed signaling URI length
 */
#define MAX_SIGNALING_ENDPOINT_URI_LEN 512

/**
 * Maximum allowed Control Plane URI length
 */
#define MAX_CONTROL_PLANE_URI_CHAR_LEN 256

/**
 * Maximum allowed correlation ID length
 */
#define MAX_CORRELATION_ID_LEN 256

/**
 * Maximum allowed error string length
 */
#define MAX_ERROR_TYPE_STRING_LEN 256

/**
 * Maximum allowed code string length
 */
#define MAX_STATUS_CODE_STRING_LEN 8

/**
 * Maximum allowed message description length
 */
#define MAX_MESSAGE_DESCRIPTION_LEN 1024

/**
 * Maximum length of SDP member in RtcSessionDescriptionInit.
 *
 * When KVS_SIGNALING_MESSAGE_LEN is set via CMake, it specifies the maximum signaling
 * message size (on-wire). The decoded SDP buffer is derived from it:
 * (KVS_SIGNALING_MESSAGE_LEN - 1024) * 3/4, accounting for base64 overhead and JSON
 * envelope. When not set, defaults preserve backward compatibility (25000/18750).
 */
#ifdef KVS_SIGNALING_MESSAGE_LEN
#define MAX_SESSION_DESCRIPTION_INIT_SDP_LEN ((KVS_SIGNALING_MESSAGE_LEN - 1024) * 3 / 4)
#else
#define MAX_SESSION_DESCRIPTION_INIT_SDP_LEN 25000
#endif

/**
 * Maximum length of a MediaStream's ID
 */
#define MAX_MEDIA_STREAM_ID_LEN 255

/**
 * Max certificates an RtcConfiguration can accept
 */
#define MAX_RTCCONFIGURATION_CERTIFICATES 3

/**
 * Max key exchange groups in KvsRtcConfiguration.dtlsKeyExchangeGroups
 */
#define MAX_DTLS_KEY_EXCHANGE_GROUPS 8

/**
 * DTLS key exchange groups for KvsRtcConfiguration.dtlsKeyExchangeGroups (IANA TLS NamedGroup values)
 */
#define DTLS_KEY_EXCHANGE_GROUP_SECP256R1 23
#define DTLS_KEY_EXCHANGE_GROUP_SECP384R1 24
#define DTLS_KEY_EXCHANGE_GROUP_SECP521R1 25
#define DTLS_KEY_EXCHANGE_GROUP_X25519    29
#define DTLS_KEY_EXCHANGE_GROUP_X448      30

/**
 * Maximum length of a MediaStream's Track ID
 */
#define MAX_MEDIA_STREAM_TRACK_ID_LEN 255

/**
 * Maximum length of candidate member of ICECandidateInit
 */
#define MAX_ICE_CANDIDATE_INIT_CANDIDATE_LEN 255

/**
 * Maximum length of DataChannel name
 */
#define MAX_DATA_CHANNEL_NAME_LEN 255

/**
 * Maximum length of DataChannel Protocol
 */
#define MAX_DATA_CHANNEL_PROTOCOL_LEN 255

/**
 * Largest data channel message this side can send in a single message. dataChannelSend() rejects a larger message with
 * STATUS_SCTP_OUTBOUND_MESSAGE_TOO_LARGE. Set it with the CMake option -DMAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES=N
 * (2048-262144), and test that the other side can receive that size.
 */
#ifndef MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES
#define MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES (64 * 1024)
#endif

/**
 * Maximum length of signaling message.
 *
 * When KVS_SIGNALING_MESSAGE_LEN is set, this equals KVS_SIGNALING_MESSAGE_LEN directly
 * (the user-configured value represents this on-wire signaling message size).
 * When not set, preserves the legacy default of 18750 for backward compatibility.
 * Do not override independently; set KVS_SIGNALING_MESSAGE_LEN instead.
 */
#ifdef KVS_SIGNALING_MESSAGE_LEN
#define MAX_SIGNALING_MESSAGE_LEN KVS_SIGNALING_MESSAGE_LEN
#else
#define MAX_SIGNALING_MESSAGE_LEN 18750
#endif
/*!@} */

/////////////////////////////////////////////////////
/// Structure version macros
/////////////////////////////////////////////////////

/*! \addtogroup StructureVersions
 * Lengths of some string members of different structures
 *  @{
 */
/**
 * Version of RtcPeerConnection structure
 */
#define PEER_CONNECTION_CURRENT_VERSION 0

/**
 * Version of ChannelInfo structure
 */
#define CHANNEL_INFO_CURRENT_VERSION 1

/**
 * Version of SignalingClientInfo structure
 */
#define SIGNALING_CLIENT_INFO_CURRENT_VERSION 2

/**
 * Version of SignalingClientCallbacks structure
 */
#define SIGNALING_CLIENT_CALLBACKS_CURRENT_VERSION 0

/**
 * Version of signaling client
 */
#define SIGNALING_CLIENT_CURRENT_VERSION 1

/**
 * Version of SignalingChannelDescription structure
 */
#define SIGNALING_CHANNEL_DESCRIPTION_CURRENT_VERSION 0

/**
 * Version of IceConfigInfo structure
 */
#define SIGNALING_ICE_CONFIG_INFO_CURRENT_VERSION 0

/**
 * Version of SignalingMessage structure
 */
#define SIGNALING_MESSAGE_CURRENT_VERSION 0

/**
 * Version of RtcIceMetrics structure
 */
#define RTC_ICE_METRICS_CURRENT_VERSION 0

/**
 * Version of RtcStreamMetrics structure
 */
#define RTC_STREAM_METRICS_CURRENT_VERSION 0

/**
 * Version of SignalingClientMetrics structure
 */
#define SIGNALING_CLIENT_METRICS_CURRENT_VERSION 1

/**
 * Version of PeerConnectionMetrics structure
 */
#define PEER_CONNECTION_METRICS_CURRENT_VERSION 0

/**
 * Version of KvsIceAgentMetrics structure
 */
#define ICE_AGENT_METRICS_CURRENT_VERSION 0

/*!@} */

/////////////////////////////////////////////////////
/// Count related macros
/////////////////////////////////////////////////////

/*! \addtogroup Counts
 * Counts of different structure members
 *  @{
 */
/**
 * Maximum number of ICE config URI allowed
 */
#define MAX_ICE_CONFIG_URI_COUNT 4

/**
 * Maximum number of ICE configs allowed
 */
#define MAX_ICE_CONFIG_COUNT 5

/**
 * Max ice servers for a RtcPeerConnection.
 * It is calculated as product of maximum number of ICE configurations and
 * maximum number of server URIs plus single STUN (1)
 */
#define MAX_ICE_SERVERS_COUNT (MAX_ICE_CONFIG_COUNT * MAX_ICE_CONFIG_URI_COUNT + 1)
/*!@} */

/////////////////////////////////////////////////////
/// Timeouts related macros
/////////////////////////////////////////////////////

/*! \addtogroup Timeouts
 * Timeouts for different activities in the stack
 *  @{
 */
/**
 * Default signaling creation timeout
 */
#define SIGNALING_CREATE_TIMEOUT (10 * HUNDREDS_OF_NANOS_IN_A_SECOND)

/**
 * Default connect sync API timeout
 */
#define SIGNALING_CONNECT_STATE_TIMEOUT (15 * HUNDREDS_OF_NANOS_IN_A_SECOND)

/**
 * Default disconnect sync API timeout
 */
#define SIGNALING_DISCONNECT_STATE_TIMEOUT (15 * HUNDREDS_OF_NANOS_IN_A_SECOND)

/**
 * Default refresh ICE server config API timeout
 */
#define SIGNALING_REFRESH_ICE_CONFIG_STATE_TIMEOUT (20 * HUNDREDS_OF_NANOS_IN_A_SECOND)

/**
 * Default signaling connection establishment timeout
 */
#define SIGNALING_CONNECT_TIMEOUT (5 * HUNDREDS_OF_NANOS_IN_A_SECOND)

/**
 * Default minimum number of threads in the threadpool for the SDK
 */
#define THREADPOOL_MIN_THREADS 3

/**
 * Default maximum number of threads in the threadpool for the SDK
 */
#define THREADPOOL_MAX_THREADS 10

/**
 * Env to set minimum number of threads in the threadpool for the KVS SDK
 */
#define WEBRTC_THREADPOOL_MIN_THREADS_ENV_VAR (PCHAR) "AWS_KVS_WEBRTC_THREADPOOL_MIN_THREADS"

/**
 * Env to set maximum number of threads in the threadpool for the SDK
 */
#define WEBRTC_THREADPOOL_MAX_THREADS_ENV_VAR (PCHAR) "AWS_KVS_WEBRTC_THREADPOOL_MAX_THREADS"

/**
 * Env to control whether to use dual stack endpoints, unset means false
 */
#define USE_DUAL_STACK_ENDPOINTS_ENV_VAR ((PCHAR) "KVS_DUALSTACK_ENDPOINTS")

/**
 * Envs to disable IPv4 or IPv6 TURN relay candidates
 */
#define DISABLE_IPV4_TURN_ENV_VAR ((PCHAR) "KVS_DISABLE_IPV4_TURN")
#define DISABLE_IPV6_TURN_ENV_VAR ((PCHAR) "KVS_DISABLE_IPV6_TURN")

#ifdef _WIN32
/**
 * Default timeout for sending data
 */
#define SIGNALING_SEND_TIMEOUT (15 * HUNDREDS_OF_NANOS_IN_A_SECOND)
#else
/**
 * Default timeout for sending data
 */
#define SIGNALING_SEND_TIMEOUT (5 * HUNDREDS_OF_NANOS_IN_A_SECOND)
#endif
/**
 * Default timeout for deleting a channel
 */
#define SIGNALING_DELETE_TIMEOUT (5 * HUNDREDS_OF_NANOS_IN_A_SECOND)

/**
 * Default signaling message alive time
 */
#define SIGNALING_DEFAULT_MESSAGE_TTL_VALUE (60 * HUNDREDS_OF_NANOS_IN_A_SECOND)

#define SIGNALING_JOIN_STORAGE_SESSION_WAIT_TIMEOUT (6 * HUNDREDS_OF_NANOS_IN_A_SECOND)

/**
 * Upper bound in bytes on a single media frame passed to writeFrame(). This is a safeguard for the sending device during
 * media transmission, not an RTP limit. writeFrame() packetizes, encrypts and sends the whole frame while holding the SRTP
 * session lock. The per-transceiver payload buffer also grows to the largest frame seen and keeps that size. Larger frames
 * are rejected with STATUS_RTP_OUTBOUND_FRAME_TOO_LARGE and nothing is sent.
 * Receivers can have a lower limit: libwebrtc browsers reassemble at most 2048 packets per frame (about 2.4 MB at the
 * default MTU). See docs/FRAME_SIZE_LIMITS.md.
 */
#define MAX_OUTBOUND_FRAME_SIZE_BYTES (5 * 1024 * 1024)

/**
 * Upper bound in bytes on a single media frame reassembled from received packets. This is a safeguard for the receiving device,
 * not an RTP limit. The jitter buffer keeps every packet of a frame until the frame is complete, and the per-transceiver frame
 * buffer grows to the largest frame received and keeps that size. Larger frames are rejected and the stream continues with the
 * next frame. Crossing the limit is logged with STATUS_RTP_INBOUND_FRAME_TOO_LARGE; no API returns it. See docs/FRAME_SIZE_LIMITS.md.
 */
#define MAX_INBOUND_FRAME_SIZE_BYTES (5 * 1024 * 1024)

/**
 * Default jitter buffer tolerated latency, frame will be dropped if it is out of window
 */
#define DEFAULT_JITTER_BUFFER_MAX_LATENCY (2000L * HUNDREDS_OF_NANOS_IN_A_MILLISECOND)
/*!@} */

/**
 * Valid ASCII characters for signaling channel name
 */
#define SIGNALING_VALID_NAME_CHARS "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_.-"

/**
 * Maximum sequence number in rtp packet/jitter buffer
 */
#define MAX_RTP_SEQUENCE_NUM ((UINT32) MAX_UINT16)

/**
 * Maximum timestamp in rtp packet/jitter buffer
 */
#define MAX_RTP_TIMESTAMP ((UINT32) MAX_UINT32)

/**
 * Parameterized string for KVS STUN Server
 */
#define KINESIS_VIDEO_STUN_URL_POSTFIX              "amazonaws.com"
#define KINESIS_VIDEO_STUN_URL_POSTFIX_CN           "amazonaws.com.cn"
#define KINESIS_VIDEO_STUN_URL_PREFIX               "stun."
#define KINESIS_VIDEO_STUN_URL_PREFIX_LENGTH        5
#define KINESIS_VIDEO_STUN_URL                      "stun:stun.kinesisvideo.%s.%s:443"
#define KINESIS_VIDEO_STUNS_URL                     "stuns:stun.kinesisvideo-fips.%s.%s:443"
#define KINESIS_VIDEO_STUN_URL_WITHOUT_PORT         "stun.kinesisvideo.%s.%s"
#define KINESIS_VIDEO_STUNS_URL_WITHOUT_PORT        "stun.kinesisvideo-fips.%s.%s"
#define KINESIS_VIDEO_DUALSTACK_STUN_URL_POSTFIX    "api.aws"
#define KINESIS_VIDEO_DUALSTACK_STUN_URL_POSTFIX_CN "api.amazonwebservices.com.cn"

/**
 * Default signaling SSL port
 */
#define SIGNALING_DEFAULT_SSL_PORT DEFAULT_SSL_PORT_NUMBER

/**
 * Default signaling non SSL port
 */
#define SIGNALING_DEFAULT_NON_SSL_PORT DEFAULT_NON_SSL_PORT_NUMBER

/* CHK_LOG_ERR_NV has been replaced with CHK_LOG_ERR. */
#define CHK_LOG_ERR_NV(condition) DLOGE("CHK_LOG_ERR_NV has been replaced with CHK_LOG_ERR");

/**
 * Signaling states default retry count. This will evaluate to the last call being made 20 seconds in which will hit a timeout first.
 */
#define SIGNALING_STATES_DEFAULT_RETRY_COUNT 1

/**
 * Signaling caching policy default TTL period
 */
#define SIGNALING_DEFAULT_API_CALL_CACHE_TTL (10 * HUNDREDS_OF_NANOS_IN_AN_HOUR)

/**
 * Signaling caching policy TTL period sentinel value which will force the default period.
 */
#define SIGNALING_API_CALL_CACHE_TTL_SENTINEL_VALUE 0

/**
 * Signaling caching policy TTL period sentinel value which will force the default period.
 */
#define CREATE_SIGNALING_CLIENT_RETRY_ATTEMPTS_SENTINEL_VALUE -1

/**
 * @brief Definition of the signaling client handle
 */
typedef UINT64 SIGNALING_CLIENT_HANDLE;
typedef SIGNALING_CLIENT_HANDLE* PSIGNALING_CLIENT_HANDLE;

/**
 * @brief This is a sentinel indicating an invalid handle value
 */
#ifndef INVALID_SIGNALING_CLIENT_HANDLE_VALUE
#define INVALID_SIGNALING_CLIENT_HANDLE_VALUE ((SIGNALING_CLIENT_HANDLE) INVALID_PIC_HANDLE_VALUE)
#endif

/**
 * @brief Checks for the handle validity
 */
#ifndef IS_VALID_SIGNALING_CLIENT_HANDLE
#define IS_VALID_SIGNALING_CLIENT_HANDLE(h) ((h) != INVALID_SIGNALING_CLIENT_HANDLE_VALUE)
#endif

////////////////////////////////////////////////
/// Public Enums
////////////////////////////////////////////////

/*! \addtogroup PublicEnums
 * @{
 */

/**
 * @brief RTC_PEER_CONNECTION_STATE Stats of RTC peer connection
 *
 * Reference: https://www.w3.org/TR/webrtc/#rtcpeerconnectionstate-enum
 */
typedef enum {
    RTC_PEER_CONNECTION_STATE_NONE = 0,         //!< Starting state of peer connection
    RTC_PEER_CONNECTION_STATE_NEW = 1,          //!< This state is set when ICE Agent is waiting for remote credential
    RTC_PEER_CONNECTION_STATE_CONNECTING = 2,   //!< This state is set when ICE agent checks connection
    RTC_PEER_CONNECTION_STATE_CONNECTED = 3,    //!< This state is set when CIE Agent is ready
    RTC_PEER_CONNECTION_STATE_DISCONNECTED = 4, //!< This state is set when ICE Agent is disconnected
    RTC_PEER_CONNECTION_STATE_FAILED = 5,       //!< This state is set when ICE Agent transitions to fail state
    RTC_PEER_CONNECTION_STATE_CLOSED = 6,       //!< This state leads to termination of streaming session
    RTC_PEER_CONNECTION_TOTAL_STATE_COUNT = 7,  //!< This state indicates maximum number of Peer connection states
} RTC_PEER_CONNECTION_STATE;

/**
 * The enum specifies the type of SDP being exchanged
 */
typedef enum {
    SDP_TYPE_OFFER = 1,  //!< SessionDescription is type offer
    SDP_TYPE_ANSWER = 2, //!< SessionDescription is type answer
} SDP_TYPE;

/**
 * @brief The enum specifies the type of track in the stream
 */
typedef enum {
    MEDIA_STREAM_TRACK_KIND_AUDIO = 1, //!< Audio track. Track information is set before add transceiver
    MEDIA_STREAM_TRACK_KIND_VIDEO = 2, //!< Video track. Track information is set before add transceiver
} MEDIA_STREAM_TRACK_KIND;

/**
 * @brief The enum specifies the codec types for audio and video tracks
 */
typedef enum {
    RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE = 1, //!< H264 video codec
    RTC_CODEC_OPUS = 2,                                                           //!< OPUS audio codec
    RTC_CODEC_VP8 = 3,                                                            //!< VP8 video codec.
    RTC_CODEC_MULAW = 4,                                                          //!< MULAW audio codec
    RTC_CODEC_ALAW = 5,                                                           //!< ALAW audio codec
    RTC_CODEC_UNKNOWN = 6,
    RTC_CODEC_H265 = 7, //!< H265 video codec
    // RTC_CODEC_MAX **MUST** be the last enum in the list **ALWAYS** and not assigned a value
    RTC_CODEC_MAX //!< Placeholder for max number of supported codecs
} RTC_CODEC;

/**
 * @brief ICE_TRANSPORT_POLICY restrict which ICE candidates are used in a session.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcicetransportpolicy
 */
typedef enum {
    ICE_TRANSPORT_POLICY_RELAY = 1, //!< The ICE Agent uses only media relay candidates such as candidates
                                    //!< passing through a TURN server

    ICE_TRANSPORT_POLICY_ALL = 2, //!< The ICE Agent can use any type of candidate when this value is specified.
} ICE_TRANSPORT_POLICY;

/**
 * @brief RTC_RTP_TRANSCEIVER_DIRECTION indicates direction of a transceiver
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcrtptransceiverdirection
 */
typedef enum {
    RTC_RTP_TRANSCEIVER_DIRECTION_UNINITIALIZED = 0, //!< Will use the default "sendrecv" after initialization
    RTC_RTP_TRANSCEIVER_DIRECTION_SENDRECV = 1,      //!< This indicates that peer can send and receive data
    RTC_RTP_TRANSCEIVER_DIRECTION_SENDONLY = 2,      //!< This indicates that the peer can only send information
    RTC_RTP_TRANSCEIVER_DIRECTION_RECVONLY = 3,      //!< This indicates that the peer can only receive information
    RTC_RTP_TRANSCEIVER_DIRECTION_INACTIVE = 4,      //!< This indicates that the peer can not send or receive data
    RTC_RTP_TRANSCEIVER_DIRECTION_MAX,               //!< Sentinel for validation, keep last
} RTC_RTP_TRANSCEIVER_DIRECTION;

/**
 * @brief Defines channel status as reported by the service
 */
typedef enum {
    SIGNALING_CHANNEL_STATUS_CREATING, //!< Signaling channel is being created
    SIGNALING_CHANNEL_STATUS_ACTIVE,   //!< Signaling channel is active
    SIGNALING_CHANNEL_STATUS_UPDATING, //!< Signaling channel is being updated
    SIGNALING_CHANNEL_STATUS_DELETING, //!< Signaling channel is being deleted
} SIGNALING_CHANNEL_STATUS;

/**
 * @brief Defines different signaling messages
 */
typedef enum {
    SIGNALING_MESSAGE_TYPE_OFFER,                //!< This message type leads to checks in existence of peer id and payload in the message
    SIGNALING_MESSAGE_TYPE_ANSWER,               //!< This message type leads to checks in length/existence of payload in the message
    SIGNALING_MESSAGE_TYPE_ICE_CANDIDATE,        //!< This message type leads to checks in length/existence of payload in the message
    SIGNALING_MESSAGE_TYPE_GO_AWAY,              //!< This message moves signaling back to describe state
    SIGNALING_MESSAGE_TYPE_RECONNECT_ICE_SERVER, //!< This message moves signaling state back to get ICE config
    SIGNALING_MESSAGE_TYPE_STATUS_RESPONSE,      //!< This message notifies the awaiting send after checking for failure in message delivery
    SIGNALING_MESSAGE_TYPE_UNKNOWN,              //!< This message type is set when the type of message received is unknown
} SIGNALING_MESSAGE_TYPE;

/**
 * @brief Defines different states a signaling client traverses
 */
typedef enum {
    SIGNALING_CLIENT_STATE_UNKNOWN,         //!< Starting state of signaling client
    SIGNALING_CLIENT_STATE_NEW,             //!< This state indicates a new client state
    SIGNALING_CLIENT_STATE_GET_CREDENTIALS, //!< This state involves getting a token using AWS credentials
    SIGNALING_CLIENT_STATE_DESCRIBE,        //!< This state is set to get the most current information about the channel
                                            //!< Channel name or ARN needs to be provided t get the information
    SIGNALING_CLIENT_STATE_CREATE,          //!< This state is set to create the channel with the information supplied
                                            //!< in the describe state
    SIGNALING_CLIENT_STATE_GET_ENDPOINT,    //!< This state is set to provide an endpoint for sending/receiving messages
    SIGNALING_CLIENT_STATE_GET_ICE_CONFIG,  //!< This state gets ICE related details such as server list, username,
                                            //!< and passwords
    SIGNALING_CLIENT_STATE_READY,           //!< On setting this state, if continueOnReady flag is set, a transition is
                                            //!< to the next state is made
    SIGNALING_CLIENT_STATE_CONNECTING,      //!< In this state, if already connected, nothing needs to be done. This can happen when
                                            //!< we get to this state after ICE refresh
    SIGNALING_CLIENT_STATE_CONNECTED,       //!< On transitioning to this state, the timeout on the state machine is reset
    SIGNALING_CLIENT_STATE_DISCONNECTED,    //!< This state transition happens either from connect or connected state
    SIGNALING_CLIENT_STATE_DELETE,          //!< This state transition happens when the application calls signalingClientDeleteSync API.
    SIGNALING_CLIENT_STATE_DELETED, //!< This state transition happens after the channel gets deleted as a result of a signalingClientDeleteSync API.
                                    //!< This is a terminal state.
    SIGNALING_CLIENT_STATE_DESCRIBE_MEDIA,
    SIGNALING_CLIENT_STATE_JOIN_SESSION,
    SIGNALING_CLIENT_STATE_JOIN_SESSION_WAITING,
    SIGNALING_CLIENT_STATE_JOIN_SESSION_CONNECTED,
    SIGNALING_CLIENT_STATE_MAX_VALUE, //!< This state indicates maximum number of signaling client states
} SIGNALING_CLIENT_STATE,
    *PSIGNALING_CLIENT_STATE;

/**
 * @brief Channel type as reported by the service
 */
typedef enum {
    SIGNALING_CHANNEL_TYPE_UNKNOWN,       //!< Channel type is unknown
    SIGNALING_CHANNEL_TYPE_SINGLE_MASTER, //!< Channel type is master
} SIGNALING_CHANNEL_TYPE;

/**
 * @brief Channel role type
 */
typedef enum {
    SIGNALING_CHANNEL_ROLE_TYPE_UNKNOWN, //!< Channel role is unknown
    SIGNALING_CHANNEL_ROLE_TYPE_MASTER,  //!< Channel role is master
    SIGNALING_CHANNEL_ROLE_TYPE_VIEWER,  //!< Channel role is viewer
} SIGNALING_CHANNEL_ROLE_TYPE;

/**
 * @brief Detected network environment
 */
typedef enum {
    NAT_BEHAVIOR_NONE,                 //!< Dummy placeholder
    NAT_BEHAVIOR_NOT_BEHIND_ANY_NAT,   //!< Host is not behind any NAT
    NAT_BEHAVIOR_NO_UDP_CONNECTIVITY,  //!< No UDP connectvity
    NAT_BEHAVIOR_ENDPOINT_INDEPENDENT, //!< Nat behavior is irregardless of change in external address
    NAT_BEHAVIOR_ADDRESS_DEPENDENT,    //!< Nat behavior changes changes when external address is changed, but remain same if only port is changed.
    NAT_BEHAVIOR_PORT_DEPENDENT,       //!< Nat behavior changes when external address or port is changed.
} NAT_BEHAVIOR;

/**
 * @brief Type of caching implementation to use with the signaling client
 */
typedef enum {
    SIGNALING_API_CALL_CACHE_TYPE_NONE, //!< No caching. The calls to the backend will be made for every API.

    SIGNALING_API_CALL_CACHE_TYPE_DESCRIBE_GETENDPOINT,       //!< Cache DescribeSignalingChannel and GetSignalingChannelEndpoint
                                                              //!< backend API calls.
                                                              //!< In this mode, the actual backend APIs will be
                                                              //!< called once and the
                                                              //!< information will be cached.
                                                              //!< This mode is the recommended mode for most of the
                                                              //!< use cases when the
                                                              //!< signaling channel is not being constantly
                                                              //!< created/deleted by other entities.
    SIGNALING_API_CALL_CACHE_TYPE_FILE,                       //!< Cache DescribeSignalingChannel and GetSignalingChannelEndpoint
                                                              //!< backend API calls.
                                                              //!< In this mode, the actual backend APIs will be
                                                              //!< called once and the
                                                              //!< information will be cached into file
                                                              //!< which will allow the cache to persist next time the signaling client is created.
    SIGNALING_API_CALL_CACHE_TYPE_FILE_EXCEPT_DESCRIBE_MEDIA, //!< Cache DescribeSignalingChannel and GetSignalingChannelEndpoint
                                                              //!< but always call DescribeMediaStorageConfiguration.
                                                              //!< This mode ensures fresh storage status is retrieved
                                                              //!< to properly invalidate endpoint cache when storage
                                                              //!< configuration changes.
} SIGNALING_API_CALL_CACHE_TYPE;

/*!@} */

////////////////////////////////////////////////////
/// Extra callbacks definitions
////////////////////////////////////////////////////

/*! \addtogroup Callbacks
 * @{
 */

/**
 * @brief RtcOnFrame is fired everytime a frame is received from
 * the remote peer. It is available via the RtpRec
 *
 * NOTE: RtcOnFrame is a KVS specific method
 */
typedef VOID (*RtcOnFrame)(UINT64, PFrame);

/**
 * @brief RtcOnBandwidthEstimation is fired everytime a bandwidth estimation value
 * is computed. This will be fired for receiver side estimation
 *
 * NOTE: RtcOnBandwidthEstimation is a KVS specific method
 *
 */
typedef VOID (*RtcOnBandwidthEstimation)(UINT64, DOUBLE);

/**
 * @brief RtcOnSenderBandwidthEstimation is fired everytime a bandwidth estimation value
 * is computed by sender. This is an estimate of ALL packets sent across all transceivers.
 * See https://tools.ietf.org/html/draft-holmer-rmcat-transport-wide-cc-extensions-01 for more details.
 *
 * NOTE: RtcOnSenderBandwidthEstimation is a KVS specific method
 *
 * @param[in] UINT64 User customData that will be passed along when RtcOnSenderBandwidthEstimation is called
 * @param[in] UINT32 txBytes - bytes sent over the transport
 * @param[in] UINT32 rxBytes - bytes reported as received
 * @param[in] UINT32 txPackets - number of packets sent over the transport
 * @param[in] UINT32 rxPackets - number of packets reported as received
 * @param[in] UINT64 duration - time window for txBytes, rxBytes, txPackets, rxPackets
 *
 */
typedef VOID (*RtcOnSenderBandwidthEstimation)(UINT64, UINT32, UINT32, UINT32, UINT32, UINT64);

/**
 * @brief Per-packet feedback from a TWCC report.
 *
 * NOTE: sendTime and recvTime use different unsynchronized clocks
 * (local sender clock vs. remote receiver clock).
 * These values are meaningful for computing inter-packet deltas
 * (e.g., one-way delay variation). Do NOT use them to calculate RTT.
 */
typedef struct {
    UINT16 twccSeqNum; //!< Transport-wide sequence number
    UINT64 sendTime;   //!< RTP packet send time in hundreds of nanos (local clock)
    UINT64 recvTime;   //!< RTP packet reported receive time in hundreds of nanos (remote clock, reconstructed)
    UINT32 packetSize; //!< Size of the packet sent (bytes)
} TwccFeedback, *PTwccFeedback;

/**
 * @brief Congestion state output from the trendline estimator.
 */
typedef struct {
    DOUBLE delayTrend; //!< Smoothed slope of accumulated delay variation (ms).
                       //!<   >0: congestion building
                       //!<   ~0: stable
                       //!<   <0: congestion clearing
} TwccCongestionState, *PTwccCongestionState;

/**
 * @brief Context provided to the bandwidth controller callback.
 */
typedef struct {
    UINT64 txBytes;                      //!< Bytes sent over the transport
    UINT64 rxBytes;                      //!< Bytes reported as received
    UINT64 txPackets;                    //!< Packets sent over the transport
    UINT64 rxPackets;                    //!< Packets reported as received
    UINT64 duration;                     //!< Time window for this feedback (hundreds of nanos)
    TwccCongestionState congestionState; //!< Current congestion state
} CongestionCtx, *PCongestionCtx;

/**
 * @brief Called when new TWCC feedback is available from the remote peer.
 * Updates the current network congestion state with latest data.
 * The SDK provides a default implementation; set a custom callback to override.
 *
 * @param[in] UINT64 customData - User customData
 * @param[in] PTwccFeedback twccFeedbackList - batch of per-packet feedback
 * @param[in] UINT32 twccFeedbackListLen - length of the list
 * @param[in,out] PTwccCongestionState pCongestionState - congestion state to update
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
typedef STATUS (*RtcOnTwccFeedbackReceived)(UINT64, PTwccFeedback, UINT32, PTwccCongestionState);

/**
 * @brief Called when the SDK has computed congestion context from TWCC feedback.
 * The application uses this to make bandwidth decisions and adjust encoder parameters.
 *
 * @param[in] UINT64 customData - User customData
 * @param[in] PCongestionCtx congestionContext - latest feedback context
 */
typedef STATUS (*RtcOnPeerCongestionFeedback)(UINT64, PCongestionCtx);

/**
 * @brief RtcOnPictureLoss is fired everytime a Picture Loss Indication (PLI)
 * feedback message is received. Receiving such message normally indicates that
 * you sent a video frame which receiver could not decode.
 * It may happen either because of packet loss or for any other reason.
 * Generating an intra frame (aka keyframe, aka I-frame) in response to such message is considered a good strategy.
 *
 * See https://tools.ietf.org/html/rfc4585#section-6.3 for more details
 */
typedef VOID (*RtcOnPictureLoss)(UINT64);

/**
 * @brief RtcOnFrameDropped is fired when the jitter buffer drops a received frame.
 * It happens when RTP packets are lost, or when the frame is too large.
 * The dropped frame can be the complete frame before the lost RTP packets.
 * For lost RTP packets, the jitter buffer drops a frame once a newer RTP packet is more than DEFAULT_JITTER_BUFFER_MAX_LATENCY past it,
 * so several frames can be dropped at once. A frame that is too large is dropped when the next frame arrives.
 * For video, the frames that follow cannot be decoded correctly until the next keyframe.
 * One PLI sent with transceiverSendPictureLoss() asks the sender for one.
 *
 * It runs on the thread that receives the media. It must not block.
 * It is not fired for the frames still buffered when the peer connection is freed.
 *
 * NOTE: RtcOnFrameDropped is a KVS specific method
 *
 * @param[in] UINT64 customData - User customData
 * @param[in] UINT32 timestamp - RTP timestamp of the dropped frame
 */
typedef VOID (*RtcOnFrameDropped)(UINT64, UINT32);

/**
 * @brief RtcDataChannel represents a bi-directional data channel between two peers.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcdatachannel
 */
typedef struct __RtcDataChannel {
    CHAR name[MAX_DATA_CHANNEL_NAME_LEN + 1]; //!< Define name of data channel. Max length is 256 characters
    UINT32 id;                                //!< Read only field. Setting this in the application has no effect. This field is populated with the id
               //!< set by the peer connection's createDataChannel() call or the channel id is set in createDataChannel()
               //!< on embedded end.
} RtcDataChannel, *PRtcDataChannel;

/**
 * @brief RtcOnMessage is fired when a message is received for the DataChannel
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcdatachannel-onmessage
 */
typedef VOID (*RtcOnMessage)(UINT64, PRtcDataChannel, BOOL, PBYTE, UINT32);

/**
 * RtcOnOpen is fired when the DataChannel has opened
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcdatachannel-onopen
 */
typedef VOID (*RtcOnOpen)(UINT64, PRtcDataChannel);

/**
 * @brief RtcOnDataChannel is fired when the remote PeerConnection
 * creates a new DataChannel
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-ondatachannel
 */
typedef VOID (*RtcOnDataChannel)(UINT64, PRtcDataChannel);

/**
 * @brief RtcOnIceCandidate is fired when new iceCandidate is found. if PCHAR is NULL then candidate gathering is done.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-onicecandidate
 */
typedef VOID (*RtcOnIceCandidate)(UINT64, PCHAR);

/**
 * @brief IceSetInterfaceFilterFunc is fired when a callback function to filter network interfaces is assigned.
 * The callback function is expected to check for specific interface names to be whitelisted/blacklisted
 */
typedef BOOL (*IceSetInterfaceFilterFunc)(UINT64, PCHAR);

/**
 * @brief RtcOnConnectionStateChange is fired to report a change in peer connection state.
 *
 * Reference: https://www.w3.org/TR/webrtc/#event-iceconnectionstatechange
 */
typedef VOID (*RtcOnConnectionStateChange)(UINT64, RTC_PEER_CONNECTION_STATE);
/*!@} */

/////////////////////////////////////////////////////
/// Structures available for use by applications
/////////////////////////////////////////////////////

/*! \addtogroup PublicStructures
 * @{
 */

/**
 * @brief An RtcPeerConnection instance allows an application to establish peer-to-peer
 * communications with another RtcPeerConnection, or to another endpoint implementing
 * the required protocols
 *
 * Reference: https://www.w3.org/TR/webrtc/#introduction
 */
typedef struct {
    UINT32 version; //!< Version of peer connection structure
} RtcPeerConnection, *PRtcPeerConnection;

/**
 * @brief Represents a single track in a MediaStream
 *
 * Reference: https://www.w3.org/TR/mediacapture-streams/#mediastreamtrack
 */
typedef struct {
    RTC_CODEC codec;                            //!< non-standard, codec that the track is using
    CHAR trackId[MAX_MEDIA_STREAM_ID_LEN + 1];  //!< non-standard, id of this individual track
    CHAR streamId[MAX_MEDIA_STREAM_ID_LEN + 1]; //!< non-standard, id of the MediaStream this track belongs too
    MEDIA_STREAM_TRACK_KIND kind;               //!< Kind of track - audio or video
} RtcMediaStreamTrack, *PRtcMediaStreamTrack;

/**
 * @brief RTCRtpReceiver allows an application to inspect the
 * receipt of a MediaStreamTrack.
 *
 * NOTE: KVS extends this interface allowing users to receive
 * complete frames from the remote connection.
 *
 * Reference: https://www.w3.org/TR/webrtc/#rtcrtpreceiver-interface
 */
typedef struct {
    RtcMediaStreamTrack track; //!< Track with details of codec, trackId, streamId and track kind
} RtcRtpReceiver, *PRtcRtpReceiver;

/**
 * @brief The RTCRtpTransceiver represents a combination of an RTCRtpSender
 * and an RTCRtpReceiver that share a common mid.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcrtptransceiver
 */
typedef struct {
    RTC_RTP_TRANSCEIVER_DIRECTION direction; //!< Transceiver direction
    RtcRtpReceiver receiver;                 //!< RtcRtpReceiver that has track specific information
} RtcRtpTransceiver, *PRtcRtpTransceiver;

/**
 * @brief RtcIceServer is used to describe the STUN and TURN servers that
 * can be used by the ICE Agent to establish a connection with a peer.
 *
 * https://www.w3.org/TR/webrtc/#rtciceserver-dictionary
 */
typedef struct {
    CHAR urls[MAX_ICE_CONFIG_URI_LEN + 1];                 //!< URL of STUN/TURN Server
    CHAR username[MAX_ICE_CONFIG_USER_NAME_BUFFER_LEN];    //!< Username to be used with TURN server
    CHAR credential[MAX_ICE_CONFIG_CREDENTIAL_BUFFER_LEN]; //!< Password to be used with TURN server
} RtcIceServer, *PRtcIceServer;

/**
 * @brief Specifies the certificate and the private key used by the certificate.
 * The Certificates are in the form of x509 certs
 */
typedef struct {
    // The certificate bits and the size
    PBYTE pCertificate;     //!< Certificate bits
    UINT32 certificateSize; //!< Size of certificate in bytes (optional)

    // The private key bits and the size in bytes
    PBYTE pPrivateKey;     //!< Private key bit
    UINT32 privateKeySize; //!< Size of private key in bytes (optional)
} RtcCertificate, *PRtcCertificate;

/**
 *  KvsRtcConfiguration is a collection of non-standard extensions to RTCConfiguration
 *  these exist to serve use cases that currently aren't being served by the W3C standard
 *
 *  NOTE: These options will be removed/modified as the WebRTC standard changes, and exist to unblock
 *  issues that we have today.
 */
typedef struct {
    UINT16 maximumTransmissionUnit; //!< Controls the size of the largest packet the WebRTC SDK will send
                                    //!< Some networks may drop packets if they exceed a certain size, and is useful in those conditions.
                                    //!< A smaller MTU will incur higher bandwidth usage however since more packets will be generated with
                                    //!< smaller payloads. If unset DEFAULT_MTU_SIZE_BYTES will be used

    UINT32 iceLocalCandidateGatheringTimeout; //!< Maximum time ice will wait for gathering STUN and RELAY candidates. Once
                                              //!< it's reached, ice will proceed with whatever candidate it current has. Use default value if 0.

    UINT32 iceConnectionCheckTimeout; //!< Maximum time allowed waiting for at least one ice candidate pair to receive
                                      //!< binding response from the peer. Use default value if 0.

    UINT32 iceCandidateNominationTimeout; //!< If client is ice controlling, this is the timeout for receiving bind response of requests that has
                                          //!< USE_CANDIDATE attribute. If client is ice controlled, this is the timeout for receiving binding request
                                          //!< that has USE_CANDIDATE attribute after connection check is done. Use default value if 0.

    UINT32 iceConnectionCheckPollingInterval; //!< Ta in https://datatracker.ietf.org/doc/html/rfc8445#section-14.2
                                              //!< rate at which binding request packets are sent during connection check. Use default interval if 0.

    INT32 generatedCertificateBits; //!< GeneratedCertificateBits controls the amount of bits the locally generated self-signed certificate uses
                                    //!< A smaller amount of bits may result in less CPU usage on startup, but will cause a weaker certificate to be
                                    //!< generated If set to 0 the default GENERATED_CERTIFICATE_BITS will be used

    BOOL generateRSACertificate; //!< GenerateRSACertificate controls if an ECDSA or RSA certificate is generated.
                                 //!< By default we generate an ECDSA certificate but some platforms may not support them.

    UINT32 sendBufSize; //!< Socket send buffer length. Item larger then this size will get dropped. Use system default if 0.

    UINT64 filterCustomData; //!< Custom Data that can be populated by the developer while developing filter function

    IceSetInterfaceFilterFunc iceSetInterfaceFilterFunc; //!< Filter function callback to be set when the developer
                                                         //!< would like to whitelist/blacklist specific network interfaces

    BOOL disableSenderSideBandwidthEstimation; //!< Disable TWCC feedback based sender bandwidth estimation, enabled by default.
                                               //!< You want to set this to TRUE if you are on a very stable connection and want to save 1.2MB of
                                               //!< memory
#ifdef ENABLE_STATS_CALCULATION_CONTROL
    BOOL enableIceStats; //!< Control whether ICE agent stats are to be calculated. ENABLE_STATS_CALCULATION_CONTROL compiler flag must be defined
                         //!< to use this member, else stats are enabled by default.
#endif
    BOOL disableNonRoutablePeersFilterForRelay; //!< By default the SDK does not create TURN permissions for non-routable peer addresses
                                                //!< (RFC 1918 private, RFC 6598 CGNAT, loopback, RFC 3927 link-local, etc.), because a public
                                                //!< TURN server such as the KVS TURN service rejects them with 403 Forbidden IP. Set this to TRUE
                                                //!< if you use a TURN server that legitimately relays to such addresses (e.g. an on-prem/LAN TURN),
                                                //!< so those peers are not filtered. Filtering is enabled by default (this flag defaults to FALSE).
    BOOL iceServersFinal;                       //!< Set to TRUE when the ICE servers passed at creation are all there will be (no later
                                                //!< peerConnectionUpdateIceServers call). Candidate gathering then completes as soon as every local
                                                //!< candidate has resolved instead of running to iceLocalCandidateGatheringTimeout. Defaults to
                                                //!< FALSE, which keeps gathering open for TURN servers added later. When TRUE,
                                                //!< peerConnectionUpdateIceServers returns STATUS_ICE_SERVERS_FINAL.
    BOOL disableIceConsentChecks;               //!< ICE consent freshness checks (RFC 7675) are on by default: binding requests on the pair in
                                                //!< use every few seconds. If the remote peer stops answering them for KVS_ICE_CONSENT_EXPIRY, ICE
                                                //!< fails with STATUS_ICE_CONSENT_EXPIRED and the peer connection reports DISCONNECTED, then FAILED.
                                                //!< Set to TRUE to turn the checks off. Defaults to FALSE.
    BOOL keepTransceiverAddOrder;               //!< Set to TRUE to bind m-lines to transceivers in the order they were added with addTransceiver(),
                                                //!< as browsers do (JSEP, RFC 8829 sections 5.2.1 and 5.10): the offer has one m-line per
                                                //!< transceiver in add order, and each offered m-line binds to the first unbound matching
                                                //!< transceiver in add order. Defaults to FALSE, which keeps the legacy reverse add order
                                                //!< (the last added transceiver gets the first m-line). It changes the m-line order of offers,
                                                //!< which transceiver each offered m-line binds to when several share a codec, and which
                                                //!< transceiver rtcPeerConnectionGetMetrics() reads for RTP stats when passed NULL: the first
                                                //!< added when TRUE, the last added when FALSE. Offered m-lines still bind by codec first, as
                                                //!< when FALSE: add order only decides among transceivers with the same codec.
    UINT16 dtlsKeyExchangeGroups[MAX_DTLS_KEY_EXCHANGE_GROUPS]; //!< DTLS_KEY_EXCHANGE_GROUP_* values, most preferred first, ending at the
                                                                //!< first 0. All 0 (default) keeps the crypto library's groups. Used for
                                                                //!< the peer connection and stuns: servers. Include
                                                                //!< DTLS_KEY_EXCHANGE_GROUP_SECP256R1: as the DTLS client, a list without
                                                                //!< it fails the handshake with ECDSA P-256 certificates, the SDK's default.
                                                                //!< As the DTLS server, OpenSSL follows the client's order among these
                                                                //!< groups, and mbedTLS follows this list's order.
    UINT32 iceKeepAliveInterval;            //!< How often ICE sends a keep-alive (a STUN binding indication) on the candidate pair in use,
                                            //!< in 100 ns units. Use default value (KVS_ICE_SEND_KEEP_ALIVE_INTERVAL, 15 s) if 0. Lower it
                                            //!< when the remote peer is an SDK peer with a short iceDisconnectionTimeout and little else to
                                            //!< send, for example no media, so that it keeps hearing from this side.
    UINT32 iceDisconnectionTimeout;         //!< How long ICE can go without receiving any packet (media, RTCP, data channel, consent
                                            //!< checks, keep-alives) before the peer connection reports DISCONNECTED, in 100 ns units. Use
                                            //!< default value (KVS_ICE_ENTER_STATE_DISCONNECTION_GRACE_PERIOD, 30 s) if 0. A lower value
                                            //!< reports a dead path sooner, for example after a cellular network change, so that the
                                            //!< application can restart ICE. Keep it above the longest gap expected between packets from
                                            //!< the remote peer, or the connection will flap between DISCONNECTED and CONNECTED.
    UINT32 iceDisconnectionRecoveryTimeout; //!< How long a DISCONNECTED peer connection waits for packets to arrive again before it reports
                                            //!< FAILED, in 100 ns units. Use default value (KVS_ICE_ENTER_STATE_FAILED_GRACE_PERIOD, 15 s)
                                            //!< if 0. To recover with an ICE restart, restart on DISCONNECTED and keep this longer than the
                                            //!< restart takes: once the peer connection reports FAILED, it reports no further state changes.
} KvsRtcConfiguration, *PKvsRtcConfiguration;

/**
 *  @brief The Configuration defines a set of parameters to configure how the peer-to-peer
 *  communication established via RtcPeerConnection is established or re-established.
 *
 *  Reference: https://www.w3.org/TR/webrtc/#rtcconfiguration-dictionary
 */
typedef struct {
    ICE_TRANSPORT_POLICY iceTransportPolicy;        //!< Indicates which candidates the ICE Agent is allowed to use.
    RtcIceServer iceServers[MAX_ICE_SERVERS_COUNT]; //!< Servers available to be used by ICE, such as STUN and TURN servers.
                                                    //!< A server that fails to parse is skipped and logged.
    KvsRtcConfiguration kvsRtcConfiguration;        //!< Non-standard configuration options

    RtcCertificate
        certificates[MAX_RTCCONFIGURATION_CERTIFICATES]; //!< Set of certificates that the RtcPeerConnection uses to authenticate.
                                                         //!< Although any given DTLS connection will use only one certificate, this
                                                         //!< attribute allows the caller to provide multiple certificates that support
                                                         //!< different algorithms.
                                                         //!<
                                                         //!< If this value is absent, then a default set of certificates is generated
                                                         //!< for each RtcPeerConnection.
                                                         //!<
                                                         //!< An absent value is determined by the certificate pointing to NULL
                                                         //!<
                                                         //!< Doc: https://www.w3.org/TR/webrtc/#dom-rtcconfiguration-certificates
                                                         //!<
                                                         //!< !!!!!!!!!! IMPORTANT !!!!!!!!!!
                                                         //!< It is recommended to rotate the certificates often - preferably for every peer
                                                         //!< connection to avoid a compromised client weakening the security of the new connections.
                                                         //!<
                                                         //!< NOTE: The certificates, if specified, can be freed after the peer connection create call
                                                         //!<
} RtcConfiguration, *PRtcConfiguration;

/**
 * @brief SessionDescription is used by RtcPeerConnection to expose local
 * and remote session descriptions.
 *
 * Reference: https://www.w3.org/TR/webrtc/#rtcsessiondescription-class
 */
typedef struct {
    SDP_TYPE type;                                      //!< Indicates an offer/answer SDP type
    BOOL useTrickleIce;                                 //!< Indicates if an offer should set trickle ice
    CHAR sdp[MAX_SESSION_DESCRIPTION_INIT_SDP_LEN + 1]; //!< SDP Data containing media capabilities, transport addresses
                                                        //!< and related metadata in a transport agnostic manner
                                                        //!<
} RtcSessionDescriptionInit, *PRtcSessionDescriptionInit;

/**
 * @brief Rtc ICE candidate interface.
 *
 * Reference: https://www.w3.org/TR/webrtc/#rtcicecandidate-interface
 */
typedef struct {
    CHAR candidate[MAX_ICE_CANDIDATE_INIT_CANDIDATE_LEN + 1]; //!< Candidate information containing details such as protocol
                                                              //!< (udp/tcp), IP Address, priority and port
                                                              //!<
} RtcIceCandidateInit, *PRtcIceCandidateInit;

/**
 * @brief When PREFER_DYNAMIC_ALLOCS is enabled, use dynamic allocation for the
 * signaling payload buffer. Reduces peak memory usage on constrained platforms.
 * (Signaling API URL / paramsJson buffers are always dynamic now.)
 *
 * It changes the layout of SignalingMessage, so the application must be built with the same
 * PREFER_DYNAMIC_ALLOCS setting as the SDK.
 */
#if PREFER_DYNAMIC_ALLOCS
#define DYNAMIC_SIGNALING_PAYLOAD 1
#endif

/**
 * @brief Structure defining the basic signaling message
 */
typedef struct {
    UINT32 version; //!< Current version of the structure

    SIGNALING_MESSAGE_TYPE messageType; //!< Type of signaling message.

    CHAR correlationId[MAX_CORRELATION_ID_LEN + 1]; //!< Correlation Id string

    CHAR peerClientId[MAX_SIGNALING_CLIENT_ID_LEN + 1]; //!< Sender client id

    UINT32 payloadLen; //!< Optional payload length. If 0, the length will be calculated

#ifdef DYNAMIC_SIGNALING_PAYLOAD
    PCHAR payload; //!< Actual signaling message payload - dynamically allocated
#else
    CHAR payload[MAX_SIGNALING_MESSAGE_LEN + 1]; //!< Actual signaling message payload
#endif
} SignalingMessage, *PSignalingMessage;

/**
 * @brief Structure defining the signaling message to be received
 */
typedef struct {
    SignalingMessage signalingMessage; //!< The signaling message with details such as message type, correlation ID,
                                       //!< peer client ID and payload

    SERVICE_CALL_RESULT statusCode; //!< Response status code

    CHAR errorType[MAX_ERROR_TYPE_STRING_LEN + 1]; //!< Error type of the signaling message

    CHAR description[MAX_MESSAGE_DESCRIPTION_LEN + 1]; //!< Optional description of the message
} ReceivedSignalingMessage, *PReceivedSignalingMessage;

/**
 * @brief Populate Signaling client with client ID and application log level
 */
typedef struct {
    UINT32 version;                                            //!< Version of the structure
    CHAR clientId[MAX_SIGNALING_CLIENT_ID_LEN + 1];            //!< Client id to use. Defines if the client is a producer/consumer
    UINT32 loggingLevel;                                       //!< Verbosity level for the logging. One of LOG_LEVEL_XXX
                                                               //!< values or the default verbosity will be assumed. Currently,
                                                               //!< default value is LOG_LEVEL_WARNING
    PCHAR cacheFilePath;                                       //!< File cache path override. The default
                                                               //!< path is "./.SignalingCache_vN" which might not work for
                                                               //!< devices which have read only partition where the code is
                                                               //!< located. For default value or when file caching is not
                                                               //!< being used this value can be NULL or point to an EMPTY_STRING.
    KvsRetryStrategyCallbacks signalingRetryStrategyCallbacks; //!< Retry strategy callbacks used while creating signaling client
    INT32 signalingClientCreationMaxRetryAttempts;             //!< Max attempts to create signaling client before returning error to the caller
    UINT32 stateMachineRetryCountReadOnly;  //!< Retry count of state machine. Note that this **MUST NOT** be modified by the user. It is a read only
                                            //!< field
    UINT32 signalingMessagesMinimumThreads; //!< Unused field post v1.8.1
    UINT32 signalingMessagesMaximumThreads; //!< Unused field post v1.8.1
} SignalingClientInfo, *PSignalingClientInfo;

/**
 * @brief Contains all signaling channel related information
 */
typedef struct {
    UINT32 version; //!< Version of the structure

    PCHAR pChannelName; //!< Name of the signaling channel name. Maximum length is defined by MAX_CHANNEL_NAME_LEN + 1

    PCHAR pChannelArn;       //!< Channel Amazon Resource Name (ARN). This is an optional parameter
                             //!< Maximum length is defined by MAX_ARN_LEN+1
    PCHAR pStorageStreamArn; //!< Storage Stream Amazon Resource Name (ARN). This is an optional parameter
                             //!< Maximum length is defined by MAX_ARN_LEN+1

    PCHAR pRegion; //!< AWS Region in which the channel is to be opened. Can be empty for default
                   //!< Maximum length is defined by MAX_REGION_NAME_LEN+1

    PCHAR pControlPlaneUrl; //!< Optional fully qualified control plane URL
                            //!< Maximum length is defined by MAX_ARN_LEN+1

    PCHAR pCertPath; //!< Optional certificate path. Maximum length is defined by MAX_PATH_LEN+1

    PCHAR pUserAgentPostfix; //!< Optional user agent post-fix. Maximum length is defined by
                             //!< MAX_CUSTOM_USER_AGENT_NAME_POSTFIX_LEN+1

    PCHAR pCustomUserAgent; //!< Optional custom user agent name. Maximum length is defined by MAX_USER_AGENT_LEN+1

    PCHAR pUserAgent; //!< Combined user agent.  Maximum length is defined by MAX_USER_AGENT_LEN+1

    PCHAR pKmsKeyId; //!< Optional KMS key id ARN. Maximum length is defined by MAX_ARN_LEN+1

    SIGNALING_CHANNEL_TYPE channelType; //!< Channel type when creating.

    SIGNALING_CHANNEL_ROLE_TYPE channelRoleType; //!< Channel role type for the endpoint - master/viewer

    BOOL reserved; //!< Reserved field for compatibility

    UINT64 cachingPeriod; //!< Endpoint caching TTL.
                          //!< For no caching policy this param will be ignored.
                          //!< For caching policies the default value will be used
                          //!< if this parameter is 0 (::SIGNALING_API_CALL_CACHE_TTL_SENTINEL_VALUE).

    BOOL retry; //!< Flag determines if a retry of the network calls is to be done on errors up to max retry times

    BOOL reconnect; //!< Flag determines if reconnection should be attempted on connection drop

    UINT64 messageTtl; //!< The message TTL. Must be in the range of 5ns and 120ns.
                       //!< Specifying zero will default to 60ns

    UINT32 tagCount; //!< Number of tags associated with the stream

    PTag pTags; //!< Stream tags array

    /* --- V1 members --- */

    SIGNALING_API_CALL_CACHE_TYPE cachingPolicy; //!< Backend API call caching policy

    BOOL asyncIceServerConfig; //!< This parameter has no effect any longer. All ICE config retrieving
                               //!< is done reactively when needed which will simplify the processing
                               //!< and will help with issues on a small footprint platforms

    BOOL useMediaStorage; //!< use the feature of media storage.

} ChannelInfo, *PChannelInfo;

/**
 * @brief ICE configuration information struct
 *
 * NOTE: Each ICE configuration has an array of ICE URIs.
 * The actual URI count is specified in uriCount member.
 *
 * NOTE:TTL is given in default which is 100ns duration
 */
typedef struct {
    UINT32 version;                                                     //!< Version of the struct
    UINT64 ttl;                                                         //!< TTL of the configuration is 100ns
    UINT32 uriCount;                                                    //!<  Number of Ice URI objects
    CHAR uris[MAX_ICE_CONFIG_URI_COUNT][MAX_ICE_CONFIG_URI_BUFFER_LEN]; //!< List of Ice server URIs
    CHAR userName[MAX_ICE_CONFIG_USER_NAME_BUFFER_LEN];                 //!< Username for the server
    CHAR password[MAX_ICE_CONFIG_CREDENTIAL_BUFFER_LEN];                //!< Password for the server
} IceConfigInfo, *PIceConfigInfo;

typedef struct {
    BOOL storageStatus;                     //!< Indicate the association between channelArn and storageStreamArn
    CHAR storageStreamArn[MAX_ARN_LEN + 1]; //!< The arn of kvs stream, optional if you already associate signaling channel with stream
} MediaStorageConfig, *PMediaStorageConfig;
/*!@} */

/*! \addtogroup Callbacks
 * @{
 */

/**
 * Callback that is fired when Signalling client receives an Offer
 *
 * NOTE: Returning non-success status will terminate the internal event loop and will force
 * the state machinery to roll back to the state corresponding to the type of status returned.
 *
 * NOTE: The message is valid only until the callback returns; with PREFER_DYNAMIC_ALLOCS the SDK
 * then frees its payload. To keep the message, copy the payload as well: a struct copy shares the
 * payload pointer. Calling freeSignalingMessagePayload() on it inside the callback is safe.
 *
 * @param - UINT64 - Custom data passed in to the signaling client
 * @param - PReceivedSignalingMessage - Pointer to the received message
 *
 * @return - STATUS code of the operation
 */
typedef STATUS (*SignalingClientMessageReceivedFunc)(UINT64, PReceivedSignalingMessage);

/**
 * Callback that is fired on error.
 *
 * NOTE: This callback is optional and can be set to NULL.
 *
 * NOTE: Returning non-success status will terminate the internal event loop and will force
 * the state machinery to roll back to the state corresponding to the type of status returned.
 *
 * @param - UINT64 - Custom data passed in to the signaling client
 * @param - STATUS - The status code of the error
 * @param - PCHAR - Variable - can point to an error string or other information
 * @param - UINT32 - Length of the message
 *
 * @return - STATUS code of the operation
 */
typedef STATUS (*SignalingClientErrorReportFunc)(UINT64, STATUS, PCHAR, UINT32);

/**
 * Callback that is fired on signaling client state change.
 *
 * NOTE: This callback is optional and can be set to NULL.
 *
 * NOTE: Returning non-success status will terminate the internal event loop and will force
 * the state machinery to roll back to the state corresponding to the type of status returned.
 *
 * @param - UINT64 - Custom data passed in to the signaling client
 * @param - SIGNALING_CLIENT_STATE - The new state
 *
 * @return - STATUS code of the operation
 */
typedef STATUS (*SignalingClientStateChangedFunc)(UINT64, SIGNALING_CLIENT_STATE);
/*!@} */

/*! \addtogroup PublicStructures
 * @{
 */

/**
 * @brief Register Signaling client callbacks
 */
typedef struct {
    UINT32 version;                                       //!< Current version of the structure
    UINT64 customData;                                    //!< Custom data passed by the caller
    SignalingClientMessageReceivedFunc messageReceivedFn; //!< Callback registration for received SDP
    SignalingClientErrorReportFunc errorReportFn;         //!< Error reporting function. This is an optional member
    SignalingClientStateChangedFunc stateChangeFn;        //!< Signaling client state change callback
    GetCurrentTimeFunc getCurrentTimeFn;                  //!< callback to override system time, used for testing clock skew
} SignalingClientCallbacks, *PSignalingClientCallbacks;

/**
 * @brief Signaling channel description returned from the service
 */
typedef struct {
    UINT32 version;                                 //!< Version of the SignalingChannelDescription struct
    CHAR channelArn[MAX_ARN_LEN + 1];               //!< Channel Amazon Resource Name (ARN)
    CHAR channelName[MAX_CHANNEL_NAME_LEN + 1];     //!< Signaling channel name. Should be unique per AWS account
    SIGNALING_CHANNEL_STATUS channelStatus;         //!< Current channel status as reported by the service
    SIGNALING_CHANNEL_TYPE channelType;             //!< Channel type as reported by the service
    CHAR updateVersion[MAX_UPDATE_VERSION_LEN + 1]; //!< A random number generated on every update while describing
                                                    //!< signaling channel
    UINT64 messageTtl;                              //!< The period of time a signaling channel retains underlived messages before they are discarded
                                                    //!< The values are in the range of 5 and 120 seconds
    UINT64 creationTime;                            //!< Timestamp of when the channel gets created
} SignalingChannelDescription, *PSignalingChannelDescription;

/**
 * @brief RtcRtpTransceiverInit is used to configure a transceiver when creating it
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcrtptransceiverinit
 */
typedef struct {
    RTC_RTP_TRANSCEIVER_DIRECTION direction; //!< Transceiver direction - SENDONLY, RECVONLY, SENDRECV
} RtcRtpTransceiverInit, *PRtcRtpTransceiverInit;

/**
 * @brief RtcDataChannelInit dictionary used to configure properties of the
 * underlying channel such as data reliability
 *
 * Zero the whole structure (MEMSET) before setting fields. negotiated is honoured, so a structure left
 * uninitialised can select a negotiated channel that sends no DCEP DATA_CHANNEL_OPEN.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcdatachannelinit
 */
typedef struct {
    BOOL ordered;                                     //!< Decides the order in which data is sent. If true, data is sent in order
    NullableUint16 maxPacketLifeTime;                 //!< Limits the time (in milliseconds) during which the channel will (re)transmit
                                                      //!< data if not acknowledged. This value may be clamped if it exceeds the maximum
                                                      //!< value supported by the user agent.
    NullableUint16 maxRetransmits;                    //!< Control number of times a channel retransmits data if not delivered successfully
    CHAR protocol[MAX_DATA_CHANNEL_PROTOCOL_LEN + 1]; //!< Sub protocol name for the channel
    BOOL negotiated;                                  //!< If set to true, it is up to the application to negotiate the channel and create an
                                                      //!< RTCDataChannel object with the same id as the other peer. No DCEP DATA_CHANNEL_OPEN
                                                      //!< is sent for a negotiated channel, and it may be created before or after the SCTP
                                                      //!< association is established.
    NullableUint16 id;                                //!< SCTP stream id, 0-299. Required when negotiated is TRUE, ignored otherwise.
} RtcDataChannelInit, *PRtcDataChannelInit;
/*!@} */

/////////////////////////////////////////////////////
/// Metrics/Stats Related structures
/////////////////////////////////////////////////////

/*! \addtogroup StatsStructures
 * @brief Collection of ICE related stats
 * Reference: https://www.w3.org/TR/webrtc-stats/#ice-server-dict*
 * Reference: https://www.w3.org/TR/webrtc-stats/#icecandidate-dict*
 * Reference: https://www.w3.org/TR/webrtc-stats/#candidatepair-dict*
 * @{
 */

/**
 * @brief Statistics relted to ICE candidates
 */
typedef struct {
    UINT32 version;                                    //!< Structure version
    RtcIceServerStats rtcIceServerStats;               //!< Server related stats. Reference in Stats.h
    RtcIceCandidateStats localRtcIceCandidateStats;    //!< Local candidate stats. Reference in Stats.h
    RtcIceCandidateStats remoteRtcIceCandidateStats;   //!< Remote candidate stats. Reference in Stats.h
    RtcIceCandidatePairStats rtcIceCandidatePairStats; //!< Candidate pair stats. Reference in Stats.h
} RtcIceMetrics, *PRtcIceMetrics;

/**
 * @brief Collection of RTP stream related stats
 * Reference: https://www.w3.org/TR/webrtc-stats/#remoteinboundrtpstats-dict*
 * Reference: https://www.w3.org/TR/webrtc-stats/#outboundrtpstats-dict*
 * Reference: https://www.w3.org/TR/webrtc-stats/#transportstats-dict*
 */
typedef struct {
    UINT32 version;                                 //!< Structure version
    RtcRemoteInboundRtpStreamStats rtcInboundStats; //!< Inbound RTP Stats. Reference in Stats.h
    RtcOutboundRtpStreamStats rtcOutboundStats;     //!< Outbound RTP Stats. Reference in Stats.h
    RtcTransportStats rtcTransportStats;            //!< Transport stats. Reference in Stats.h
} RtcStreamMetrics, *PRtcStreamMetrics;

/**
 * @brief SignalingStats Collection of signaling related stats. Can be expanded in the future
 */
typedef struct {
    UINT32 version; //!< Structure version
    UINT64 signalingStartTime;
    UINT64 signalingEndTime;
    UINT64 signalingCallTime;
    SignalingClientStats signalingClientStats; //!< Signaling client metrics stats. Reference in Stats.h
} SignalingClientMetrics, *PSignalingClientMetrics;

/**
 * @brief KVS ICE Agent Collection of ICE agent related stats. Can be expanded in the future
 */
typedef struct {
    UINT32 version;                    //!< Structure version
    KvsIceAgentStats kvsIceAgentStats; //!< ICE agent metrics. Reference in Stats.h
} KvsIceAgentMetrics, *PKvsIceAgentMetrics;

/**
 * @brief SignalingStats Collection of signaling related stats. Can be expanded in the future
 */
typedef struct {
    UINT32 version;                          //!< Structure version
    PeerConnectionStats peerConnectionStats; //!< Peer connection metrics stats. Reference in Stats.h
} PeerConnectionMetrics, *PPeerConnectionMetrics;

/**
 * @brief The stats object is populated based on RTCStatsType request
 *
 */
typedef struct {
    UINT64 timestamp;                    //!< Timestamp of request for stats
    RTC_STATS_TYPE requestedTypeOfStats; //!< Type of stats requested. Set to RTC_ALL to get all supported stats
    RtcStatsObject rtcStatsObject;       //!< Object that is populated by the SDK on request
} RtcStats, *PRtcStats;

/**
 * @brief The stats object is populated by the application to include details about the encoder
 */
typedef struct {
    UINT32 targetBitrate;  //!< It is the current target bitrate configured for this particular SSRC and is the Transport Independent Application
                           //!< Specific (TIAS) bitrate [RFC3890]. Typically, the target bitrate is a configuration parameter provided to the codec's
                           //!< encoder and does not count the size of the IP or other transport layers like TCP or UDP. It is measured in bits per
                           //!< second and the bitrate is calculated over a 1 second window.
    UINT16 width;          //!< Only valid for video.
    UINT16 height;         //!< Only valid for video.
    UINT16 bitDepth;       //!< Only valid for video. bits per pixel (24, 30, 36), note it's not per channel but per pixel
    UINT32 encodeTimeMsec; //!< milliseconds spent encoding frames since last encoder update
    BOOL voiceActivity;    //!< Only valid for audio. TRUE if last audio packet contained voice.
    DOMString encoderImplementation; //!< encoder name eg "libvpx" or "x264"
} RtcEncoderStats, *PRtcEncoderStats;
/*!@} */

////////////////////////////////////////////////////
/// Public functions
////////////////////////////////////////////////////

/*! \addtogroup PublicMemberFunctions
 * @{
 */

/**
 * @brief Set up rolling buffer configuration - max duration of media to store (sec) and expected max bitrate (bips) of the encoded media
 *
 *
 * @param[in] PRtcRtpTransceiver IN/Initialized and configured RtcRtpTransceiver
 * @param[in] PRtcMediaStreamTrack IN/Initialized media stream track information
 * @param[in] DOUBLE IN/Rolling buffer duration in seconds
 * @param[in] DOUBLE IN/Rolling buffer bitrate in bits/second
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS configureTransceiverRollingBuffer(PRtcRtpTransceiver, PRtcMediaStreamTrack, DOUBLE, DOUBLE);

/**
 * @brief Initialize a RtcPeerConnection with the provided Configuration
 *
 * Reference: https://www.w3.org/TR/webrtc/#constructor
 *
 * @param[in] PConfiguration Configuration to initialize provided RtcPeerConnection
 * @param[in,out] PRtcPeerConnection Uninitialized RtcPeerConnection
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS createPeerConnection(PRtcConfiguration, PRtcPeerConnection*);

/**
 * @brief Free a RtcPeerConnection
 *
 * @param[in] PRtcPeerConnection* RtcPeerConnection that is to be freed
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS freePeerConnection(PRtcPeerConnection*);

/**
 * @brief Set a callback when new Ice collects new local candidate.
 *
 * NOTE: When IceAgent is done with collecting candidates,
 * RtcOnIceCandidate will be called with NULL.
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] UINT64 User customData that will be passed along when RtcOnIceCandidate is called
 * @param[in] RtcOnIceCandidate User callback when new local candidate is found
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS peerConnectionOnIceCandidate(PRtcPeerConnection, UINT64, RtcOnIceCandidate);

/**
 * @brief Set a callback for transport-wide sender bandwidth estimation results
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] UINT64 User customData that will be passed along when RtcOnSenderBandwidthEstimation is called
 * @param[in] RtcOnSenderBandwidthEstimation User RtcOnSenderBandwidthEstimation callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS peerConnectionOnSenderBandwidthEstimation(PRtcPeerConnection, UINT64, RtcOnSenderBandwidthEstimation);

/**
 * @brief Configure a custom TWCC feedback received callback.
 * When TWCC feedback arrives from the remote peer, this callback is invoked to update the congestion state.
 * If not set, the SDK uses a default EMA-smoothed least-squares trendline estimator.
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] UINT64 User customData that will be passed along when the callback is called
 * @param[in] RtcOnTwccFeedbackReceived User callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS setOnTwccFeedbackReceived(PRtcPeerConnection, UINT64, RtcOnTwccFeedbackReceived);

/**
 * @brief Configure a callback invoked when the SDK has congestion context ready for the application.
 * The application uses this to adjust encoder bitrate or other media parameters.
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] UINT64 User customData that will be passed along when the callback is called
 * @param[in] RtcOnPeerCongestionFeedback User callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS setOnPeerCongestionFeedbackFn(PRtcPeerConnection, UINT64, RtcOnPeerCongestionFeedback);

/**
 * Set a callback for data channel
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] UINT64 User customData that will be passed along when RtcOnDataChannel is called
 * @param[in] RtcOnDataChannel User RtcOnDataChannel callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS peerConnectionOnDataChannel(PRtcPeerConnection, UINT64, RtcOnDataChannel);

/**
 * Set a callback for connection state change
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] UINT64 User customData that will be passed along when RtcOnDataChannel is called
 * @param[in] RtcOnIceCandidate User RtcOnConnectionStateChange callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS peerConnectionOnConnectionStateChange(PRtcPeerConnection, UINT64, RtcOnConnectionStateChange);

/**
 * Load the sdp field of PRtcSessionDescriptionInit with pending or current local session description.
 * As offerer, this builds a new offer, and the SSRCs of the next answer go to the transceivers of its m-lines.
 * For the same peer connection, run createOffer(), setRemoteDescription() and this call one at a time, never on two threads at once.
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in,out] PRtcSessionDescriptionInit IN/PRtcSessionDescriptionInit whose sdp field will be modified.
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS peerConnectionGetLocalDescription(PRtcPeerConnection, PRtcSessionDescriptionInit);

/**
 * Load the sdp field of PRtcSessionDescriptionInit with current local session description
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in,out] PRtcSessionDescriptionInit IN/PRtcSessionDescriptionInit whose sdp field will be modified.
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS peerConnectionGetCurrentLocalDescription(PRtcPeerConnection, PRtcSessionDescriptionInit);

/**
 * @brief Populate the provided answer that contains an RFC 3264 offer
 * with the supported configurations for the session.
 * For the same peer connection, run peerConnectionGetLocalDescription(), setRemoteDescription() and this call one at a time, never on two
 * threads at once.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-createoffer
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in,out] PRtcSessionDescriptionInit IN/answer that describes the supported configurations of the RtcPeerConnection
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS createOffer(PRtcPeerConnection, PRtcSessionDescriptionInit);

/**
 * @brief The canTrickleIceCandidates attribute indicates whether the remote peer is able to accept trickled ICE candidates.
 * The value is determined based on whether a remote description indicates support for trickle ICE. Prior to the completion
 * of setRemoteDescription, this value is null.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-cantrickleicecandidates
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 *
 * @return NullableBool if not null, indicate whether remote support trickle ICE.
 */
PUBLIC_API NullableBool canTrickleIceCandidates(PRtcPeerConnection);

/**
 * @brief Populate the provided answer that contains an RFC 3264 answer
 * with the supported configurations for the session.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-createanswer
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in,out] PRtcSessionDescriptionInit IN/answer that describes the supported configurations of the RtcPeerConnection
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS createAnswer(PRtcPeerConnection, PRtcSessionDescriptionInit);

/**
 * @brief Create a JSON string from RtcSessionDescriptionInit

 * @param[in] PRtcSessionDescriptionInit Source RtcSessionDescriptionInit that will become JSON string
 * @param[out] PCHAR JSON string generated from PRtcSessionDescriptionInit
 * @param[out] PUINT32 If PCHAR is null this is the required buffer size. If PCHAR is non-NULL this is the length of the output
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS serializeSessionDescriptionInit(PRtcSessionDescriptionInit, PCHAR, PUINT32);

/**
 * @brief Parses a JSON string and returns an allocated PSessionDescriptionInit
 *
 * @param[in] PCHAR JSON String of a RtcSessionDescriptionInit
 * @param[in] UINT32 Length of JSON String
 * @param[out] PRtcSessionDescriptionInit RtcSessionDescriptionInit populated from JSON String
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS deserializeSessionDescriptionInit(PCHAR, UINT32, PRtcSessionDescriptionInit);

/**
 * @brief Parses a JSON string and populates a PRtcIceCandidateInit

 * @param[in] PCHAR JSON String of a PRtcIceCandidateInit
 * @param[in] UINT32 Length of JSON String
 * @param[out] PRtcIceCandidateInit PRtcIceCandidateInit populated from JSON String
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS deserializeRtcIceCandidateInit(PCHAR, UINT32, PRtcIceCandidateInit);

/**
 * @brief Instructs the RtcPeerConnection to apply the supplied RtcSessionDescriptionInit
 * as the local description.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-setlocaldescription
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param [in,out]PRtcSessionDescriptionInit IN/SessionDescriptionInit that becomes our new local description
 *
 * @return - STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS setLocalDescription(PRtcPeerConnection, PRtcSessionDescriptionInit);

/**
 * @brief Instructs the RtcPeerConnection to apply
 * the supplied RtcSessionDescriptionInit as the remote description.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-setremotedescription
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in,out] PRtcSessionDescriptionInit IN/RtcSessionDescriptionInit that becomes our new remote description
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success.
 * STATUS_ICE_RESTART_STALE_ANSWER if the description is an answer to an offer created before the last restartIce() returned.
 * Nothing is applied. Drop it, and apply the answer to the next offer.
 * STATUS_ICE_RESTART_ALREADY_RUNNING if another thread is restarting ICE on this RtcPeerConnection, and the description's ICE
 * credentials were not applied. Once that restart returns, call setRemoteDescription() again only if this is still the latest
 * description from the remote peer.
 */
PUBLIC_API STATUS setRemoteDescription(PRtcPeerConnection, PRtcSessionDescriptionInit);

/**
 * @brief Instructs the RtcPeerConnection that ICE should be restarted. Subsequent calls to createOffer will create
 * descriptions to restart ICE.
 *
 * An answer to an offer created before restartIce() returns cannot connect. From the call until createOffer() creates an
 * offer after it returns, setRemoteDescription() refuses answers with STATUS_ICE_RESTART_STALE_ANSWER. This does not apply
 * if restartIce() fails.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-restartice
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 *
 * @return - STATUS code of the execution. STATUS_SUCCESS on success. STATUS_ICE_RESTART_ALREADY_RUNNING if
 * another thread is restarting ICE on this RtcPeerConnection. The ICE credentials are then unchanged. That restart already
 * gives new ICE credentials, so do not call restartIce() again for the same event. While a restart called from
 * onConnectionStateChange() on DISCONNECTED runs, restartIce() waits for it, then restarts again. If that DISCONNECTED
 * comes from expired ICE consent, restartIce() returns STATUS_ICE_RESTART_ALREADY_RUNNING instead.
 */
PUBLIC_API STATUS restartIce(PRtcPeerConnection);

/**
 * @brief Close the underlying DTLS session and IceAgent connection. Trigger RtcOnConnectionStateChange to RTC_PEER_CONNECTION_STATE_CLOSED
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-close
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 *
 * @return - STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS closePeerConnection(PRtcPeerConnection);

/**
 * @brief Dynamically update the ICE servers for an existing peer connection
 *
 * This function allows adding new ICE servers to an already created peer connection.
 * New TURN servers will have relay candidates created automatically, enabling
 * progressive ICE server delivery for improved connection establishment performance.
 * Not allowed when KvsRtcConfiguration.iceServersFinal was set at creation.
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] PRtcIceServer Array of new ICE servers to add
 * @param[in] UINT32 Number of ICE servers in the array
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success, STATUS_ICE_SERVERS_FINAL if iceServersFinal is set
 */
PUBLIC_API STATUS peerConnectionUpdateIceServers(PRtcPeerConnection, PRtcIceServer, UINT32);

/**
 * @brief Create a new RtcRtpTransceiver and add it to the set of transceivers.
 *
 * Reference https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-addtransceiver
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] PRtcMediaStreamTrack Stream track information for the codec appropriate codec, or NULL for RECVONLY
 * @param[in] PRtcRtpTransceiverInit PRtcRtpTransceiverInit that may configure our new Transceiver
 * @param[in,out] PRtcRtpTransceiver* IN/Initialized and configured RtcRtpTransceiver
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS addTransceiver(PRtcPeerConnection, PRtcMediaStreamTrack, PRtcRtpTransceiverInit, PRtcRtpTransceiver*);

/**
 * @brief Set a callback for transceiver frame
 *
 * @param[in] PRtcRtpTransceiver Populated RtcRtpTransceiver struct
 * @param[in] UINT64 User customData that will be passed along when RtcOnFrame is called
 * @param[in] RtcOnFrame User RtcOnFrame callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS transceiverOnFrame(PRtcRtpTransceiver, UINT64, RtcOnFrame);

/**
 * @brief Set a callback for bandwidth estimation results
 *
 * @param[in] PRtcRtpTransceiver Populated RtcRtpTransceiver struct
 * @param[in] UINT64 User customData that will be passed along when RtcOnBandwidthEstimation is called
 * @param[in] RtcOnBandwidthEstimation User RtcOnBandwidthEstimation callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS transceiverOnBandwidthEstimation(PRtcRtpTransceiver, UINT64, RtcOnBandwidthEstimation);

/**
 * @brief Set a callback for picture loss packet (PLI)
 *
 * @param[in] PRtcRtpTransceiver Populated RtcRtpTransceiver struct
 * @param[in] UINT64 User customData that will be passed along when RtcOnPictureLoss is called
 * @param[in] RtcOnPictureLoss User RtcOnPictureLoss callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS transceiverOnPictureLoss(PRtcRtpTransceiver, UINT64, RtcOnPictureLoss);

/**
 * @brief Set a callback for received frames that the jitter buffer drops
 *
 * @param[in] PRtcRtpTransceiver Populated RtcRtpTransceiver struct
 * @param[in] UINT64 User customData that will be passed along when RtcOnFrameDropped is called
 * @param[in] RtcOnFrameDropped User RtcOnFrameDropped callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS transceiverOnFrameDropped(PRtcRtpTransceiver, UINT64, RtcOnFrameDropped);

/**
 * @brief Send a Picture Loss Indication (PLI) to ask the remote sender for a new keyframe
 *
 * Reference: https://tools.ietf.org/html/rfc4585#section-6.3.1
 *
 * @param[in] PRtcRtpTransceiver Video transceiver that receives the remote video
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success.
 *         STATUS_INVALID_ARG if the transceiver is not a video transceiver.
 *         STATUS_INVALID_OPERATION if the remote SSRC is not known yet, i.e. before the remote description is set.
 *         STATUS_RTCP_PLI_NOT_NEGOTIATED if the remote description does not list "a=rtcp-fb:<payload type> nack pli"
 *         for this transceiver (RFC 4585 section 4.2).
 *         STATUS_SRTP_NOT_READY_YET before DTLS completes.
 */
PUBLIC_API STATUS transceiverSendPictureLoss(PRtcRtpTransceiver);

/**
 * @brief Override the H264 fmtp string advertised in SDP offers and answers for this transceiver.
 *
 * By default the SDK advertises a Baseline-profile fmtp (DEFAULT_H264_FMTP). Use this to pin a
 * different fmtp (for example, a different profile-level-id) when the local encoder/decoder
 * requires it. Pass NULL or an empty string to clear the override and fall back to the default.
 *
 * Only applied to H264 (RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE);
 * ignored for other codecs.
 *
 * @param[in] PRtcRtpTransceiver Transceiver returned from addTransceiver()
 * @param[in] PCHAR Null-terminated fmtp string (without the "a=fmtp:<pt> " prefix), or NULL to clear
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS transceiverSetFmtp(PRtcRtpTransceiver, PCHAR);

/**
 * @brief Frees the previously created transceiver object
 *
 * This method is currently a no-op as Transceivers are freed when freePeerConnection is called
 * in the future when renegotiation is supported this will be useful to remove Transceivers at anytime
 *
 * @param[in,out/opt] PRtcRtpTransceiver* in,out/OPT RtcRtpTransceiver to be freed
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS freeTransceiver(PRtcRtpTransceiver*);

/**
 * @brief Initializes global state needed for all RtcPeerConnections. It must only be called once
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS initKvsWebRtc(VOID);

/**
 * @brief Deinitializes global state needed for all RtcPeerConnections. It must only be called once
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS deinitKvsWebRtc(VOID);

/**
 * @brief Adds to the list of codecs we support receiving.
 *
 * NOTE: The remote MUST only send codecs we declare
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] RTC_CODEC Codec that we support receiving.
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS addSupportedCodec(PRtcPeerConnection, RTC_CODEC);

/**
 * @brief Packetizes and sends media via the configuration specified by the RtcRtpTransceiver
 *
 * @param[in] PRtcRtpTransceiver Configured and connected RtcRtpTransceiver to send media
 * @param[in] PFrame Frame of media that will be sent
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success. STATUS_RTP_OUTBOUND_FRAME_TOO_LARGE if the frame is larger than
 *         MAX_OUTBOUND_FRAME_SIZE_BYTES; nothing is sent.
 */
PUBLIC_API STATUS writeFrame(PRtcRtpTransceiver, PFrame);

/** @brief call this function to update stats which depend on external encoder
 *  @param[in] PRtcRtpTransceiver transceiver for which encoder stats will be updated
 *  @param[in] PRtcEncoderStats populated in the application layer which is then consumed as part
 *  of outgoingRtpStats
 */
PUBLIC_API STATUS updateEncoderStats(PRtcRtpTransceiver, PRtcEncoderStats);

/**
 * @brief Provides a remote candidate to the ICE Agent.
 *
 * This method can also be used to indicate the end of remote candidates
 * when called with an empty string for the candidate member.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dom-rtcpeerconnection-addicecandidate
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] PCHAR New remote ICE candidate to add
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS addIceCandidate(PRtcPeerConnection, PCHAR);

/**
 * @brief createDataChannel creates a new RtcDataChannel object with the given label.
 *
 * NOTE: The RtcDataChannelInit dictionary can be used to configure properties of the underlying
 * channel such as data reliability.
 * NOTE: A channel that uses in-band negotiation (DCEP) can only be created before the SCTP association is
 * established. A negotiated channel (RtcDataChannelInit.negotiated = TRUE with an id) can be created at any
 * time; created after the association, it is open immediately and its onOpen callback fires on registration.
 * Such a channel can receive before dataChannelOnMessage() is called, and those messages are dropped: create it
 * with createDataChannelWithCallbacks() instead.
 *
 * Reference: https://www.w3.org/TR/webrtc/#methods-11
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] PCHAR Data channel Name
 * @param[in] PRtcDataChannelInit Allowed to be NULL/defines underlying channel properties
 * @param[out] PRtcDataChannel* Created data channel with supplied channel name
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success. STATUS_INVALID_ARG when negotiated is TRUE and id is
 * empty or not below 300. STATUS_SCTP_STREAM_ID_IN_USE when another data channel already uses the id.
 * STATUS_INVALID_OPERATION when an in-band channel is created after the SCTP association is established.
 */
PUBLIC_API STATUS createDataChannel(PRtcPeerConnection, PCHAR, PRtcDataChannelInit, PRtcDataChannel*);

/**
 * @brief createDataChannelWithCallbacks is createDataChannel() with the message and open callbacks set as the
 * channel is created, so that it receives from the first message.
 *
 * Use it for a negotiated channel created after the SCTP association is established: that channel is open as
 * soon as it exists, and the peer may send on it right away. Its onOpen callback runs before this function
 * returns. For other channels, it is the same as createDataChannel() followed by dataChannelOnMessage() and
 * dataChannelOnOpen().
 *
 * @param[in] PRtcPeerConnection Initialized RtcPeerConnection
 * @param[in] PCHAR Data channel Name
 * @param[in] PRtcDataChannelInit Allowed to be NULL/defines underlying channel properties
 * @param[in] UINT64 User customData passed to both callbacks
 * @param[in] RtcOnMessage Message callback; allowed to be NULL
 * @param[in] RtcOnOpen Open callback; allowed to be NULL
 * @param[out] PRtcDataChannel* Created data channel with supplied channel name
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success. STATUS_INVALID_ARG when negotiated is TRUE and id is
 * empty or not below 300. STATUS_SCTP_STREAM_ID_IN_USE when another data channel already uses the id.
 * STATUS_INVALID_OPERATION when an in-band channel is created after the SCTP association is established.
 */
PUBLIC_API STATUS createDataChannelWithCallbacks(PRtcPeerConnection, PCHAR, PRtcDataChannelInit, UINT64, RtcOnMessage, RtcOnOpen, PRtcDataChannel*);

/**
 * @brief Set a callback for data channel message
 *
 * Messages that arrive before the callback is set are dropped. A negotiated channel created after the SCTP
 * association is established can receive as soon as it exists: create it with createDataChannelWithCallbacks().
 *
 * @param[in] PRtcDataChannel Data channel struct created by createDataChannel()
 * @param[in] UINT64 User customData that will be passed along when RtcOnMessage is called
 * @param[in] RtcOnMessage User RtcOnMessage callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS dataChannelOnMessage(PRtcDataChannel, UINT64, RtcOnMessage);

/**
 * @brief Set a callback for data channel open
 *
 * For a channel that is already open (a negotiated channel created on an established
 * association, or a remote channel), the callback runs before this function returns.
 * It runs once per channel.
 *
 * @param[in] PRtcDataChannel Data channel struct created by createDataChannel()
 * @param[in] UINT64 User customData that will be passed along when RtcOnOpen is called
 * @param[in] RtcOnOpen User RtcOnOpen callback
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS dataChannelOnOpen(PRtcDataChannel, UINT64, RtcOnOpen);

/**
 * @brief Send data via the PRtcDataChannel
 *
 * Each call sends one message. For a single message of up to MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES, you do not
 * need to split the message. Otherwise, split it into messages of up to MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES, and
 * reassemble them on the other side.
 *
 * Reference: https://www.w3.org/TR/webrtc/#dfn-send
 *
 * @param[in] PRtcDataChannel Configured and connected PRtcDataChannel
 * @param[in] BOOL Is message binary, if false will be delivered as a string
 * @param[in] PBYTE Data that you wish to send
 * @param[in] UINT32 Length of the PBYTE you wish to send
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success. STATUS_SCTP_OUTBOUND_MESSAGE_TOO_LARGE if the message is
 *         larger than MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES; nothing is sent.
 *
 */
PUBLIC_API STATUS dataChannelSend(PRtcDataChannel, BOOL, PBYTE, UINT32);

/**
 * @brief Use the process described in https://tools.ietf.org/html/rfc5780#section-4.3 to
 * discover NAT behavior.
 *
 * @param[in] PCHAR STUN hostname. Need to in form of stun:hostname:port
 * @param[out] NAT_BEHAVIOR* detected NAT mapping behavior
 * @param[out] NAT_BEHAVIOR* detected NAT filtering behavior
 * @param[in] IceSetInterfaceFilterFunc filter function for selecting local network interface to create socket. Optional.
 * @param[in] UINT64 User data for filter function
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 *
 */
PUBLIC_API STATUS discoverNatBehavior(PCHAR, NAT_BEHAVIOR*, NAT_BEHAVIOR*, IceSetInterfaceFilterFunc, UINT64);

/**
 * @brief Return the string representation for each NAT_BEHAVIOR enum
 *
 * @param[in] natBehavior the NAT_BEHAVIOR enum
 *
 * @return PCHAR string representation for the NAT_BEHAVIOR enum
 *
 */
PUBLIC_API PCHAR getNatBehaviorStr(NAT_BEHAVIOR natBehavior);

/**
 * @brief Creates a Signaling client and returns a handle to it
 *
 * @param[in] PSignalingClientInfo Signaling client info
 * @param[in] PChannelInfo Signaling channel info to use/create a channel
 * @param[in] PSignalingClientCallbacks Signaling callbacks for event notifications
 * @param[in] PAwsCredentialProvider Credential provider for auth integration
 * @param[out] PSIGNALING_CLIENT_HANDLE Returned signaling client handle
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS createSignalingClientSync(PSignalingClientInfo, PChannelInfo, PSignalingClientCallbacks, PAwsCredentialProvider,
                                            PSIGNALING_CLIENT_HANDLE);

/**
 * @brief Frees the Signaling client object
 *
 * NOTE: The call is idempotent.
 * NOTE: Blocks until the signaling client's internal threads (reconnect, WSS listener, receive workers) have
 *       exited, which includes any of their in-flight callbacks. It may take longer to return while a reconnect
 *       attempt is in progress. A received message whose worker had not yet started invoking messageReceivedFn
 *       when this call began is dropped rather than delivered during the free; a worker already inside
 *       messageReceivedFn completes it, and this call waits for it.
 * NOTE: Must not be called from a signaling callback. A call from messageReceivedFn, or from stateChangeFn /
 *       errorReportFn while they run on one of the SDK's internal threads, is detected and returns
 *       STATUS_SIGNALING_FREE_FROM_CALLBACK, leaving the handle valid. stateChangeFn and errorReportFn can also be
 *       invoked on the application's own thread from inside a signaling API call (for example
 *       signalingClientFetchSync() or signalingClientConnectSync()); such a call cannot be detected and must
 *       not free the client either, since the API call is still using it. Free the client from a thread that
 *       is not inside a signaling callback or API call.
 * NOTE: Because the call waits for in-flight callbacks, do not hold a lock across it that one of your signaling
 *       callbacks also acquires; the two would deadlock.
 *
 * @param[in,out/opt] PSIGNALING_CLIENT_HANDLE Signaling client handle to free
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS freeSignalingClient(PSIGNALING_CLIENT_HANDLE);

/**
 * @brief Send a message through a Signaling client.
 *
 * NOTE: The call will fail if the client is not in the CONNECTED state.
 * NOTE: This is a synchronous call. It will block and wait for sending the data and await for the ACK from the service.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 * @param[in] PSignalingMessage Message to send.
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientSendMessageSync(SIGNALING_CLIENT_HANDLE, PSignalingMessage);

/**
 * @brief Free the SignalingMessage payload.
 *
 * Symmetric helper for releasing whatever resources the payload uses.
 * Behaviour depends on the build mode:
 *  - `PREFER_DYNAMIC_ALLOCS=ON` (DYNAMIC_SIGNALING_PAYLOAD): the SDK
 *    allocated the receive-side payload inside the parser via its own
 *    allocator. This helper frees it through the same allocator. Calling
 *    free() / application-side MEMFREE() is unsafe in shared-library builds
 *    (mismatched allocator) and in test builds (instrumented-allocator
 *    header mismatch).
 *  - `PREFER_DYNAMIC_ALLOCS=OFF` (default): the payload is an inline array
 *    inside SignalingMessage and there's nothing to free; the call is a
 *    no-op. Safe to invoke unconditionally so callers don't need their own
 *    `#ifdef`.
 *
 * Call this on every SignalingMessage the SDK populates — including on
 * failure paths. The SDK zeros the message struct before parsing, so the
 * call is safe even when nothing was allocated; but if parsing fails after
 * the payload has been allocated, skipping this call leaks that buffer.
 * Treat it like a destructor that pairs with any SDK call which fills in
 * a SignalingMessage / ReceivedSignalingMessage out-param.
 *
 * Safe to call with a NULL pMessage.
 *
 * @param[in,out] pMessage SignalingMessage whose payload should be released.
 */
PUBLIC_API VOID freeSignalingMessagePayload(PSignalingMessage pMessage);

/**
 * @brief Gets the retrieved ICE configuration information object count
 *
 * NOTE: The call will fail if the client is not in the CONNECTED state.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 * @param[out] PUINT32 The count of the ICE configuration information objects
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientGetIceConfigInfoCount(SIGNALING_CLIENT_HANDLE, PUINT32);

/**
 * @brief Gets the ICE configuration information object given its index
 *
 * NOTE: The call will fail if the client is not in the CONNECTED state.
 * IMPORTANT: The returned pointer to the ICE configuration information object points to internal structures
 * and its contents should not be modified.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 * @param[in] UINT32 Index of the ICE configuration information object to retrieve
 * @param[out] PIceConfigInfo The pointer to the ICE configuration information object
 *
 * @return STATUS code of execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientGetIceConfigInfo(SIGNALING_CLIENT_HANDLE, UINT32, PIceConfigInfo*);

/**
 * @brief Fetches all assets needed to ready the state machine before attempting to connect.
 *        Can also be used to reallocate missing / expired assets before reconnecting.
 *
 * NOTE: Returns STATUS_SIGNALING_FREE_IN_PROGRESS, without waiting for the SDK's threads, when called from a
 *       signaling callback that runs on one of the SDK's internal threads while freeSignalingClient() runs on
 *       another thread. A call that had already passed that check when freeSignalingClient() started waits a
 *       bounded time for the listener and reconnect threads and may return another status. From any other thread
 *       the call must not overlap freeSignalingClient(): the client can be freed while it runs.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientFetchSync(SIGNALING_CLIENT_HANDLE);

/**
 * @brief Connects the signaling client to the web socket in order to send/receive messages.
 *
 * NOTE: The call will succeed only when the signaling client is in a ready state.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientConnectSync(SIGNALING_CLIENT_HANDLE);

/**
 * @brief Disconnects the signaling client.
 *
 * NOTE: Returns STATUS_SUCCESS, without waiting for the SDK's threads, when called from a signaling callback that
 *       runs on one of the SDK's internal threads while freeSignalingClient() runs on another thread:
 *       freeSignalingClient() disconnects the client. A call that had already passed that check when
 *       freeSignalingClient() started waits a bounded time for the listener and reconnect threads and may return
 *       another status. From any other thread the call must not overlap freeSignalingClient(): the client can be
 *       freed while it runs.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientDisconnectSync(SIGNALING_CLIENT_HANDLE);

/**
 * @brief Gets the Signaling client current state.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 * @param[out] PSIGNALING_CLIENT_STATE Current state of the signaling client as an UINT32 enum
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientGetCurrentState(SIGNALING_CLIENT_HANDLE, PSIGNALING_CLIENT_STATE);

/**
 * Gets a literal string representing a Signaling client state.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 * @param[out] PCHAR* Read only string representing the state
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientGetStateString(SIGNALING_CLIENT_STATE, PCHAR*);

/**
 * @brief Deletes the signaling channel referenced by SIGNALING_CLIENT_HANDLE
 *
 * NOTE: The function is intended to be used to clean up the backend resources and
 * as such should be called at the end of the lifecycle of the signaling channel resource.
 * Attempting to connect to the channel or send a message will result in an
 * error or an unpredictable results after this call.
 *
 * NOTE: The call transitions the signaling client state machine to a terminal state
 * even if the call fails. The proper handling on success and on an error is to
 * free the signaling client.
 *
 * NOTE: Returns STATUS_SIGNALING_FREE_IN_PROGRESS, without waiting for the SDK's threads and without touching the
 *       state machine, when called from a signaling callback that runs on one of the SDK's internal threads while
 *       freeSignalingClient() runs on another thread. A call that had already passed that check when
 *       freeSignalingClient() started waits a bounded time for the listener and reconnect threads and may return
 *       another status. From any other thread the call must not overlap freeSignalingClient(): the client can be
 *       freed while it runs.
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS signalingClientDeleteSync(SIGNALING_CLIENT_HANDLE);

/**
 * @brief Get signaling related metrics
 *
 * @param[in] SIGNALING_CLIENT_HANDLE Signaling client handle
 * @param[in,out] PSignalingClientMetrics Signaling stats
 */
PUBLIC_API STATUS signalingClientGetMetrics(SIGNALING_CLIENT_HANDLE, PSignalingClientMetrics);

/**
 * @brief Get peer connection related metrics
 *
 * @param[in] PRtcPeerConnection Peer connection object
 * @param[in,out] PPeerConnectionMetrics Peer connection stats object
 */
PUBLIC_API STATUS peerConnectionGetMetrics(PRtcPeerConnection, PPeerConnectionMetrics);

/**
 * @brief Get peer connection related metrics
 *
 * @param[in] PRtcPeerConnection Peer connection object
 * @param[in,out] PKvsIceAgentMetrics KVS ICE agent stats object
 */
PUBLIC_API STATUS iceAgentGetMetrics(PRtcPeerConnection, PKvsIceAgentMetrics);

/**
 * @brief Get the relevant/all metrics based on the RTCStatsType field. This does not include
 * any signaling related metrics. The caller of the API is expected to populate requestedTypeOfStats
 * member of PRtcStats object with one of the values in RTC_STATS_TYPE
 *
 * Stats specific expectations:
 * IceServerStats: This return stats for a specific ICE server. In a multi server configuration, it is upto
 * to the application to get Stats for every server being supported / desired server. The application
 * is expected to pass in the specific iceServerIndex for which the stats are desired

 * @param [in] PRtcPeerConnection Peer connection for which the stats need to be collected
 * @param [in] PRtcRtpTransceiver set to desired transceiver for RTP stats, NULL otherwise
 * If set to NULL for RTP stats, the stats for the last added transceiver are returned, or for the first added one when
 * KvsRtcConfiguration.keepTransceiverAddOrder is TRUE.
 * @param [in,out] PRtcStats The stats object with the RTCStatsType field populated
 *
 * Reference: https://www.w3.org/TR/webrtc/#rtcpeerconnection-interface-extensions-1
 */
PUBLIC_API STATUS rtcPeerConnectionGetMetrics(PRtcPeerConnection, PRtcRtpTransceiver, PRtcStats);

/**
 * @brief Creates an RtcCertificate object

 * @param [in, out] RtcCertificate object that will be generated and returned.
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS createRtcCertificate(PRtcCertificate*);

/**
 * @brief Frees previously generated RtcCertificate object

 * @param [in, out] RtcCertificate object that will be freed if not NULL.
 *
 * @return STATUS code of the execution. STATUS_SUCCESS on success
 */
PUBLIC_API STATUS freeRtcCertificate(PRtcCertificate);

/*!@} */
#ifdef __cplusplus
}
#endif
#endif /* __KINESIS_VIDEO_WEBRTC_CLIENT_INCLUDE__ */
