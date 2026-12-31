/*******************************************
IceAgent internal include file
*******************************************/
#ifndef __KINESIS_VIDEO_WEBRTC_CLIENT_ICE_AGENT__
#define __KINESIS_VIDEO_WEBRTC_CLIENT_ICE_AGENT__

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define KVS_ICE_MAX_CANDIDATE_PAIR_COUNT                       1024
#define KVS_ICE_MAX_REMOTE_CANDIDATE_COUNT                     100
#define KVS_ICE_MAX_LOCAL_CANDIDATE_COUNT                      100
#define KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT (10 * HUNDREDS_OF_NANOS_IN_A_SECOND)
#define KVS_ICE_CONNECTIVITY_CHECK_TIMEOUT                                                                                                           \
    (12 * HUNDREDS_OF_NANOS_IN_A_SECOND) // This should be greater than KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT to ensure there is
                                         // buffer wait time for connectivity checks with the pairs formed with near timeout created pairs
#define KVS_ICE_CANDIDATE_NOMINATION_TIMEOUT                                                                                                         \
    (12 * HUNDREDS_OF_NANOS_IN_A_SECOND) // This should be greater than KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT to ensure there is some
                                         // buffer for nomination with near timeout generated candidates
#define KVS_ICE_SEND_KEEP_ALIVE_INTERVAL         (15 * HUNDREDS_OF_NANOS_IN_A_SECOND)
#define KVS_ICE_TURN_CONNECTION_SHUTDOWN_TIMEOUT (1 * HUNDREDS_OF_NANOS_IN_A_SECOND)
#define KVS_ICE_DEFAULT_TIMER_START_DELAY        (3 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND)
#define KVS_ICE_SHORT_CHECK_DELAY                (50 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND)

// Consent freshness (RFC 7675): a binding request on the pair in use this often, give or take
// KVS_ICE_CONSENT_CHECK_JITTER_PERCENT. An ICE-lite peer sends no checks of its own and may end the session once ours stop
#define KVS_ICE_CONSENT_CHECK_INTERVAL       (5 * HUNDREDS_OF_NANOS_IN_A_SECOND)
#define KVS_ICE_CONSENT_CHECK_JITTER_PERCENT 20
// Consent is lost this long after the last authenticated answer on the pair in use, and ICE fails
#define KVS_ICE_CONSENT_EXPIRY (30 * HUNDREDS_OF_NANOS_IN_A_SECOND)

// Ta in https://tools.ietf.org/html/rfc8445
#define KVS_ICE_CONNECTION_CHECK_POLLING_INTERVAL  (50 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND)
#define KVS_ICE_STATE_READY_TIMER_POLLING_INTERVAL (1 * HUNDREDS_OF_NANOS_IN_A_SECOND)
// Delay from READY until the sockets of local candidates not in use are detached
#define KVS_ICE_UNUSED_SOCKETS_DETACH_DELAY (5 * HUNDREDS_OF_NANOS_IN_A_SECOND)
/* Control the calling rate of iceCandidateGatheringTimerTask. Can affect STUN TURN candidate gathering time */
#define KVS_ICE_GATHER_CANDIDATE_TIMER_POLLING_INTERVAL (50 * HUNDREDS_OF_NANOS_IN_A_MILLISECOND)

/* ICE should've received at least one keep alive within this period. Since keep alives are send every 15s */
#define KVS_ICE_ENTER_STATE_DISCONNECTION_GRACE_PERIOD (2 * KVS_ICE_SEND_KEEP_ALIVE_INTERVAL)
#define KVS_ICE_ENTER_STATE_FAILED_GRACE_PERIOD        (15 * HUNDREDS_OF_NANOS_IN_A_SECOND)

#define STUN_HEADER_MAGIC_BYTE_OFFSET 4

#define KVS_ICE_MAX_RELAY_CANDIDATE_COUNT                  4
#define KVS_ICE_MAX_NEW_LOCAL_CANDIDATES_TO_REPORT_AT_ONCE 10

// https://tools.ietf.org/html/rfc5245#section-4.1.2.1
#define ICE_PRIORITY_HOST_CANDIDATE_TYPE_PREFERENCE             126
#define ICE_PRIORITY_SERVER_REFLEXIVE_CANDIDATE_TYPE_PREFERENCE 100
#define ICE_PRIORITY_PEER_REFLEXIVE_CANDIDATE_TYPE_PREFERENCE   110
#define ICE_PRIORITY_RELAYED_CANDIDATE_TYPE_PREFERENCE          0
#define ICE_PRIORITY_LOCAL_PREFERENCE                           65535

#define IS_STUN_PACKET(pBuf)       (getInt32(*(PUINT32) ((pBuf) + STUN_HEADER_MAGIC_BYTE_OFFSET)) == STUN_HEADER_MAGIC_COOKIE)
#define GET_STUN_PACKET_SIZE(pBuf) ((UINT32) getInt16(*(PINT16) ((pBuf) + SIZEOF(UINT16))))

#define IS_CANN_PAIR_SENDING_FROM_RELAYED(p) ((p)->local->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED)

#define KVS_ICE_DEFAULT_TURN_PROTOCOL KVS_SOCKET_PROTOCOL_TCP

#define ICE_HASH_TABLE_BUCKET_COUNT  100
#define ICE_HASH_TABLE_BUCKET_LENGTH 2

#define ICE_CANDIDATE_ID_LEN 8

#define STATS_NOT_APPLICABLE_STR (PCHAR) "N/A"

#define ICE_STATE_MACHINE_NAME (PCHAR) "ICE"

typedef enum {
    ICE_CANDIDATE_STATE_NEW,
    ICE_CANDIDATE_STATE_VALID,
    ICE_CANDIDATE_STATE_INVALID,
} ICE_CANDIDATE_STATE;

typedef VOID (*IceInboundPacketFunc)(UINT64, PBYTE, UINT32);
typedef VOID (*IceConnectionStateChangedFunc)(UINT64, UINT64);
typedef VOID (*IceNewLocalCandidateFunc)(UINT64, PCHAR);

typedef struct __IceAgent IceAgent;
typedef struct __IceAgent* PIceAgent;

/**
 * Internal structure tracking ICE server parameters for diagnostics and metrics/stats
 */
typedef struct {
    CHAR url[MAX_ICE_CONFIG_URI_LEN + 1];   //!< STUN/TURN server URL
    CHAR protocol[MAX_PROTOCOL_LENGTH + 1]; //!< Valid values: UDP, TCP
    INT32 port;                             //!< Port number used by client
    UINT64 totalRequestsSent;               //!< Total amount of requests that have been sent to the server
    UINT64 totalResponsesReceived;          //!< Total number of responses received from the server
    UINT64 totalRoundTripTime;              //!< Sum of RTTs of all the requests for which response has been received
} RtcIceServerDiagnostics, *PRtcIceServerDiagnostics;

typedef struct {
    CHAR url[MAX_ICE_CONFIG_URI_LEN + 1];           //!< For local candidates this is the URL of the ICE server from which the candidate was obtained
    CHAR address[KVS_IP_ADDRESS_STRING_BUFFER_LEN]; //!< IPv4 or IPv6 address of the candidate
    CHAR protocol[MAX_PROTOCOL_LENGTH + 1];         //!< Valid values: UDP, TCP
    CHAR relayProtocol[MAX_PROTOCOL_LENGTH + 1];    //!< Protocol used by endpoint to communicate with TURN server.
                                                    //!< Valid values: UDP, TCP, TLS
    INT32 priority;                                 //!< Computed using the formula in https://tools.ietf.org/html/rfc5245#section-15.1
    INT32 port;                                     //!< Port number of the candidate
    CHAR candidateType[MAX_CANDIDATE_TYPE_LENGTH + 1]; //!< Type of local/remote ICE candidate
} RtcIceCandidateDiagnostics, *PRtcIceCandidateDiagnostics;

typedef struct {
    CHAR localCandidateId[MAX_CANDIDATE_ID_LENGTH + 1];  //!< Local candidate that is inspected in RTCIceCandidateStats
    CHAR remoteCandidateId[MAX_CANDIDATE_ID_LENGTH + 1]; //!< Remote candidate that is inspected in RTCIceCandidateStats
    ICE_CANDIDATE_PAIR_STATE state;                      //!< State of checklist for the local-remote candidate pair
    BOOL nominated; //!< Flag is TRUE if the agent is a controlling agent and FALSE otherwise. The agent role is based on the
                    //!< STUN_ATTRIBUTE_TYPE_USE_CANDIDATE flag
    NullableUint32 circuitBreakerTriggerCount; //!< Represents number of times circuit breaker is triggered during media transmission
                                               //!< It is undefined if the user agent does not use this
    UINT32 packetsDiscardedOnSend;             //!< Total number of packets discarded for candidate pair due to socket errors,
    UINT64 packetsSent;                        //!< Total number of packets sent on this candidate pair;
    UINT64 packetsReceived;                    //!< Total number of packets received on this candidate pair
    UINT64 bytesSent;                          //!< Total number of bytes (minus header and padding) sent on this candidate pair
    UINT64 bytesReceived;                      //!< Total number of bytes (minus header and padding) received on this candidate pair
    UINT64 lastPacketSentTimestamp;            //!< Represents the timestamp at which the last packet was sent on this particular
                                               //!< candidate pair, excluding STUN packets.
    UINT64 lastPacketReceivedTimestamp;        //!< Represents the timestamp at which the last packet was sent on this particular
                                               //!< candidate pair, excluding STUN packets.
    UINT64 firstRequestTimestamp;    //!< Represents the timestamp at which the first STUN request was sent on this particular candidate pair.
    UINT64 lastRequestTimestamp;     //!< Represents the timestamp at which the last STUN request was sent on this particular candidate pair.
                                     //!< The average interval between two consecutive connectivity checks sent can be calculated:
                                     //! (lastRequestTimestamp - firstRequestTimestamp) / requestsSent.
    UINT64 lastResponseTimestamp;    //!< Represents the timestamp at which the last STUN response was received on this particular candidate pair.
    DOUBLE totalRoundTripTime;       //!< The sum of all round trip time (seconds) since the beginning of the session, based
                                     //!< on STUN connectivity check responses (responsesReceived), including those that reply to requests
                                     //!< that are sent in order to verify consent. The average round trip time can be computed from
                                     //!< totalRoundTripTime by dividing it by responsesReceived.
    DOUBLE currentRoundTripTime;     //!< Latest round trip time (seconds)
    DOUBLE availableOutgoingBitrate; //!< TODO: Total available bit rate for all the outgoing RTP streams on this candidate pair. Calculated by
                                     //!< underlying congestion control
    DOUBLE availableIncomingBitrate; //!< TODO: Total available bit rate for all the outgoing RTP streams on this candidate pair. Calculated by
                                     //!< underlying congestion control
    UINT64 requestsReceived;         //!< Total number of connectivity check requests received (including retransmission)
    UINT64 requestsSent;             //!< The total number of connectivity check requests sent (without retransmissions).
    UINT64 responsesReceived;        //!< The total number of connectivity check responses received.
    UINT64 responsesSent;            //!< The total number of connectivity check responses sent.
    UINT64 bytesDiscardedOnSend;     //!< Total number of bytes for this candidate pair discarded due to socket errors
} RtcIceCandidatePairDiagnostics, *PRtcIceCandidatePairDiagnostics;

typedef struct {
    UINT64 customData;
    IceInboundPacketFunc inboundPacketFn;
    IceConnectionStateChangedFunc connectionStateChangedFn;
    IceNewLocalCandidateFunc newLocalCandidateFn;
    IceServerSetIpFunc setStunServerIpFn;
} IceAgentCallbacks, *PIceAgentCallbacks;

typedef struct {
    ICE_CANDIDATE_TYPE iceCandidateType;
    BOOL isRemote;
    KvsIpAddress ipAddress;
    PSocketConnection pSocketConnection;
    ICE_CANDIDATE_STATE state;
    UINT32 priority;
    UINT32 iceServerIndex;
    UINT32 foundation;
    /* If candidate is local and relay, then store the
     * pTurnConnection this candidate is associated to */
    struct __TurnConnection* pTurnConnection;

    /* store pointer to iceAgent to pass it to incomingDataHandler in incomingRelayedDataHandler
     * we pass pTurnConnectionTrack as customData to incomingRelayedDataHandler to avoid look up
     * pTurnConnection every time. */
    PIceAgent pIceAgent;

    /* If candidate is local. Indicate whether candidate
     * has been reported through IceNewLocalCandidateFunc */
    BOOL reported;
    CHAR id[ICE_CANDIDATE_ID_LEN + 1];
    KVS_SOCKET_PROTOCOL remoteProtocol;
    // Srflx only: transaction ID reused by every re-send of the STUN binding request
    BYTE srflxTransactionId[STUN_TRANSACTION_ID_LEN];
} IceCandidate, *PIceCandidate;

typedef struct {
    PIceCandidate local;
    PIceCandidate remote;
    BOOL nominated;
    BOOL firstStunRequest;
    UINT64 priority;
    ICE_CANDIDATE_PAIR_STATE state;
    PTransactionIdStore pTransactionIdStore;
    UINT64 lastDataSentTime;
    PHashTable requestSentTime;
    UINT64 roundTripTime;
    UINT64 responsesReceived;
    PRtcIceCandidatePairDiagnostics pRtcIceCandidatePairDiagnostics;
} IceCandidatePair, *PIceCandidatePair;

typedef struct {
    UINT64 localCandidateGatheringTime;
    UINT64 hostCandidateSetUpTime;
    UINT64 srflxCandidateSetUpTime;
    UINT64 relayCandidateSetUpTime;
    UINT64 iceServerParsingTime[MAX_ICE_SERVERS_COUNT];
    UINT64 iceCandidatePairNominationTime;
    UINT64 candidateGatheringTime;
    UINT64 iceAgentSetUpTime;
} IceAgentProfileDiagnostics, *PIceAgentProfileDiagnostics;

// No restart, or the last restart reached CONNECTED
#define ICE_AGENT_RESTART_STATE_NONE 0
// iceAgentRestart() is running
#define ICE_AGENT_RESTART_STATE_RUNNING 1
// iceAgentRestart() returned, and no session has reached CONNECTED since
#define ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED 2

// What called iceAgentRestart(). Starts at 1, so an agent that never restarted has no trigger.
typedef enum {
    // The application called restartIce()
    ICE_AGENT_RESTART_TRIGGER_RESTART_ICE = 1,
    // setRemoteDescription() received new remote ICE credentials
    ICE_AGENT_RESTART_TRIGGER_REMOTE_DESCRIPTION,
} ICE_AGENT_RESTART_TRIGGER;

struct __IceAgent {
    volatile ATOMIC_BOOL agentStartGathering;
    volatile ATOMIC_BOOL remoteCredentialReceived;
    volatile ATOMIC_BOOL candidateGatheringFinished;
    volatile ATOMIC_BOOL shutdown;
    // ICE_AGENT_RESTART_STATE_NONE, ICE_AGENT_RESTART_STATE_RUNNING or ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED
    volatile SIZE_T restartState;
    // When the running or awaiting-CONNECTED restart began, and what called it. Protected by lock.
    UINT64 restartStartTime;
    ICE_AGENT_RESTART_TRIGGER restartTrigger;
    volatile ATOMIC_BOOL processStun;
    volatile ATOMIC_BOOL addedRelayCandidate;
    volatile ATOMIC_BOOL stopGathering;
    // Sends running outside the agent lock (iceAgentSendPacket)
    volatile SIZE_T sendsInFlight;
    // Sockets of local candidates not selected, freed outside the agent lock (iceAgentFreeUnusedSockets)
    PSocketConnection unusedSockets[KVS_ICE_MAX_LOCAL_CANDIDATE_COUNT];
    UINT32 unusedSocketCount;
    // When the state timer detaches the sockets of local candidates not in use. INVALID_TIMESTAMP_VALUE if none due.
    UINT64 unusedSocketsDetachTime;

    CHAR localUsername[MAX_ICE_CONFIG_USER_NAME_LEN + 1];
    CHAR localPassword[MAX_ICE_CONFIG_CREDENTIAL_LEN + 1];
    CHAR remoteUsername[MAX_ICE_CONFIG_USER_NAME_LEN + 1];
    CHAR remotePassword[MAX_ICE_CONFIG_CREDENTIAL_LEN + 1];
    CHAR combinedUserName[(MAX_ICE_CONFIG_USER_NAME_LEN + 1) << 1]; //!< the combination of remote user name and local user name.

    PRtcIceServerDiagnostics pRtcIceServerDiagnostics[MAX_ICE_SERVERS_COUNT];
    PRtcIceCandidateDiagnostics pRtcSelectedLocalIceCandidateDiagnostics;
    PRtcIceCandidateDiagnostics pRtcSelectedRemoteIceCandidateDiagnostics;
    IceAgentProfileDiagnostics iceAgentProfileDiagnostics;

    PHashTable requestTimestampDiagnostics;

    PDoubleList localCandidates;
    PDoubleList remoteCandidates;
    // store PIceCandidatePair which will be immediately checked for connectivity when the timer is fired.
    PStackQueue triggeredCheckQueue;
    PDoubleList iceCandidatePairs;

    PConnectionListener pConnectionListener;
    BOOL isControlling;
    UINT64 tieBreaker;

    MUTEX lock;

    // timer tasks
    UINT32 iceAgentStateTimerTask;
    UINT32 keepAliveTimerTask;
    UINT32 consentTimerTask;
    UINT32 iceCandidateGatheringTimerTask;

    // Current ice agent state
    UINT64 iceAgentState;
    // The state machine
    PStateMachine pStateMachine;
    STATUS iceAgentStatus;
    UINT64 stateEndTime;
    UINT64 candidateGatheringEndTime;
    PIceCandidatePair pDataSendingIceCandidatePair;

    IceAgentCallbacks iceAgentCallbacks;

    IceServer iceServers[MAX_ICE_SERVERS_COUNT];
    UINT32 iceServersCount;

    KvsIpAddress localNetworkInterfaces[MAX_LOCAL_NETWORK_INTERFACE_COUNT];
    UINT32 localNetworkInterfaceCount;

    UINT32 foundationCounter;

    UINT32 relayCandidateCount;

    TIMER_QUEUE_HANDLE timerQueueHandle;
    UINT64 lastDataReceivedTime;
    // Last authenticated answer to a check on the pair in use, for consent freshness
    UINT64 lastConsentTime;
    BOOL detectedDisconnection;
    UINT64 disconnectionGracePeriodEndTime;

    ICE_TRANSPORT_POLICY iceTransportPolicy;
    KvsRtcConfiguration kvsRtcConfiguration;

    // Pre-allocated stun packets
    PStunPacket pBindingIndication;
    PStunPacket pBindingRequest;

    UINT64 candidateGatheringStartTime;
    UINT64 candidateGatheringProcessEndTime;
    UINT64 iceAgentStartTime;
};

//////////////////////////////////////////////
// internal functions
//////////////////////////////////////////////

/**
 * allocate the IceAgent struct and store username and password
 *
 * @param - PCHAR - IN - username
 * @param - PCHAR - IN - password
 * @param - PIceAgentCallbacks - IN - callback for inbound packets
 * @param - PRtcConfiguration - IN - RtcConfig
 * @param - PIceAgent* - OUT - the created IceAgent struct
 *
 * @return - STATUS - status of execution
 */
STATUS createIceAgent(PCHAR, PCHAR, PIceAgentCallbacks, PRtcConfiguration, TIMER_QUEUE_HANDLE, PConnectionListener, PIceAgent*);

/**
 * deallocate the PIceAgent object and all its resources.
 *
 * @return - STATUS - status of execution
 */
STATUS freeIceAgent(PIceAgent*);

/**
 * Add new ICE servers to an existing ICE agent and initialize relay candidates for TURN servers
 *
 * @param - PIceAgent - IN - IceAgent object
 * @param - PRtcIceServer - IN - Array of new ICE servers to add
 * @param - UINT32 - IN - Number of ICE servers in the array
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentAddIceServers(PIceAgent pIceAgent, PRtcIceServer pIceServers, UINT32 iceServersCount);

/**
 * if PIceCandidate doesnt exist already in remoteCandidates, create a copy and add to remoteCandidates
 *
 * @param - PIceAgent - IN - IceAgent object
 * @param - PIceCandidate - IN - new remote candidate to add
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentAddRemoteCandidate(PIceAgent, PCHAR);

/**
 * Initiates stun communication with remote candidates.
 *
 * @param - PIceAgent - IN - IceAgent object
 * @param - PCHAR - IN - remote username
 * @param - PCHAR - IN - remote password
 * @param - BOOL - IN - is controlling agent
 *
 * @return - STATUS - status of execution. STATUS_ICE_RESTART_ALREADY_RUNNING if iceAgentRestart() is running on another
 * thread. The remote credentials are then not applied.
 */
STATUS iceAgentStartAgent(PIceAgent, PCHAR, PCHAR, BOOL);

/**
 * Initiates candidate gathering
 *
 * @param - PIceAgent - IN - IceAgent object
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentStartGathering(PIceAgent);

/**
 * Serialize a candidate for Trickle ICE or exchange via SDP
 *
 * @param - PIceAgent - IN - IceAgent object
 * @param - PCHAR - OUT - Destination buffer
 * @param - UINT32 - OUT - Size of destination buffer
 *
 * @return - STATUS - status of execution
 */
STATUS iceCandidateSerialize(PIceCandidate, PCHAR, PUINT32);

/**
 * Send data through selected connection. PIceAgent has to be in ICE_AGENT_CONNECTION_STATE_CONNECTED state.
 *
 * @param - PIceAgent - IN - IceAgent object
 * @param - PBYTE - IN - buffer storing the data to be sent
 * @param - UINT32 - IN - length of data
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentSendPacket(PIceAgent, PBYTE, UINT32);
VOID iceAgentWaitForSendsInFlight(PIceAgent);
STATUS iceAgentFreeUnusedSockets(PIceAgent);

/**
 * gather local IP addresses and create a udp port. If port creation succeeded then create a new candidate
 * and store it in localCandidates. Ips that are already a local candidate will not be added again.
 *
 * @param - PIceAgent - IN - IceAgent object
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentInitHostCandidate(PIceAgent);

/**
 * Starting from given index, fillout PSdpMediaDescription->sdpAttributes with serialize local candidate strings.
 *
 * @param - PIceAgent - IN - IceAgent object
 * @param - PSdpMediaDescription - IN - PSdpMediaDescription object whose sdpAttributes will be filled with local candidate strings
 * @param - UINT32 - IN - buffer length of pSdpMediaDescription->sdpAttributes[index].attributeValue
 * @param - PUINT32 - IN - starting index in sdpAttributes
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentPopulateSdpMediaDescriptionCandidates(PIceAgent, PSdpMediaDescription, UINT32, PUINT32);

/**
 * Start shutdown sequence for IceAgent. Once the function returns the sockets are marked closed, but the
 * connection listener thread keeps delivering packets (the one in progress and any already queued on a
 * socket) until iceAgentStopConnectionListener() returns. Call iceAgentStopConnectionListener() before
 * freeing anything the receive path uses. User should stop calling iceAgentSendPacket after iceAgentShutdown returns.
 * iceAgentShutdown is idempotent.
 *
 * @param - PIceAgent - IN - IceAgent object
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentShutdown(PIceAgent);

/**
 * Stop the connection listener thread and wait for it to exit, then free the listener. When this returns,
 * no inbound packet callback is running. Clears the TURN connections' pointers to the listener first,
 * including the one kept for the old data sending pair during an ICE restart.
 * Idempotent. Must not be called from the connection listener thread.
 *
 * @param - PIceAgent - IN - IceAgent object
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentStopConnectionListener(PIceAgent);

/**
 * Restart IceAgent. IceAgent is reset back to the same state when it was first created. Once iceAgentRestart() return,
 * call iceAgentStartGathering() to start gathering and call iceAgentStartAgent() to give iceAgent the new remote uFrag
 * and uPwd. While Ice is restarting, iceAgentSendPacket can still be called to send data if a connected pair exists.
 *
 * @param - PIceAgent - IN - IceAgent object
 * @param - PCHAR - IN - new local uFrag
 * @param - PCHAR - IN - new local uPwd
 * @param - ICE_AGENT_RESTART_TRIGGER - IN - what called it, for the logs
 *
 * @return - STATUS - status of execution. STATUS_ICE_RESTART_ALREADY_RUNNING, with nothing changed, if another
 * thread is in iceAgentRestart().
 */
STATUS iceAgentRestart(PIceAgent, PCHAR, PCHAR, ICE_AGENT_RESTART_TRIGGER);

/**
 * @param - ICE_AGENT_RESTART_TRIGGER - IN - what called iceAgentRestart()
 *
 * @return - PCHAR - a name for the logs
 */
PCHAR iceAgentRestartTriggerToString(ICE_AGENT_RESTART_TRIGGER);

/**
 * @param - PIceAgent - IN - IceAgent object
 *
 * @return - UINT64 - how long ago the last ICE restart began, in milliseconds. 0 if the agent never restarted.
 */
UINT64 iceAgentGetRestartAgeMs(PIceAgent);

STATUS iceAgentReportNewLocalCandidate(PIceAgent, PIceCandidate);
STATUS iceAgentValidateKvsRtcConfig(PKvsRtcConfiguration);

// Incoming data handling functions
STATUS incomingDataHandler(UINT64, PSocketConnection, PBYTE, UINT32, PKvsIpAddress, PKvsIpAddress);
STATUS incomingRelayedDataHandler(UINT64, PSocketConnection, PBYTE, UINT32, PKvsIpAddress, PKvsIpAddress);
STATUS handleStunPacket(PIceAgent, PBYTE, UINT32, PSocketConnection, PKvsIpAddress, PKvsIpAddress, PSocketConnection*);

/**
 * Authenticates and deserializes a Binding request, with the checks of RFC 8489 section 9.1.3 in their order: MESSAGE-INTEGRITY
 * and USERNAME present, USERNAME valid, MESSAGE-INTEGRITY verified. A valid USERNAME's value before the colon is the local
 * ufrag (RFC 8445 section 7.3); the part after it is not compared, as a check can arrive before the remote description.
 *
 * @param - PBYTE - IN - Binding request
 * @param - UINT32 - IN - its size
 * @param - PCHAR - IN - local ufrag
 * @param - PCHAR - IN - local password
 * @param - PStunPacket* - OUT - the deserialized request
 *
 * @return - STATUS - STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND, STATUS_STUN_USERNAME_NOT_FOUND, STATUS_STUN_USERNAME_MISMATCH or
 *  STATUS_STUN_MESSAGE_INTEGRITY_MISMATCH for an unauthenticated request, another failure for a malformed one
 */
STATUS iceAgentDeserializeBindingRequest(PBYTE, UINT32, PCHAR, PCHAR, PStunPacket*);

/**
 * The error code RFC 8489 section 9.1.3 answers a Binding request with when iceAgentDeserializeBindingRequest() failed:
 * 400 without MESSAGE-INTEGRITY or USERNAME, 401 for another USERNAME or a wrong MESSAGE-INTEGRITY
 *
 * @param - STATUS - IN - what iceAgentDeserializeBindingRequest() returned
 *
 * @return - UINT16 - STUN error code, 0 when the request gets no response
 */
UINT16 iceAgentGetBindingErrorCode(STATUS);

/**
 * Creates the error response to an unauthenticated Binding request: ERROR-CODE, and no MESSAGE-INTEGRITY or USERNAME
 * (RFC 8489 section 9.1.3)
 *
 * @param - PBYTE - IN - the request's transaction ID
 * @param - UINT16 - IN - STUN error code, 400 or 401
 * @param - PStunPacket* - OUT - the error response
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentCreateBindingErrorResponse(PBYTE, UINT16, PStunPacket*);

/**
 * Sends the error response to an unauthenticated Binding request, from the local candidate it reached
 *
 * @param - PIceAgent - IN - IceAgent object
 * @param - PBYTE - IN - the request's transaction ID
 * @param - UINT16 - IN - STUN error code, 400 or 401
 * @param - PSocketConnection - IN - socket the request came in on
 * @param - PKvsIpAddress - IN - where the request came from
 *
 * @return - STATUS - status of execution
 */
STATUS iceAgentSendBindingErrorResponse(PIceAgent, PBYTE, UINT16, PSocketConnection, PKvsIpAddress);

// IceCandidate functions
STATUS updateCandidateAddress(PIceCandidate, PKvsIpAddress);
STATUS findCandidateWithIp(PKvsIpAddress, PDoubleList, PIceCandidate*);
STATUS findCandidateWithSocketConnection(PSocketConnection, PDoubleList, PIceCandidate*);

// IceCandidatePair functions
STATUS createIceCandidatePairs(PIceAgent, PIceCandidate, BOOL);
STATUS freeIceCandidatePair(PIceCandidatePair*);
STATUS insertIceCandidatePair(PDoubleList, PIceCandidatePair);
STATUS findIceCandidatePairWithLocalSocketConnectionAndRemoteAddr(PIceAgent, PSocketConnection, PKvsIpAddress, BOOL, PIceCandidatePair*);
STATUS pruneUnconnectedIceCandidatePair(PIceAgent);
STATUS iceCandidatePairCheckConnection(PStunPacket, PIceAgent, PIceCandidatePair);

STATUS iceAgentSendSrflxCandidateRequest(PIceAgent);
STATUS iceAgentCheckCandidatePairConnection(PIceAgent);
STATUS iceAgentSendCandidateNomination(PIceAgent);
STATUS iceAgentSendStunPacket(PStunPacket, PBYTE, UINT32, PIceAgent, PIceCandidate, PKvsIpAddress);

STATUS iceAgentInitHostCandidate(PIceAgent);
STATUS iceAgentInitSrflxCandidate(PIceAgent);
STATUS iceAgentInitRelayCandidates(PIceAgent);
STATUS iceAgentInitRelayCandidate(PIceAgent, UINT32, KVS_SOCKET_PROTOCOL, KVS_IP_FAMILY_TYPE);

STATUS iceAgentCheckConnectionStateSetup(PIceAgent);
STATUS iceAgentConnectedStateSetup(PIceAgent);
STATUS iceAgentNominatingStateSetup(PIceAgent);
STATUS iceAgentReadyStateSetup(PIceAgent);

// timer callbacks. timer callbacks are interlocked by time queue lock.
STATUS iceAgentStateTransitionTimerCallback(UINT32, UINT64, UINT64);
STATUS iceAgentSendKeepAliveTimerCallback(UINT32, UINT64, UINT64);
STATUS iceAgentConsentTimerCallback(UINT32, UINT64, UINT64);
STATUS iceAgentGatherCandidateTimerCallback(UINT32, UINT64, UINT64);

// Default time callback for the state machine
UINT64 iceAgentGetCurrentTime(UINT64);

STATUS iceAgentNominateCandidatePair(PIceAgent);
STATUS iceAgentInvalidateCandidatePair(PIceAgent);
STATUS iceAgentCheckPeerReflexiveCandidate(PIceAgent, PKvsIpAddress, UINT32, BOOL, PSocketConnection);
STATUS iceAgentFatalError(PIceAgent, STATUS);
STATUS iceAgentGetStatus(PIceAgent, STATUS*);
VOID iceAgentLogNewCandidate(PIceCandidate);

UINT32 computeCandidatePriority(PIceCandidate);
UINT64 computeCandidatePairPriority(PIceCandidatePair, BOOL);
PCHAR iceAgentGetCandidateTypeStr(ICE_CANDIDATE_TYPE);
STATUS updateSelectedLocalRemoteCandidateStats(PIceAgent);

STATUS getIceAgentStats(PIceAgent, PKvsIceAgentMetrics);

#ifdef __cplusplus
}
#endif
#endif /* __KINESIS_VIDEO_WEBRTC_CLIENT_ICE_AGENT__ */
