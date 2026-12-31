/**
 * Ice Agent APIs
 */
#define LOG_CLASS "IceAgent"
#include "../Include_i.h"

// https://developer.mozilla.org/en-US/docs/Web/API/RTCIceCandidate/candidate
// https://tools.ietf.org/html/rfc5245#section-15.1
typedef enum {
    SDP_ICE_CANDIDATE_PARSER_STATE_FOUNDATION = 0,
    SDP_ICE_CANDIDATE_PARSER_STATE_COMPONENT,
    SDP_ICE_CANDIDATE_PARSER_STATE_PROTOCOL,
    SDP_ICE_CANDIDATE_PARSER_STATE_PRIORITY,
    SDP_ICE_CANDIDATE_PARSER_STATE_IP,
    SDP_ICE_CANDIDATE_PARSER_STATE_PORT,
    SDP_ICE_CANDIDATE_PARSER_STATE_TYPE_ID,
    SDP_ICE_CANDIDATE_PARSER_STATE_TYPE_VAL,
    SDP_ICE_CANDIDATE_PARSER_STATE_OTHERS
} SDP_ICE_CANDIDATE_PARSER_STATE;

extern StateMachineState ICE_AGENT_STATE_MACHINE_STATES[];
extern UINT32 ICE_AGENT_STATE_MACHINE_STATE_COUNT;

#define MARK_STUNS_SRFLX_CANDIDATE_INVALID(logFn, candidate, ...)                                                                                    \
    do {                                                                                                                                             \
        logFn(__VA_ARGS__);                                                                                                                          \
        (candidate)->state = ICE_CANDIDATE_STATE_INVALID;                                                                                            \
    } while (0)

STATUS createIceAgent(PCHAR username, PCHAR password, PIceAgentCallbacks pIceAgentCallbacks, PRtcConfiguration pRtcConfiguration,
                      TIMER_QUEUE_HANDLE timerQueueHandle, PConnectionListener pConnectionListener, PIceAgent* ppIceAgent)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PIceAgent pIceAgent = NULL;
    UINT32 i;
    UINT64 startTimeInMacro = 0;
    BOOL doStatCalcs = TRUE;

    CHK(ppIceAgent != NULL && username != NULL && password != NULL && pConnectionListener != NULL, STATUS_NULL_ARG);
    CHK(STRNLEN(username, MAX_ICE_CONFIG_USER_NAME_LEN + 1) <= MAX_ICE_CONFIG_USER_NAME_LEN &&
            STRNLEN(password, MAX_ICE_CONFIG_CREDENTIAL_LEN + 1) <= MAX_ICE_CONFIG_CREDENTIAL_LEN,
        STATUS_INVALID_ARG);

    // allocate the entire struct
    CHK(NULL != (pIceAgent = (PIceAgent) MEMCALLOC(1, SIZEOF(IceAgent))), STATUS_NOT_ENOUGH_MEMORY);
    STRNCPY(pIceAgent->localUsername, username, MAX_ICE_CONFIG_USER_NAME_LEN);
    STRNCPY(pIceAgent->localPassword, password, MAX_ICE_CONFIG_CREDENTIAL_LEN);
    ATOMIC_STORE_BOOL(&pIceAgent->remoteCredentialReceived, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->agentStartGathering, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->stopGathering, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->candidateGatheringFinished, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->shutdown, FALSE);
    ATOMIC_STORE(&pIceAgent->restartState, ICE_AGENT_RESTART_STATE_NONE);
    pIceAgent->restartStartTime = INVALID_TIMESTAMP_VALUE;
    ATOMIC_STORE_BOOL(&pIceAgent->processStun, TRUE);
    ATOMIC_STORE_BOOL(&pIceAgent->addedRelayCandidate, FALSE);
    pIceAgent->isControlling = FALSE;
    pIceAgent->tieBreaker = (UINT64) RAND();
    pIceAgent->iceTransportPolicy = pRtcConfiguration->iceTransportPolicy;
    pIceAgent->kvsRtcConfiguration = pRtcConfiguration->kvsRtcConfiguration;
    CHK_STATUS(iceAgentValidateKvsRtcConfig(&pIceAgent->kvsRtcConfiguration));

    if (pIceAgentCallbacks != NULL) {
        pIceAgent->iceAgentCallbacks = *pIceAgentCallbacks;
    }
    pIceAgent->stateEndTime = 0;
    pIceAgent->unusedSocketsDetachTime = INVALID_TIMESTAMP_VALUE;
    pIceAgent->foundationCounter = 0;
    pIceAgent->localNetworkInterfaceCount = ARRAY_SIZE(pIceAgent->localNetworkInterfaces);
    pIceAgent->candidateGatheringEndTime = INVALID_TIMESTAMP_VALUE;

    pIceAgent->lock = MUTEX_CREATE(TRUE);

    // Create the state machine
    CHK_STATUS(createStateMachineWithName(ICE_AGENT_STATE_MACHINE_STATES, ICE_AGENT_STATE_MACHINE_STATE_COUNT, (UINT64) pIceAgent,
                                          iceAgentGetCurrentTime, (UINT64) pIceAgent, ICE_STATE_MACHINE_NAME, &pIceAgent->pStateMachine));
    pIceAgent->iceAgentStatus = STATUS_SUCCESS;
    pIceAgent->iceAgentStateTimerTask = MAX_UINT32;
    pIceAgent->keepAliveTimerTask = MAX_UINT32;
    pIceAgent->consentTimerTask = MAX_UINT32;
    pIceAgent->iceCandidateGatheringTimerTask = MAX_UINT32;
    pIceAgent->timerQueueHandle = timerQueueHandle;
    pIceAgent->lastDataReceivedTime = INVALID_TIMESTAMP_VALUE;
    pIceAgent->detectedDisconnection = FALSE;
    pIceAgent->disconnectionGracePeriodEndTime = INVALID_TIMESTAMP_VALUE;
    pIceAgent->pConnectionListener = pConnectionListener;
    pIceAgent->pDataSendingIceCandidatePair = NULL;
    pIceAgent->iceAgentState = ICE_AGENT_STATE_NEW;

    pIceAgent->relayCandidateCount = 0;

// Ice agent stats calculations are on by default.
// Runtime control for turning stats calculations on/off can be activated with this compiler flag.
#ifdef ENABLE_STATS_CALCULATION_CONTROL
    doStatCalcs = pIceAgent->kvsRtcConfiguration.enableIceStats;
#endif

    CHK_STATUS(doubleListCreate(&pIceAgent->localCandidates));
    CHK_STATUS(doubleListCreate(&pIceAgent->remoteCandidates));
    CHK_STATUS(doubleListCreate(&pIceAgent->iceCandidatePairs));
    CHK_STATUS(stackQueueCreate(&pIceAgent->triggeredCheckQueue));

    // Pre-allocate stun packets

    // no other attributes needed: https://tools.ietf.org/html/rfc8445#section-11
    CHK_STATUS(createStunPacket(STUN_PACKET_TYPE_BINDING_INDICATION, NULL, &pIceAgent->pBindingIndication));
    CHK_STATUS(hashTableCreateWithParams(ICE_HASH_TABLE_BUCKET_COUNT, ICE_HASH_TABLE_BUCKET_LENGTH, &pIceAgent->requestTimestampDiagnostics));

    pIceAgent->iceServersCount = 0;
    for (i = 0; i < MAX_ICE_SERVERS_COUNT; i++) {
        if (pRtcConfiguration->iceServers[i].urls[0] != '\0') {
            if (STRSTR(pRtcConfiguration->iceServers[i].urls, "stun")) {
                pIceAgent->iceServers[pIceAgent->iceServersCount].setIpFn = pIceAgent->iceAgentCallbacks.setStunServerIpFn;
            } else {
                pIceAgent->iceServers[pIceAgent->iceServersCount].setIpFn = NULL;
            }
            PROFILE_CALL_WITH_T_OBJ(
                retStatus = parseIceServer(&pIceAgent->iceServers[pIceAgent->iceServersCount], (PCHAR) pRtcConfiguration->iceServers[i].urls,
                                           (PCHAR) pRtcConfiguration->iceServers[i].username, (PCHAR) pRtcConfiguration->iceServers[i].credential),
                pIceAgent->iceAgentProfileDiagnostics.iceServerParsingTime[i], "ICE server parsing");
            if (STATUS_SUCCEEDED(retStatus)) {
                if (doStatCalcs) {
                    CHK(NULL != (pIceAgent->pRtcIceServerDiagnostics[i] = (PRtcIceServerDiagnostics) MEMCALLOC(1, SIZEOF(RtcIceServerDiagnostics))),
                        STATUS_NOT_ENOUGH_MEMORY);
                    pIceAgent->pRtcIceServerDiagnostics[i]->port = (INT32) getInt16(pIceAgent->iceServers[i].ipAddresses.ipv4Address.port);
                    switch (pIceAgent->iceServers[pIceAgent->iceServersCount].scheme) {
                        case ICE_SERVER_SCHEME_STUN:
                            STRCPY(pIceAgent->pRtcIceServerDiagnostics[i]->protocol, ICE_TRANSPORT_TYPE_UDP);
                            break;
                        case ICE_SERVER_SCHEME_STUNS:
                            STRCPY(pIceAgent->pRtcIceServerDiagnostics[i]->protocol, ICE_TRANSPORT_TYPE_UDP);
                            break;
                        case ICE_SERVER_SCHEME_TURN:
                        case ICE_SERVER_SCHEME_TURNS:
                            switch (pIceAgent->iceServers[pIceAgent->iceServersCount].transport) {
                                case KVS_SOCKET_PROTOCOL_UDP:
                                    STRCPY(pIceAgent->pRtcIceServerDiagnostics[i]->protocol, ICE_TRANSPORT_TYPE_UDP);
                                    break;
                                case KVS_SOCKET_PROTOCOL_TCP:
                                    STRCPY(pIceAgent->pRtcIceServerDiagnostics[i]->protocol, ICE_TRANSPORT_TYPE_TCP);
                                    break;
                                default:
                                    MEMSET(pIceAgent->pRtcIceServerDiagnostics[i]->protocol, 0,
                                           SIZEOF(pIceAgent->pRtcIceServerDiagnostics[i]->protocol));
                                    break;
                            }
                            break;
                        default:
                            MEMSET(pIceAgent->pRtcIceServerDiagnostics[i]->protocol, 0, SIZEOF(pIceAgent->pRtcIceServerDiagnostics[i]->protocol));
                            break;
                    }
                    STRCPY(pIceAgent->pRtcIceServerDiagnostics[i]->url, pRtcConfiguration->iceServers[i].urls);
                }
                pIceAgent->iceServersCount++;
            } else {
                /* Skip this server. The others, and host candidates, still work. */
                DLOGW("Failed to parse ICE server: %s, error: 0x%08x", pRtcConfiguration->iceServers[i].urls, retStatus);
                retStatus = STATUS_SUCCESS;
            }
        }
    }

    if (doStatCalcs) {
        CHK(NULL !=
                (pIceAgent->pRtcSelectedRemoteIceCandidateDiagnostics =
                     (PRtcIceCandidateDiagnostics) MEMCALLOC(1, SIZEOF(RtcIceCandidateDiagnostics))),
            STATUS_NOT_ENOUGH_MEMORY);
        CHK(NULL !=
                (pIceAgent->pRtcSelectedLocalIceCandidateDiagnostics =
                     (PRtcIceCandidateDiagnostics) MEMCALLOC(1, SIZEOF(RtcIceCandidateDiagnostics))),
            STATUS_NOT_ENOUGH_MEMORY);
    }
CleanUp:

    if (STATUS_FAILED(retStatus) && pIceAgent != NULL) {
        freeIceAgent(&pIceAgent);
        pIceAgent = NULL;
    }

    if (ppIceAgent != NULL) {
        *ppIceAgent = pIceAgent;
    }

    LEAVES();
    return retStatus;
}

/**
 * Not thread-safe. Must not be called from the connection listener thread (for example from
 * a frame, RTCP or connection state callback), since it joins that thread.
 */
STATUS iceAgentStopConnectionListener(PIceAgent pIceAgent)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    PIceCandidate pIceCandidate = NULL;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    // Idempotent: nothing to do once the listener is gone
    CHK(pIceAgent->pConnectionListener != NULL, retStatus);

    // TURN connections keep their own pointer to the listener. Clear it so that
    // freeTurnConnection() does not use the listener after it is freed below.
    if (pIceAgent->localCandidates != NULL) {
        CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
        while (pCurNode != NULL) {
            pIceCandidate = (PIceCandidate) pCurNode->data;
            pCurNode = pCurNode->pNext;
            if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED && pIceCandidate->pTurnConnection != NULL) {
                pIceCandidate->pTurnConnection->pConnectionListener = NULL;
            }
        }
    }

    // During an ICE restart the old data sending pair is no longer in localCandidates. freeIceAgent() frees its
    // TURN connection later, so clear that pointer too.
    if (pIceAgent->pDataSendingIceCandidatePair != NULL && IS_CANN_PAIR_SENDING_FROM_RELAYED(pIceAgent->pDataSendingIceCandidatePair) &&
        pIceAgent->pDataSendingIceCandidatePair->local->pTurnConnection != NULL) {
        pIceAgent->pDataSendingIceCandidatePair->local->pTurnConnection->pConnectionListener = NULL;
    }

    // Stops and joins the receive thread. Once this returns, no received packet
    // (RTP, RTCP, DTLS, SCTP or STUN) is being delivered, and none will be.
    CHK_STATUS(freeConnectionListener(&pIceAgent->pConnectionListener));

CleanUp:

    LEAVES();
    return retStatus;
}

/**
 * Not thread-safe
 * @param ppIceAgent
 * @return
 */
STATUS freeIceAgent(PIceAgent* ppIceAgent)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PIceAgent pIceAgent = NULL;
    PDoubleListNode pCurNode = NULL;
    UINT64 data;
    UINT32 i;
    PIceCandidatePair pIceCandidatePair = NULL;
    PIceCandidate pIceCandidate = NULL;

    CHK(ppIceAgent != NULL, STATUS_NULL_ARG);
    // freeIceAgent is idempotent
    CHK(*ppIceAgent != NULL, retStatus);

    pIceAgent = *ppIceAgent;

    // Join the listener thread first so it is no longer accessing any sockets.
    // freePeerConnection() has normally done this already, in which case this is a no-op.
    CHK_LOG_ERR(iceAgentStopConnectionListener(pIceAgent));

    // Sockets detached after nomination that the state timer did not get to free
    for (i = 0; i < pIceAgent->unusedSocketCount; i++) {
        CHK_LOG_ERR(freeSocketConnection(&pIceAgent->unusedSockets[i]));
    }
    pIceAgent->unusedSocketCount = 0;

    if (pIceAgent->localCandidates != NULL) {
        CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
        while (pCurNode != NULL) {
            pIceCandidate = (PIceCandidate) pCurNode->data;
            pCurNode = pCurNode->pNext;

            if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
                CHK_LOG_ERR(freeTurnConnection(&pIceCandidate->pTurnConnection));
            }
        }
    }

    if (pIceAgent->iceCandidatePairs != NULL) {
        CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
        while (pCurNode != NULL) {
            CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
            pCurNode = pCurNode->pNext;
            pIceCandidatePair = (PIceCandidatePair) data;

            CHK_LOG_ERR(freeIceCandidatePair(&pIceCandidatePair));
        }

        CHK_LOG_ERR(doubleListClear(pIceAgent->iceCandidatePairs, FALSE));
        CHK_LOG_ERR(doubleListFree(pIceAgent->iceCandidatePairs));
    }

    if (pIceAgent->localCandidates != NULL) {
        CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
        while (pCurNode != NULL) {
            CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
            pCurNode = pCurNode->pNext;
            pIceCandidate = (PIceCandidate) data;

            /* turn sockets are freed by freeTurnConnection */
            if (pIceCandidate->iceCandidateType != ICE_CANDIDATE_TYPE_RELAYED) {
                CHK_LOG_ERR(freeSocketConnection(&pIceCandidate->pSocketConnection));
            }
        }
        // free all stored candidates
        CHK_LOG_ERR(doubleListClear(pIceAgent->localCandidates, TRUE));
        CHK_LOG_ERR(doubleListFree(pIceAgent->localCandidates));
    }

    /* During a restart, pDataSendingIceCandidatePair is the pair from before the restart, which is in no candidate list */
    if (ATOMIC_LOAD(&pIceAgent->restartState) != ICE_AGENT_RESTART_STATE_NONE && pIceAgent->pDataSendingIceCandidatePair != NULL) {
        if (IS_CANN_PAIR_SENDING_FROM_RELAYED(pIceAgent->pDataSendingIceCandidatePair)) {
            CHK_LOG_ERR(freeTurnConnection(&pIceAgent->pDataSendingIceCandidatePair->local->pTurnConnection));
        } else {
            CHK_LOG_ERR(freeSocketConnection(&pIceAgent->pDataSendingIceCandidatePair->local->pSocketConnection));
        }

        MEMFREE(pIceAgent->pDataSendingIceCandidatePair->local);
        CHK_LOG_ERR(freeIceCandidatePair(&pIceAgent->pDataSendingIceCandidatePair));

        pIceAgent->pDataSendingIceCandidatePair = NULL;
    }

    if (pIceAgent->remoteCandidates != NULL) {
        // remote candidates dont have socketConnection
        CHK_LOG_ERR(doubleListClear(pIceAgent->remoteCandidates, TRUE));
        CHK_LOG_ERR(doubleListFree(pIceAgent->remoteCandidates));
    }

    if (pIceAgent->triggeredCheckQueue != NULL) {
        CHK_LOG_ERR(stackQueueFree(pIceAgent->triggeredCheckQueue));
    }

    if (IS_VALID_MUTEX_VALUE(pIceAgent->lock)) {
        MUTEX_FREE(pIceAgent->lock);
    }

    freeStateMachine(pIceAgent->pStateMachine);

    if (pIceAgent->pBindingIndication != NULL) {
        freeStunPacket(&pIceAgent->pBindingIndication);
    }

    if (pIceAgent->pBindingRequest != NULL) {
        freeStunPacket(&pIceAgent->pBindingRequest);
    }

    CHK_LOG_ERR(hashTableFree(pIceAgent->requestTimestampDiagnostics));
    SAFE_MEMFREE(pIceAgent->pRtcSelectedLocalIceCandidateDiagnostics);
    SAFE_MEMFREE(pIceAgent->pRtcSelectedRemoteIceCandidateDiagnostics);
    for (i = 0; i < MAX_ICE_SERVERS_COUNT; i++) {
        SAFE_MEMFREE(pIceAgent->pRtcIceServerDiagnostics[i]);
    }
    MEMFREE(pIceAgent);

    *ppIceAgent = NULL;

CleanUp:

    LEAVES();
    return retStatus;
}

STATUS iceAgentAddIceServers(PIceAgent pIceAgent, PRtcIceServer pIceServers, UINT32 iceServersCount)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 i, j, originalCount;
    UINT32 newIndex, newTurnCount = 0;
    BOOL locked = FALSE;
    BOOL isDuplicate;
    BOOL isIPv6TurnDisabled, isIPv4TurnDisabled;

    CHK(pIceAgent != NULL && pIceServers != NULL, STATUS_NULL_ARG);
    CHK(iceServersCount > 0, STATUS_INVALID_ARG);
    CHK(!ATOMIC_LOAD_BOOL(&pIceAgent->shutdown), STATUS_INVALID_OPERATION);
    CHK_ERR(!pIceAgent->kvsRtcConfiguration.iceServersFinal, STATUS_ICE_SERVERS_FINAL,
            "Cannot add ICE servers: iceServersFinal was set when the peer connection was created");

    DLOGI("Adding %u new ICE servers to existing agent", iceServersCount);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    /* Read iceAgentState under the lock — state-machine executors
     * (e.g. executeCheckConnectionIceAgentState) mutate it from the
     * timer thread under the same lock. */
    CHK(pIceAgent->iceAgentState != ICE_AGENT_STATE_FAILED, STATUS_INVALID_OPERATION);

    originalCount = pIceAgent->iceServersCount;

    // Check if we have space for new ICE servers
    CHK_ERR(originalCount + iceServersCount <= MAX_ICE_SERVERS_COUNT, STATUS_INVALID_ARG,
            "Cannot add %u ICE servers, would exceed maximum of %u (current: %u)", iceServersCount, MAX_ICE_SERVERS_COUNT, originalCount);

    // Add new ICE servers to the agent
    for (i = 0; i < iceServersCount; i++) {
        if (pIceServers[i].urls[0] != '\0') {
            newIndex = pIceAgent->iceServersCount;

            // Check for duplicates (optional optimization)
            isDuplicate = FALSE;
            for (j = 0; j < originalCount; j++) {
                if (STRNCMP(pIceAgent->iceServers[j].url, pIceServers[i].urls, MAX_ICE_CONFIG_URI_LEN) == 0) {
                    isDuplicate = TRUE;
                    DLOGD("Skipping duplicate ICE server: %s", pIceServers[i].urls);
                    break;
                }
            }

            if (!isDuplicate) {
                // Set up callback for STUN servers
                if (STRSTR(pIceServers[i].urls, "stun")) {
                    pIceAgent->iceServers[newIndex].setIpFn = pIceAgent->iceAgentCallbacks.setStunServerIpFn;
                } else {
                    pIceAgent->iceServers[newIndex].setIpFn = NULL;
                }

                // Parse and add the new ICE server
                retStatus = parseIceServer(&pIceAgent->iceServers[newIndex], (PCHAR) pIceServers[i].urls, (PCHAR) pIceServers[i].username,
                                           (PCHAR) pIceServers[i].credential);
                if (STATUS_SUCCEEDED(retStatus)) {
                    pIceAgent->iceServersCount++;
                    DLOGI("Successfully added ICE server: %s (index: %u)", pIceServers[i].urls, newIndex);
                } else {
                    DLOGW("Failed to parse ICE server: %s, error: 0x%08x", pIceServers[i].urls, retStatus);
                    // Continue with other servers
                    retStatus = STATUS_SUCCESS;
                }
            }
        }
    }

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    // Initialize relay candidates for any new TURN servers
    // This happens outside the lock to avoid deadlocks with candidate gathering
    isIPv6TurnDisabled = isEnvVarEnabled(DISABLE_IPV6_TURN_ENV_VAR);
    isIPv4TurnDisabled = isEnvVarEnabled(DISABLE_IPV4_TURN_ENV_VAR);
    for (i = originalCount; i < pIceAgent->iceServersCount; i++) {
        if (pIceAgent->iceServers[i].isTurn) {
            newTurnCount++;
            DLOGI("Initializing relay candidates for new TURN server: %s", pIceAgent->iceServers[i].url);

            if (!isIPv6TurnDisabled && pIceAgent->iceServers[i].ipAddresses.ipv6Address.family != KVS_IP_FAMILY_TYPE_NOT_SET) {
                if (pIceAgent->iceServers[i].transport == KVS_SOCKET_PROTOCOL_UDP || pIceAgent->iceServers[i].transport == KVS_SOCKET_PROTOCOL_NONE) {
                    if (iceAgentInitRelayCandidate(pIceAgent, i, KVS_SOCKET_PROTOCOL_UDP, KVS_IP_FAMILY_TYPE_IPV6) != STATUS_SUCCESS) {
                        DLOGW("Failed to initialize IPv6 UDP relay candidate for server %u", i);
                    }
                }

                if (pIceAgent->iceServers[i].transport == KVS_SOCKET_PROTOCOL_TCP || pIceAgent->iceServers[i].transport == KVS_SOCKET_PROTOCOL_NONE) {
                    if (iceAgentInitRelayCandidate(pIceAgent, i, KVS_SOCKET_PROTOCOL_TCP, KVS_IP_FAMILY_TYPE_IPV6) != STATUS_SUCCESS) {
                        DLOGW("Failed to initialize IPv6 TCP relay candidate for server %u", i);
                    }
                }
            }

            if (!isIPv4TurnDisabled && pIceAgent->iceServers[i].ipAddresses.ipv4Address.family != KVS_IP_FAMILY_TYPE_NOT_SET) {
                if (pIceAgent->iceServers[i].transport == KVS_SOCKET_PROTOCOL_UDP || pIceAgent->iceServers[i].transport == KVS_SOCKET_PROTOCOL_NONE) {
                    if (iceAgentInitRelayCandidate(pIceAgent, i, KVS_SOCKET_PROTOCOL_UDP, KVS_IP_FAMILY_TYPE_IPV4) != STATUS_SUCCESS) {
                        DLOGW("Failed to initialize IPv4 UDP relay candidate for server %u", i);
                    }
                }

                if (pIceAgent->iceServers[i].transport == KVS_SOCKET_PROTOCOL_TCP || pIceAgent->iceServers[i].transport == KVS_SOCKET_PROTOCOL_NONE) {
                    if (iceAgentInitRelayCandidate(pIceAgent, i, KVS_SOCKET_PROTOCOL_TCP, KVS_IP_FAMILY_TYPE_IPV4) != STATUS_SUCCESS) {
                        DLOGW("Failed to initialize IPv4 TCP relay candidate for server %u", i);
                    }
                }
            }
        }
    }

    DLOGI("Dynamic ICE server update completed: added %u servers (%u TURN)", pIceAgent->iceServersCount - originalCount, newTurnCount);

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    CHK_LOG_ERR(retStatus);
    LEAVES();
    return retStatus;
}

STATUS iceAgentValidateKvsRtcConfig(PKvsRtcConfiguration pKvsRtcConfiguration)
{
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pKvsRtcConfiguration != NULL, STATUS_NULL_ARG);

    if (pKvsRtcConfiguration->iceLocalCandidateGatheringTimeout == 0) {
        pKvsRtcConfiguration->iceLocalCandidateGatheringTimeout = KVS_ICE_GATHER_REFLEXIVE_AND_RELAYED_CANDIDATE_TIMEOUT;
    }

    if (pKvsRtcConfiguration->iceConnectionCheckTimeout == 0) {
        pKvsRtcConfiguration->iceConnectionCheckTimeout = KVS_ICE_CONNECTIVITY_CHECK_TIMEOUT;
    }

    if (pKvsRtcConfiguration->iceCandidateNominationTimeout == 0) {
        pKvsRtcConfiguration->iceCandidateNominationTimeout = KVS_ICE_CANDIDATE_NOMINATION_TIMEOUT;
    }

    if (pKvsRtcConfiguration->iceConnectionCheckPollingInterval == 0) {
        pKvsRtcConfiguration->iceConnectionCheckPollingInterval = KVS_ICE_CONNECTION_CHECK_POLLING_INTERVAL;
    }

    DLOGI("\n\ticeLocalCandidateGatheringTimeout: %u ms"
          "\n\ticeConnectionCheckTimeout: %u ms"
          "\n\ticeCandidateNominationTimeout: %u ms"
          "\n\ticeConnectionCheckPollingInterval: %u ms",
          pKvsRtcConfiguration->iceLocalCandidateGatheringTimeout / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,
          pKvsRtcConfiguration->iceConnectionCheckTimeout / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,
          pKvsRtcConfiguration->iceCandidateNominationTimeout / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,
          pKvsRtcConfiguration->iceConnectionCheckPollingInterval / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);

CleanUp:

    return retStatus;
}

STATUS iceAgentReportNewLocalCandidate(PIceAgent pIceAgent, PIceCandidate pIceCandidate)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    CHAR serializedIceCandidateBuf[MAX_SDP_ATTRIBUTE_VALUE_LENGTH];
    UINT32 serializedIceCandidateBufLen = ARRAY_SIZE(serializedIceCandidateBuf);

    CHK(pIceAgent != NULL && pIceCandidate != NULL, STATUS_NULL_ARG);
    iceAgentLogNewCandidate(pIceCandidate);

    CHK_WARN(pIceAgent->iceAgentCallbacks.newLocalCandidateFn != NULL, retStatus, "newLocalCandidateFn callback not implemented");
    CHK_WARN(!ATOMIC_LOAD_BOOL(&pIceAgent->candidateGatheringFinished), retStatus,
             "Cannot report new ice candidate because candidate gathering is already finished");
    CHK_STATUS(iceCandidateSerialize(pIceCandidate, serializedIceCandidateBuf, &serializedIceCandidateBufLen));
    pIceAgent->iceAgentCallbacks.newLocalCandidateFn(pIceAgent->iceAgentCallbacks.customData, serializedIceCandidateBuf);

CleanUp:

    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS iceAgentAddRemoteCandidate(PIceAgent pIceAgent, PCHAR pIceCandidateString)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;
    PIceCandidate pIceCandidate = NULL, pDuplicatedIceCandidate = NULL, pLocalIceCandidate = NULL;
    PCHAR curr, tail, next;
    UINT32 tokenLen = 0, portValue = 0, remoteCandidateCount = 0, len = 0, priority = 0;
    BOOL freeIceCandidateIfFail = TRUE;
    BOOL foundIp = FALSE;
    BOOL foundType = FALSE;
    CHAR ipBuf[KVS_IP_ADDRESS_STRING_BUFFER_LEN];
    KvsIpAddress candidateIpAddr;
    PDoubleListNode pCurNode = NULL;
    SDP_ICE_CANDIDATE_PARSER_STATE state;
    ICE_CANDIDATE_TYPE iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
    KVS_SOCKET_PROTOCOL remoteProtocol = KVS_SOCKET_PROTOCOL_NONE;
    BOOL isMatchingTurnFamily = FALSE;

    CHK(pIceAgent != NULL && pIceCandidateString != NULL, STATUS_NULL_ARG);
    CHK(!IS_EMPTY_STRING(pIceCandidateString), STATUS_INVALID_ARG);

    MEMSET(&candidateIpAddr, 0x00, SIZEOF(KvsIpAddress));

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    CHK_STATUS(doubleListGetNodeCount(pIceAgent->remoteCandidates, &remoteCandidateCount));
    CHK(remoteCandidateCount < KVS_ICE_MAX_REMOTE_CANDIDATE_COUNT, STATUS_ICE_MAX_REMOTE_CANDIDATE_COUNT_EXCEEDED);
    // a=candidate:4234997325 1 udp 2043278322 192.168.0.56 44323 typ host
    curr = pIceCandidateString;
    tail = pIceCandidateString + STRLEN(pIceCandidateString);
    state = SDP_ICE_CANDIDATE_PARSER_STATE_FOUNDATION;

    while ((next = STRNCHR(curr, tail - curr, ' ')) != NULL && !foundType) {
        tokenLen = (UINT32) (next - curr);

        switch (state) {
            case SDP_ICE_CANDIDATE_PARSER_STATE_FOUNDATION:
            case SDP_ICE_CANDIDATE_PARSER_STATE_COMPONENT:
                break;
            case SDP_ICE_CANDIDATE_PARSER_STATE_PRIORITY:
                STRTOUI32(curr, next, 10, &priority);
                break;
            case SDP_ICE_CANDIDATE_PARSER_STATE_PROTOCOL:
                if (STRNCMPI(ICE_TRANSPORT_TYPE_TCP, curr, tokenLen) == 0) {
                    remoteProtocol = KVS_SOCKET_PROTOCOL_TCP;
                } else if (STRNCMPI(ICE_TRANSPORT_TYPE_UDP, curr, tokenLen) == 0) {
                    remoteProtocol = KVS_SOCKET_PROTOCOL_UDP;
                }
                CHK(STRNCMPI(ICE_TRANSPORT_TYPE_TCP, curr, tokenLen) != 0, STATUS_ICE_CANDIDATE_STRING_IS_TCP);
                break;
            case SDP_ICE_CANDIDATE_PARSER_STATE_IP:
                len = MIN(next - curr, KVS_IP_ADDRESS_STRING_BUFFER_LEN - 1);
                STRNCPY(ipBuf, curr, len);
                ipBuf[len] = '\0';
                if ((foundIp = inet_pton(AF_INET, ipBuf, candidateIpAddr.address) == 1 ? TRUE : FALSE)) {
                    candidateIpAddr.family = KVS_IP_FAMILY_TYPE_IPV4;
                } else if ((foundIp = inet_pton(AF_INET6, ipBuf, candidateIpAddr.address) == 1 ? TRUE : FALSE)) {
                    candidateIpAddr.family = KVS_IP_FAMILY_TYPE_IPV6;
                }
                CHK(foundIp, STATUS_ICE_CANDIDATE_STRING_MISSING_IP);
                break;
            case SDP_ICE_CANDIDATE_PARSER_STATE_PORT:
                CHK_STATUS(STRTOUI32(curr, curr + tokenLen, 10, &portValue));
                candidateIpAddr.port = htons(portValue);
                break;
            case SDP_ICE_CANDIDATE_PARSER_STATE_TYPE_ID:
                if (STRNCMPI("typ", curr, tokenLen) != 0) {
                    DLOGE("Can not find candidate typ.");
                    CHK(FALSE, STATUS_ICE_CANDIDATE_STRING_MISSING_TYPE);
                }
                break;
            case SDP_ICE_CANDIDATE_PARSER_STATE_TYPE_VAL:
                if (STRNCMPI("host", curr, tokenLen) == 0) {
                    iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
                } else if (STRNCMPI("srflx", curr, tokenLen) == 0) {
                    iceCandidateType = ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE;
                } else if (STRNCMPI("prflx", curr, tokenLen) == 0) {
                    iceCandidateType = ICE_CANDIDATE_TYPE_PEER_REFLEXIVE;
                } else if (STRNCMPI("relay", curr, tokenLen) == 0) {
                    iceCandidateType = ICE_CANDIDATE_TYPE_RELAYED;
                } else {
                    DLOGW("unknown candidate type.");
                }
                foundType = TRUE;
                break;
            default:
                DLOGW("supposedly does not happen.");
                break;
        }
        state++;
        curr = next + 1;
    }

    CHK(foundIp, STATUS_ICE_CANDIDATE_STRING_MISSING_IP);

    CHK_STATUS(findCandidateWithIp(&candidateIpAddr, pIceAgent->remoteCandidates, &pDuplicatedIceCandidate));
    CHK(pDuplicatedIceCandidate == NULL, retStatus);

    CHK((pIceCandidate = MEMCALLOC(1, SIZEOF(IceCandidate))) != NULL, STATUS_NOT_ENOUGH_MEMORY);
    generateJSONSafeString(pIceCandidate->id, ARRAY_SIZE(pIceCandidate->id));
    pIceCandidate->isRemote = TRUE;
    pIceCandidate->ipAddress = candidateIpAddr;
    pIceCandidate->state = ICE_CANDIDATE_STATE_VALID;
    pIceCandidate->priority = priority;
    pIceCandidate->iceCandidateType = iceCandidateType;
    pIceCandidate->remoteProtocol = remoteProtocol;

    CHK_STATUS(doubleListInsertItemHead(pIceAgent->remoteCandidates, (UINT64) pIceCandidate));
    freeIceCandidateIfFail = FALSE;

    CHK_STATUS(createIceCandidatePairs(pIceAgent, pIceCandidate, TRUE));
    iceAgentLogNewCandidate(pIceCandidate);

    /* pass remote candidate to each turnConnection */
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL) {
        pLocalIceCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pLocalIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
            isMatchingTurnFamily =
                (pLocalIceCandidate->pTurnConnection->ipFamilyType == KVS_IP_FAMILY_TYPE_IPV4 && IS_IPV4_ADDR(&pIceCandidate->ipAddress)) ||
                (pLocalIceCandidate->pTurnConnection->ipFamilyType == KVS_IP_FAMILY_TYPE_IPV6 && IS_IPV6_ADDR(&pIceCandidate->ipAddress));
            if (isMatchingTurnFamily) {
                CHK_STATUS(turnConnectionAddPeer(pLocalIceCandidate->pTurnConnection, &pIceCandidate->ipAddress));
            }
        }
    }

CleanUp:
    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    if (STATUS_FAILED(retStatus) && freeIceCandidateIfFail) {
        SAFE_MEMFREE(pIceCandidate);
    }
    // Parsing TCP candidates is not an error, so do not log as error because that is misleading
    if (retStatus != STATUS_ICE_CANDIDATE_STRING_IS_TCP) {
        CHK_LOG_ERR(retStatus);
    }

    LEAVES();
    return retStatus;
}

STATUS iceAgentInitHostCandidate(PIceAgent pIceAgent)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PKvsIpAddress pIpAddress = NULL;
    PIceCandidate pTmpIceCandidate = NULL, pDuplicatedIceCandidate = NULL, pNewIceCandidate = NULL;
    UINT32 i, localCandidateCount = 0;
    PSocketConnection pSocketConnection = NULL;
    BOOL locked = FALSE;

    for (i = 0; i < pIceAgent->localNetworkInterfaceCount; ++i) {
        pIpAddress = &pIceAgent->localNetworkInterfaces[i];

        // make sure pIceAgent->localCandidates has no duplicates
        MUTEX_LOCK(pIceAgent->lock);
        locked = TRUE;
        CHK_STATUS(findCandidateWithIp(pIpAddress, pIceAgent->localCandidates, &pDuplicatedIceCandidate));
        MUTEX_UNLOCK(pIceAgent->lock);
        locked = FALSE;

        if (pDuplicatedIceCandidate == NULL &&
            STATUS_SUCCEEDED(createSocketConnection(pIpAddress->family, KVS_SOCKET_PROTOCOL_UDP, pIpAddress, NULL, (UINT64) pIceAgent,
                                                    incomingDataHandler, pIceAgent->kvsRtcConfiguration.sendBufSize, &pSocketConnection))) {
            pTmpIceCandidate = MEMCALLOC(1, SIZEOF(IceCandidate));
            generateJSONSafeString(pTmpIceCandidate->id, ARRAY_SIZE(pTmpIceCandidate->id));
            pTmpIceCandidate->isRemote = FALSE;
            pTmpIceCandidate->ipAddress = *pIpAddress;
            pTmpIceCandidate->iceCandidateType = ICE_CANDIDATE_TYPE_HOST;
            pTmpIceCandidate->state = ICE_CANDIDATE_STATE_VALID;
            // we dont generate candidates that have the same foundation.
            pTmpIceCandidate->foundation = pIceAgent->foundationCounter++;
            pTmpIceCandidate->pSocketConnection = pSocketConnection;
            pTmpIceCandidate->priority = computeCandidatePriority(pTmpIceCandidate);

            /* Another thread could be calling iceAgentAddRemoteCandidate which triggers createIceCandidatePairs.
             * createIceCandidatePairs will read through localCandidates, since we are mutating localCandidates here,
             * need to acquire lock. */
            MUTEX_LOCK(pIceAgent->lock);
            locked = TRUE;

            CHK_STATUS(doubleListInsertItemHead(pIceAgent->localCandidates, (UINT64) pTmpIceCandidate));
            CHK_STATUS(createIceCandidatePairs(pIceAgent, pTmpIceCandidate, FALSE));

            MUTEX_UNLOCK(pIceAgent->lock);
            locked = FALSE;

            localCandidateCount++;
            // make a copy of pTmpIceCandidate so that if iceAgentReportNewLocalCandidate fails pTmpIceCandidate wont get freed.
            pNewIceCandidate = pTmpIceCandidate;
            pTmpIceCandidate = NULL;

            ATOMIC_STORE_BOOL(&pSocketConnection->receiveData, TRUE);
            // connectionListener will free the pSocketConnection at the end.
            CHK_STATUS(connectionListenerAddConnection(pIceAgent->pConnectionListener, pNewIceCandidate->pSocketConnection));
        }
    }
    CHK(localCandidateCount != 0, STATUS_ICE_NO_LOCAL_HOST_CANDIDATE_AVAILABLE);

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    SAFE_MEMFREE(pTmpIceCandidate);

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    LEAVES();
    return retStatus;
}

STATUS iceAgentStartAgent(PIceAgent pIceAgent, PCHAR remoteUsername, PCHAR remotePassword, BOOL isControlling)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    CHK(pIceAgent != NULL && remoteUsername != NULL && remotePassword != NULL, STATUS_NULL_ARG);
    CHK(!ATOMIC_LOAD_BOOL(&pIceAgent->remoteCredentialReceived), retStatus); // make iceAgentStartAgent idempotent
    CHK(STRNLEN(remoteUsername, MAX_ICE_CONFIG_USER_NAME_LEN + 1) <= MAX_ICE_CONFIG_USER_NAME_LEN &&
            STRNLEN(remotePassword, MAX_ICE_CONFIG_CREDENTIAL_LEN + 1) <= MAX_ICE_CONFIG_CREDENTIAL_LEN,
        STATUS_INVALID_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    // A restart running on another thread clears the remote credentials when it ends, and loses a state timer added now.
    // The caller decides whether to apply these credentials again once that restart returns.
    CHK_WARN(ATOMIC_LOAD(&pIceAgent->restartState) != ICE_AGENT_RESTART_STATE_RUNNING, STATUS_ICE_RESTART_ALREADY_RUNNING,
             "Not applying the remote ICE credentials: the ICE restart from %s has been running for %" PRIu64 " ms",
             iceAgentRestartTriggerToString(pIceAgent->restartTrigger),
             (GETTIME() - pIceAgent->restartStartTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);

    ATOMIC_STORE_BOOL(&pIceAgent->remoteCredentialReceived, TRUE);
    /* role should not change during ice restart. */
    if (ATOMIC_LOAD(&pIceAgent->restartState) == ICE_AGENT_RESTART_STATE_NONE) {
        pIceAgent->isControlling = isControlling;
    }

    STRNCPY(pIceAgent->remoteUsername, remoteUsername, MAX_ICE_CONFIG_USER_NAME_LEN);
    STRNCPY(pIceAgent->remotePassword, remotePassword, MAX_ICE_CONFIG_CREDENTIAL_LEN);
    if (STRLEN(pIceAgent->remoteUsername) + STRLEN(pIceAgent->localUsername) + 1 > MAX_ICE_CONFIG_USER_NAME_LEN) {
        DLOGW("remoteUsername:localUsername will be truncated to stay within %u char limit", MAX_ICE_CONFIG_USER_NAME_LEN);
    }
    SNPRINTF(pIceAgent->combinedUserName, ARRAY_SIZE(pIceAgent->combinedUserName), "%s:%s", pIceAgent->remoteUsername, pIceAgent->localUsername);

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    CHK_STATUS(timerQueueAddTimer(pIceAgent->timerQueueHandle, KVS_ICE_DEFAULT_TIMER_START_DELAY,
                                  pIceAgent->kvsRtcConfiguration.iceConnectionCheckPollingInterval, iceAgentStateTransitionTimerCallback,
                                  (UINT64) pIceAgent, &pIceAgent->iceAgentStateTimerTask));

CleanUp:

    // Already logged at WARN above
    if (retStatus != STATUS_ICE_RESTART_ALREADY_RUNNING) {
        CHK_LOG_ERR(retStatus);
    }

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    LEAVES();
    return retStatus;
}

STATUS iceAgentStartGathering(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT64 startTimeInMacro = 0;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    CHK(!ATOMIC_LOAD_BOOL(&pIceAgent->agentStartGathering), retStatus);

    ATOMIC_STORE_BOOL(&pIceAgent->agentStartGathering, TRUE);
    pIceAgent->candidateGatheringStartTime = GETTIME();
    // skip gathering host candidate and srflx candidate if relay only
    if (pIceAgent->iceTransportPolicy != ICE_TRANSPORT_POLICY_RELAY) {
        // Skip getting local host candidates if transport policy is relay only
        PROFILE_CALL_WITH_T_OBJ(CHK_STATUS(getLocalhostIpAddresses(pIceAgent->localNetworkInterfaces, &pIceAgent->localNetworkInterfaceCount,
                                                                   pIceAgent->kvsRtcConfiguration.iceSetInterfaceFilterFunc,
                                                                   pIceAgent->kvsRtcConfiguration.filterCustomData)),
                                pIceAgent->iceAgentProfileDiagnostics.localCandidateGatheringTime, "Host candidate gathering from local interfaces");
        PROFILE_CALL_WITH_T_OBJ(CHK_STATUS(iceAgentInitHostCandidate(pIceAgent)), pIceAgent->iceAgentProfileDiagnostics.hostCandidateSetUpTime,
                                "Host candidates setup time");
        PROFILE_CALL_WITH_T_OBJ(CHK_STATUS(iceAgentInitSrflxCandidate(pIceAgent)), pIceAgent->iceAgentProfileDiagnostics.srflxCandidateSetUpTime,
                                "Srflx candidates setup time");
    }

    PROFILE_CALL_WITH_T_OBJ(CHK_STATUS(iceAgentInitRelayCandidates(pIceAgent)), pIceAgent->iceAgentProfileDiagnostics.relayCandidateSetUpTime,
                            "Relay candidates setup time");

    // start listening for incoming data
    CHK_STATUS(connectionListenerStart(pIceAgent->pConnectionListener));

    pIceAgent->candidateGatheringEndTime = GETTIME() + pIceAgent->kvsRtcConfiguration.iceLocalCandidateGatheringTimeout;

    CHK_STATUS(timerQueueAddTimer(pIceAgent->timerQueueHandle, KVS_ICE_DEFAULT_TIMER_START_DELAY, KVS_ICE_GATHER_CANDIDATE_TIMER_POLLING_INTERVAL,
                                  iceAgentGatherCandidateTimerCallback, (UINT64) pIceAgent, &pIceAgent->iceCandidateGatheringTimerTask));

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS iceAgentSendPacket(PIceAgent pIceAgent, PBYTE pBuffer, UINT32 bufferLen)
{
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE, isRelay = FALSE;
    PTurnConnection pTurnConnection = NULL;
    PSocketConnection pSocketConnection = NULL;
    PIceCandidatePair pSendingPair = NULL;
    KvsIpAddress destAddr;
    UINT32 packetsDiscarded = 0;
    UINT32 bytesDiscarded = 0;
    UINT32 bytesSent = 0;
    UINT32 packetsSent = 0;

    CHK(pIceAgent != NULL && pBuffer != NULL, STATUS_NULL_ARG);
    CHK(bufferLen != 0, STATUS_INVALID_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;
    pSendingPair = pIceAgent->pDataSendingIceCandidatePair;

    /* Do not proceed if ice is shutting down */
    CHK(!ATOMIC_LOAD_BOOL(&pIceAgent->shutdown), retStatus);

    CHK_WARN(pIceAgent->pDataSendingIceCandidatePair != NULL, retStatus, "No valid ice candidate pair available to send data");
    CHK_WARN(pIceAgent->pDataSendingIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_SUCCEEDED, retStatus,
             "Invalid state for data sending candidate pair.");

    CHK_WARN(pIceAgent->pDataSendingIceCandidatePair->local != NULL, retStatus, "Local ice candidate is invalid");

    isRelay = IS_CANN_PAIR_SENDING_FROM_RELAYED(pIceAgent->pDataSendingIceCandidatePair);
    if (isRelay) {
        CHK_ERR(pIceAgent->pDataSendingIceCandidatePair->local->pTurnConnection != NULL, STATUS_NULL_ARG,
                "Candidate is relay but pTurnConnection is NULL");
        pTurnConnection = pIceAgent->pDataSendingIceCandidatePair->local->pTurnConnection;
    }

    // Send without the agent lock. sendsInFlight keeps the pair's socket and TURN
    // connection alive until the send returns (see iceAgentWaitForSendsInFlight).
    pSocketConnection = pSendingPair->local->pSocketConnection;
    destAddr = pSendingPair->remote->ipAddress;
    ATOMIC_INCREMENT(&pIceAgent->sendsInFlight);

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    retStatus = iceUtilsSendData(pBuffer, bufferLen, &destAddr, pSocketConnection, pTurnConnection, isRelay);

    // Before re-locking: the restart path waits for this while holding the agent lock.
    ATOMIC_DECREMENT(&pIceAgent->sendsInFlight);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    // The pair may have been replaced, and freed, while unlocked. Only update it if it is still current.
    if (pIceAgent->pDataSendingIceCandidatePair != pSendingPair) {
        pSendingPair = NULL;
    }

    if (STATUS_FAILED(retStatus)) {
        DLOGW("iceUtilsSendData failed with 0x%08x", retStatus);
        packetsDiscarded++;
        bytesDiscarded = bufferLen; // This includes header and padding. TODO: update length to remove header and padding
        // A closed socket is expected on a pair that was replaced meanwhile (ICE restart), or during shutdown.
        if (retStatus == STATUS_SOCKET_CONNECTION_CLOSED_ALREADY && pSendingPair != NULL && !ATOMIC_LOAD_BOOL(&pIceAgent->shutdown)) {
            DLOGW("IceAgent connection closed unexpectedly");
            pIceAgent->iceAgentStatus = STATUS_SOCKET_CONNECTION_CLOSED_ALREADY;
            pSendingPair->state = ICE_CANDIDATE_PAIR_STATE_FAILED;
        }
        retStatus = STATUS_SUCCESS;
    } else {
        // TODO: use a better estimate of actual time when packet was sent
        // eg setsockopt(SO_TIMESTAMPING)
        // SOF_TIMESTAMPING_TX_HARDWARE - tx timestamps generated by network hardware
        // SOF_TIMESTAMPING_TX_SOFTWARE - tx timestamps generated by kernel, when data leaves kernel, before hardware
        if (pSendingPair != NULL) {
            pSendingPair->lastDataSentTime = GETTIME();
        }
        bytesSent = bufferLen;
        packetsSent++;
    }

CleanUp:

    if (STATUS_SUCCEEDED(retStatus) && pSendingPair != NULL && pSendingPair->pRtcIceCandidatePairDiagnostics != NULL) {
        pSendingPair->pRtcIceCandidatePairDiagnostics->packetsDiscardedOnSend += packetsDiscarded;
        pSendingPair->pRtcIceCandidatePairDiagnostics->bytesDiscardedOnSend += bytesDiscarded;
        pSendingPair->pRtcIceCandidatePairDiagnostics->state = pSendingPair->state;
        pSendingPair->pRtcIceCandidatePairDiagnostics->lastPacketSentTimestamp = pSendingPair->lastDataSentTime;
        pSendingPair->pRtcIceCandidatePairDiagnostics->bytesSent += bytesSent;
        pSendingPair->pRtcIceCandidatePairDiagnostics->packetsSent += packetsSent;
    }

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    return retStatus;
}

VOID iceAgentWaitForSendsInFlight(PIceAgent pIceAgent)
{
    UINT64 waitStart = GETTIME();
    BOOL warned = FALSE;

    while (ATOMIC_LOAD(&pIceAgent->sendsInFlight) > 0) {
        if (!warned && GETTIME() - waitStart > HUNDREDS_OF_NANOS_IN_A_SECOND) {
            DLOGW("Still waiting for %" PRIu64 " packet send(s) to finish", (UINT64) ATOMIC_LOAD(&pIceAgent->sendsInFlight));
            warned = TRUE;
        }
        THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
}

STATUS iceAgentPopulateSdpMediaDescriptionCandidates(PIceAgent pIceAgent, PSdpMediaDescription pSdpMediaDescription, UINT32 attrBufferLen,
                                                     PUINT32 pIndex)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT64 data;
    PDoubleListNode pCurNode = NULL;
    BOOL locked = FALSE;
    UINT32 attrIndex;
    PIceCandidate pCandidate = NULL;

    CHK(pIceAgent != NULL && pSdpMediaDescription != NULL && pIndex != NULL, STATUS_NULL_ARG);

    attrIndex = *pIndex;

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pCurNode = pCurNode->pNext;
        pCandidate = (PIceCandidate) data;
        if (pCandidate->state == ICE_CANDIDATE_STATE_VALID) {
            STRCPY(pSdpMediaDescription->sdpAttributes[attrIndex].attributeName, "candidate");
            CHK_STATUS(iceCandidateSerialize((PIceCandidate) data, pSdpMediaDescription->sdpAttributes[attrIndex].attributeValue, &attrBufferLen));
            attrIndex++;
        }
    }

    *pIndex = attrIndex;

CleanUp:

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    return retStatus;
}

STATUS iceAgentShutdown(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE, turnShutdownCompleted = FALSE;
    PDoubleListNode pCurNode = NULL;
    PIceCandidate pLocalCandidate = NULL;
    UINT32 i;
    UINT64 turnShutdownTimeout;
    PTurnConnection turnConnections[KVS_ICE_MAX_RELAY_CANDIDATE_COUNT];
    UINT32 turnConnectionCount = 0;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    CHK(!ATOMIC_EXCHANGE_BOOL(&pIceAgent->shutdown, TRUE), retStatus);

    if (pIceAgent->iceAgentStateTimerTask != MAX_UINT32) {
        CHK_STATUS(timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->iceAgentStateTimerTask, (UINT64) pIceAgent));
        pIceAgent->iceAgentStateTimerTask = MAX_UINT32;
    }

    if (pIceAgent->keepAliveTimerTask != MAX_UINT32) {
        CHK_STATUS(timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->keepAliveTimerTask, (UINT64) pIceAgent));
        pIceAgent->keepAliveTimerTask = MAX_UINT32;
    }

    if (pIceAgent->consentTimerTask != MAX_UINT32) {
        CHK_STATUS(timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->consentTimerTask, (UINT64) pIceAgent));
        pIceAgent->consentTimerTask = MAX_UINT32;
    }

    if (pIceAgent->iceCandidateGatheringTimerTask != MAX_UINT32) {
        CHK_STATUS(timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->iceCandidateGatheringTimerTask, (UINT64) pIceAgent));
        pIceAgent->iceCandidateGatheringTimerTask = MAX_UINT32;
    }

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL) {
        pLocalCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pLocalCandidate->iceCandidateType != ICE_CANDIDATE_TYPE_RELAYED) {
            /* close socket so ice doesnt receive any more data. NULL once freed after nomination. */
            if (pLocalCandidate->pSocketConnection != NULL) {
                CHK_STATUS(socketConnectionClosed(pLocalCandidate->pSocketConnection));
            }
        } else {
            CHK_STATUS(turnConnectionShutdown(pLocalCandidate->pTurnConnection, 0));
            turnConnections[turnConnectionCount++] = pLocalCandidate->pTurnConnection;
        }
    }

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    turnShutdownTimeout = GETTIME() + KVS_ICE_TURN_CONNECTION_SHUTDOWN_TIMEOUT;
    while (!turnShutdownCompleted && GETTIME() < turnShutdownTimeout) {
        for (i = 0, turnShutdownCompleted = TRUE; turnShutdownCompleted && i < turnConnectionCount; ++i) {
            if (!turnConnectionIsShutdownComplete(turnConnections[i])) {
                turnShutdownCompleted = FALSE;
            }
        }

        THREAD_SLEEP(KVS_ICE_SHORT_CHECK_DELAY);
    }

    if (!turnShutdownCompleted) {
        DLOGW("TurnConnection shutdown did not complete within %u seconds", KVS_ICE_TURN_CONNECTION_SHUTDOWN_TIMEOUT / HUNDREDS_OF_NANOS_IN_A_SECOND);
    }

    /* remove connections last because still need to send data to deallocate turn */
    if (pIceAgent->pConnectionListener != NULL) {
        CHK_STATUS(connectionListenerRemoveAllConnection(pIceAgent->pConnectionListener));
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    return retStatus;
}

UINT64 iceAgentGetRestartAgeMs(PIceAgent pIceAgent)
{
    UINT64 ageMs = 0;

    if (pIceAgent != NULL) {
        MUTEX_LOCK(pIceAgent->lock);
        if (pIceAgent->restartStartTime != INVALID_TIMESTAMP_VALUE) {
            ageMs = (GETTIME() - pIceAgent->restartStartTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND;
        }
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    return ageMs;
}

PCHAR iceAgentRestartTriggerToString(ICE_AGENT_RESTART_TRIGGER trigger)
{
    switch (trigger) {
        case ICE_AGENT_RESTART_TRIGGER_RESTART_ICE:
            return (PCHAR) "restartIce()";
        case ICE_AGENT_RESTART_TRIGGER_REMOTE_DESCRIPTION:
            return (PCHAR) "new remote ICE credentials";
    }
    return (PCHAR) "unknown";
}

STATUS iceAgentRestart(PIceAgent pIceAgent, PCHAR localIceUfrag, PCHAR localIcePwd, ICE_AGENT_RESTART_TRIGGER trigger)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE, running = FALSE;
    PDoubleListNode pCurNode = NULL, pNextNode = NULL;
    PIceCandidate pLocalCandidate = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;
    UINT32 i;
    SIZE_T previousRestartState;
    UINT64 now;
    PIceCandidate localCandidates[KVS_ICE_MAX_LOCAL_CANDIDATE_COUNT];
    UINT32 localCandidateCount = 0;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    CHK(!ATOMIC_LOAD_BOOL(&pIceAgent->shutdown), STATUS_INVALID_OPERATION);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    now = GETTIME();
    previousRestartState = ATOMIC_EXCHANGE(&pIceAgent->restartState, ICE_AGENT_RESTART_STATE_RUNNING);
    CHK_WARN(previousRestartState != ICE_AGENT_RESTART_STATE_RUNNING, STATUS_ICE_RESTART_ALREADY_RUNNING,
             "Not restarting ICE (%s): the restart from %s has been running for %" PRIu64 " ms", iceAgentRestartTriggerToString(trigger),
             iceAgentRestartTriggerToString(pIceAgent->restartTrigger), (now - pIceAgent->restartStartTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    running = TRUE;

    if (previousRestartState == ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED) {
        DLOGI("Restarting ICE (%s). The restart from %s %" PRIu64 " ms ago has not reached CONNECTED", iceAgentRestartTriggerToString(trigger),
              iceAgentRestartTriggerToString(pIceAgent->restartTrigger), (now - pIceAgent->restartStartTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    } else {
        DLOGI("Restarting ICE (%s)", iceAgentRestartTriggerToString(trigger));
    }
    pIceAgent->restartStartTime = now;
    pIceAgent->restartTrigger = trigger;

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    if (pIceAgent->iceAgentStateTimerTask != MAX_UINT32) {
        CHK_STATUS(timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->iceAgentStateTimerTask, (UINT64) pIceAgent));
        pIceAgent->iceAgentStateTimerTask = MAX_UINT32;
    }

    if (pIceAgent->keepAliveTimerTask != MAX_UINT32) {
        CHK_STATUS(timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->keepAliveTimerTask, (UINT64) pIceAgent));
        pIceAgent->keepAliveTimerTask = MAX_UINT32;
    }

    if (pIceAgent->consentTimerTask != MAX_UINT32) {
        CHK_STATUS(timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->consentTimerTask, (UINT64) pIceAgent));
        pIceAgent->consentTimerTask = MAX_UINT32;
    }

    if (pIceAgent->iceCandidateGatheringTimerTask != MAX_UINT32) {
        CHK_STATUS(timerQueueCancelTimer(pIceAgent->timerQueueHandle, pIceAgent->iceCandidateGatheringTimerTask, (UINT64) pIceAgent));
        pIceAgent->iceCandidateGatheringTimerTask = MAX_UINT32;
    }

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    /* do not process anymore stun messages because it may need to access resources like iceCandidiate which we are
     * about to free */
    ATOMIC_STORE_BOOL(&pIceAgent->processStun, FALSE);
    pIceAgent->iceAgentStatus = STATUS_SUCCESS;
    pIceAgent->lastDataReceivedTime = INVALID_TIMESTAMP_VALUE;
    pIceAgent->relayCandidateCount = 0;
    ATOMIC_STORE_BOOL(&pIceAgent->addedRelayCandidate, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->stopGathering, FALSE);

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL) {
        pLocalCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pLocalCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
            CHK_STATUS(turnConnectionShutdown(pLocalCandidate->pTurnConnection, 0));
        }
        localCandidates[localCandidateCount++] = pLocalCandidate;
    }
    CHK_STATUS(doubleListClear(pIceAgent->localCandidates, FALSE));

    /* free all candidate pairs except the selected pair */
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pNextNode = pCurNode->pNext;

        if (pIceCandidatePair != pIceAgent->pDataSendingIceCandidatePair) {
            CHK_STATUS(freeIceCandidatePair(&pIceCandidatePair));
        }

        pCurNode = pNextNode;
    }
    CHK_STATUS(doubleListClear(pIceAgent->iceCandidatePairs, FALSE));
    // The triggered checks point to the pairs freed above
    CHK_STATUS(stackQueueClear(pIceAgent->triggeredCheckQueue, FALSE));

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    /* Time given for turn to free its allocation */
    THREAD_SLEEP(HUNDREDS_OF_NANOS_IN_A_SECOND);

    // A remote description applied on another thread during the sleep can start the state timer again
    CHK_STATUS(timerQueueCancelTimersWithCustomData(pIceAgent->timerQueueHandle, (UINT64) pIceAgent));

    /* At this point there should be no thread accessing anything in iceAgent other than
     * pIceAgent->pDataSendingIceCandidatePair and its ice candidates. Therefore safe to proceed freeing resources */

    for (i = 0; i < localCandidateCount; ++i) {
        if (pIceAgent->pDataSendingIceCandidatePair == NULL || localCandidates[i] != pIceAgent->pDataSendingIceCandidatePair->local) {
            if (localCandidates[i]->iceCandidateType != ICE_CANDIDATE_TYPE_RELAYED) {
                // NULL once freed after nomination
                if (localCandidates[i]->pSocketConnection != NULL) {
                    CHK_STATUS(connectionListenerRemoveConnection(pIceAgent->pConnectionListener, localCandidates[i]->pSocketConnection));
                    CHK_STATUS(freeSocketConnection(&localCandidates[i]->pSocketConnection));
                }
            } else {
                CHK_STATUS(freeTurnConnection(&localCandidates[i]->pTurnConnection));
            }
            MEMFREE(localCandidates[i]);
        }
    }

    /* Do not free remoteCandidates because new remote candidates could be added before or while restart happens.
     * There is no way to tell which session a remote candidate belongs to. Old ones will eventually fail the
     * connectivity test so it's ok. */

    ATOMIC_STORE_BOOL(&pIceAgent->remoteCredentialReceived, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->agentStartGathering, FALSE);
    ATOMIC_STORE_BOOL(&pIceAgent->candidateGatheringFinished, FALSE);

    pIceAgent->stateEndTime = 0;
    pIceAgent->unusedSocketsDetachTime = INVALID_TIMESTAMP_VALUE;
    pIceAgent->foundationCounter = 0;
    pIceAgent->localNetworkInterfaceCount = ARRAY_SIZE(pIceAgent->localNetworkInterfaces);
    pIceAgent->candidateGatheringEndTime = INVALID_TIMESTAMP_VALUE;

    pIceAgent->iceAgentStateTimerTask = MAX_UINT32;
    pIceAgent->keepAliveTimerTask = MAX_UINT32;
    pIceAgent->consentTimerTask = MAX_UINT32;
    pIceAgent->iceCandidateGatheringTimerTask = MAX_UINT32;
    pIceAgent->detectedDisconnection = FALSE;
    pIceAgent->disconnectionGracePeriodEndTime = INVALID_TIMESTAMP_VALUE;

    STRNCPY(pIceAgent->localUsername, localIceUfrag, MAX_ICE_CONFIG_USER_NAME_LEN);
    STRNCPY(pIceAgent->localPassword, localIcePwd, MAX_ICE_CONFIG_CREDENTIAL_LEN);

    pIceAgent->iceAgentState = ICE_AGENT_STATE_NEW;
    CHK_STATUS(setStateMachineCurrentState(pIceAgent->pStateMachine, ICE_AGENT_STATE_NEW));

    ATOMIC_STORE_BOOL(&pIceAgent->processStun, TRUE);

CleanUp:

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    // The restart awaits CONNECTED, also when it failed here
    if (running) {
        ATOMIC_STORE(&pIceAgent->restartState, ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED);
    }

    // An expected outcome when two threads restart ICE at once, already logged at WARN above
    if (retStatus != STATUS_ICE_RESTART_ALREADY_RUNNING) {
        CHK_LOG_ERR(retStatus);
    }

    LEAVES();
    return retStatus;
}

//////////////////////////////////////////////
// internal functions
//////////////////////////////////////////////

STATUS findCandidateWithIp(PKvsIpAddress pIpAddress, PDoubleList pCandidateList, PIceCandidate* ppIceCandidate)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    UINT64 data;
    PIceCandidate pIceCandidate = NULL, pTargetIceCandidate = NULL;
    UINT32 addrLen;

    CHK(pIpAddress != NULL && pCandidateList != NULL && ppIceCandidate != NULL, STATUS_NULL_ARG);

    CHK_STATUS(doubleListGetHeadNode(pCandidateList, &pCurNode));
    while (pCurNode != NULL && pTargetIceCandidate == NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pIceCandidate = (PIceCandidate) data;
        pCurNode = pCurNode->pNext;

        addrLen = IS_IPV4_ADDR(pIpAddress) ? IPV4_ADDRESS_LENGTH : IPV6_ADDRESS_LENGTH;
        if (pIpAddress->family == pIceCandidate->ipAddress.family && MEMCMP(pIceCandidate->ipAddress.address, pIpAddress->address, addrLen) == 0 &&
            pIpAddress->port == pIceCandidate->ipAddress.port) {
            pTargetIceCandidate = pIceCandidate;
        }
    }

CleanUp:

    if (ppIceCandidate != NULL) {
        *ppIceCandidate = pTargetIceCandidate;
    }

    LEAVES();
    return retStatus;
}

STATUS findCandidateWithSocketConnection(PSocketConnection pSocketConnection, PDoubleList pCandidateList, PIceCandidate* ppIceCandidate)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    UINT64 data;
    PIceCandidate pIceCandidate = NULL, pTargetIceCandidate = NULL;

    CHK(pCandidateList != NULL && ppIceCandidate != NULL && pSocketConnection != NULL, STATUS_NULL_ARG);

    CHK_STATUS(doubleListGetHeadNode(pCandidateList, &pCurNode));
    while (pCurNode != NULL && pTargetIceCandidate == NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pIceCandidate = (PIceCandidate) data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidate->pSocketConnection == pSocketConnection) {
            pTargetIceCandidate = pIceCandidate;
        }
    }

CleanUp:

    if (ppIceCandidate != NULL) {
        *ppIceCandidate = pTargetIceCandidate;
    }

    LEAVES();
    return retStatus;
}

/*
 * Need to acquire pIceAgent->lock first
 */
STATUS createIceCandidatePairs(PIceAgent pIceAgent, PIceCandidate pIceCandidate, BOOL isRemoteCandidate)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    UINT64 data;
    PDoubleListNode pCurNode = NULL;
    PDoubleList pDoubleList = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;
    BOOL freeObjOnFailure = TRUE;
    PIceCandidate pCurrentIceCandidate = NULL;
    BOOL doStatCalcs = TRUE;

    CHK(pIceAgent != NULL && pIceCandidate != NULL, STATUS_NULL_ARG);
    CHK_WARN(pIceCandidate->state == ICE_CANDIDATE_STATE_VALID, retStatus,
             "New ice candidate need to be valid to form pairs"); // Ice agent stats calculations are on by default.

// Ice agent stats calculations are on by default.
// Runtime control for turning stats calculations on/off can be activated with this compiler flag.
#ifdef ENABLE_STATS_CALCULATION_CONTROL
    doStatCalcs = pIceAgent->kvsRtcConfiguration.enableIceStats;
#endif

    // if pIceCandidate is a remote candidate, then form pairs with every single valid local candidate. Otherwise,
    // form pairs with every single valid remote candidate
    pDoubleList = isRemoteCandidate ? pIceAgent->localCandidates : pIceAgent->remoteCandidates;

    CHK_STATUS(doubleListGetHeadNode(pDoubleList, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pCurrentIceCandidate = (PIceCandidate) data;
        pCurNode = pCurNode->pNext;

        // https://tools.ietf.org/html/rfc8445#section-6.1.2.2
        // pair local and remote candidates with the same family
        if (pCurrentIceCandidate->state == ICE_CANDIDATE_STATE_VALID && pCurrentIceCandidate->ipAddress.family == pIceCandidate->ipAddress.family) {
            pIceCandidatePair = (PIceCandidatePair) MEMCALLOC(1, SIZEOF(IceCandidatePair));
            CHK(pIceCandidatePair != NULL, STATUS_NOT_ENOUGH_MEMORY);

            if (doStatCalcs) {
                CHK(NULL !=
                        (pIceCandidatePair->pRtcIceCandidatePairDiagnostics =
                             (PRtcIceCandidatePairDiagnostics) MEMCALLOC(1, SIZEOF(RtcIceCandidatePairDiagnostics))),
                    STATUS_NOT_ENOUGH_MEMORY);
            }

            if (isRemoteCandidate) {
                // Since we pick local candidate list
                pIceCandidatePair->local = pCurrentIceCandidate;
                pIceCandidatePair->remote = pIceCandidate;
            } else {
                pIceCandidatePair->local = pIceCandidate;
                // Since we pick remote candidate list
                pIceCandidatePair->remote = pCurrentIceCandidate;
            }
            pIceCandidatePair->nominated = FALSE;

            // ensure the new pair will go through connectivity check as soon as possible
            pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_WAITING;

            CHK_STATUS(createTransactionIdStore(DEFAULT_MAX_STORED_TRANSACTION_ID_COUNT, &pIceCandidatePair->pTransactionIdStore));
            CHK_STATUS(hashTableCreateWithParams(ICE_HASH_TABLE_BUCKET_COUNT, ICE_HASH_TABLE_BUCKET_LENGTH, &pIceCandidatePair->requestSentTime));

            pIceCandidatePair->lastDataSentTime = 0;
            pIceCandidatePair->firstStunRequest = TRUE;
            pIceCandidatePair->priority = computeCandidatePairPriority(pIceCandidatePair, pIceAgent->isControlling);

            if (pIceCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
                STRNCPY(pIceCandidatePair->pRtcIceCandidatePairDiagnostics->localCandidateId, pIceCandidatePair->local->id,
                        ARRAY_SIZE(pIceCandidatePair->pRtcIceCandidatePairDiagnostics->localCandidateId));
                STRNCPY(pIceCandidatePair->pRtcIceCandidatePairDiagnostics->remoteCandidateId, pIceCandidatePair->remote->id,
                        ARRAY_SIZE(pIceCandidatePair->pRtcIceCandidatePairDiagnostics->remoteCandidateId));
                pIceCandidatePair->pRtcIceCandidatePairDiagnostics->state = pIceCandidatePair->state;
                pIceCandidatePair->pRtcIceCandidatePairDiagnostics->nominated = pIceCandidatePair->nominated;
                pIceCandidatePair->pRtcIceCandidatePairDiagnostics->lastPacketSentTimestamp = pIceCandidatePair->lastDataSentTime;
                pIceCandidatePair->pRtcIceCandidatePairDiagnostics->totalRoundTripTime = 0.0;
                pIceCandidatePair->pRtcIceCandidatePairDiagnostics->currentRoundTripTime = 0.0;
                // Set data sending ICE candidate pair stats
                NULLABLE_SET_EMPTY(pIceCandidatePair->pRtcIceCandidatePairDiagnostics->circuitBreakerTriggerCount);
            }

            CHK_STATUS(insertIceCandidatePair(pIceAgent->iceCandidatePairs, pIceCandidatePair));
            freeObjOnFailure = FALSE;
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus) && freeObjOnFailure) {
        freeIceCandidatePair(&pIceCandidatePair);
    }

    LEAVES();
    return retStatus;
}

STATUS freeIceCandidatePair(PIceCandidatePair* ppIceCandidatePair)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PIceCandidatePair pIceCandidatePair = NULL;

    CHK(ppIceCandidatePair != NULL, STATUS_NULL_ARG);
    // free is idempotent
    CHK(*ppIceCandidatePair != NULL, retStatus);
    pIceCandidatePair = *ppIceCandidatePair;

    CHK_LOG_ERR(freeTransactionIdStore(&pIceCandidatePair->pTransactionIdStore));
    CHK_LOG_ERR(hashTableFree(pIceCandidatePair->requestSentTime));
    SAFE_MEMFREE(pIceCandidatePair->pRtcIceCandidatePairDiagnostics);
    SAFE_MEMFREE(pIceCandidatePair);

CleanUp:

    LEAVES();
    return retStatus;
}

STATUS insertIceCandidatePair(PDoubleList iceCandidatePairs, PIceCandidatePair pIceCandidatePair)
{
    ENTERS();
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pCurIceCandidatePair = NULL;

    CHK(iceCandidatePairs != NULL && pIceCandidatePair != NULL, STATUS_NULL_ARG);

    CHK_STATUS(doubleListGetHeadNode(iceCandidatePairs, &pCurNode));

    while (pCurNode != NULL) {
        pCurIceCandidatePair = (PIceCandidatePair) pCurNode->data;

        // insert new candidate pair ordered by priority from max to min.
        if (pCurIceCandidatePair->priority <= pIceCandidatePair->priority) {
            break;
        }
        pCurNode = pCurNode->pNext;
    }

    if (pCurNode != NULL) {
        CHK_STATUS(doubleListInsertItemBefore(iceCandidatePairs, pCurNode, (UINT64) pIceCandidatePair));
    } else {
        CHK_STATUS(doubleListInsertItemTail(iceCandidatePairs, (UINT64) pIceCandidatePair));
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS findIceCandidatePairWithLocalSocketConnectionAndRemoteAddr(PIceAgent pIceAgent, PSocketConnection pSocketConnection, PKvsIpAddress pRemoteAddr,
                                                                  BOOL checkPort, PIceCandidatePair* ppIceCandidatePair)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    UINT32 addrLen;
    PIceCandidatePair pTargetIceCandidatePair = NULL, pIceCandidatePair = NULL;
    PDoubleListNode pCurNode = NULL;

    CHK(pIceAgent != NULL && ppIceCandidatePair != NULL && pSocketConnection != NULL, STATUS_NULL_ARG);

    addrLen = IS_IPV4_ADDR(pRemoteAddr) ? IPV4_ADDRESS_LENGTH : IPV6_ADDRESS_LENGTH;

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL && pTargetIceCandidatePair == NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidatePair->state != ICE_CANDIDATE_PAIR_STATE_FAILED && pIceCandidatePair->local->pSocketConnection == pSocketConnection &&
            pIceCandidatePair->remote->ipAddress.family == pRemoteAddr->family &&
            MEMCMP(pIceCandidatePair->remote->ipAddress.address, pRemoteAddr->address, addrLen) == 0 &&
            (!checkPort || pIceCandidatePair->remote->ipAddress.port == pRemoteAddr->port)) {
            pTargetIceCandidatePair = pIceCandidatePair;
        }
    }

CleanUp:

    if (ppIceCandidatePair != NULL) {
        *ppIceCandidatePair = pTargetIceCandidatePair;
    }

    LEAVES();
    return retStatus;
}

STATUS pruneUnconnectedIceCandidatePair(PIceAgent pIceAgent)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL, pNextNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;

        if (pIceCandidatePair->state != ICE_CANDIDATE_PAIR_STATE_SUCCEEDED) {
            // backup next node as we will lose that after deleting pCurNode.
            pNextNode = pCurNode->pNext;
            CHK_STATUS(freeIceCandidatePair(&pIceCandidatePair));
            CHK_STATUS(doubleListDeleteNode(pIceAgent->iceCandidatePairs, pCurNode));
            pCurNode = pNextNode;
        } else {
            pCurNode = pCurNode->pNext;
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS iceCandidatePairCheckConnection(PStunPacket pStunBindingRequest, PIceAgent pIceAgent, PIceCandidatePair pIceCandidatePair)
{
    STATUS retStatus = STATUS_SUCCESS;
    PStunAttributePriority pStunAttributePriority = NULL;
    UINT32 checkSum = 0;

    CHK(pStunBindingRequest != NULL && pIceAgent != NULL && pIceCandidatePair != NULL, STATUS_NULL_ARG);
    CHK(pIceCandidatePair->local != NULL && pIceCandidatePair->remote != NULL, STATUS_NULL_ARG);
    CHK_STATUS(getStunAttribute(pStunBindingRequest, STUN_ATTRIBUTE_TYPE_PRIORITY, (PStunAttributeHeader*) &pStunAttributePriority));

    CHK(pStunAttributePriority != NULL, STATUS_INVALID_ARG);

    if (pIceCandidatePair->local->ipAddress.family == KVS_IP_FAMILY_TYPE_IPV4) {
        DLOGD("remote ip:%u.%u.%u.%u, port:%u, local ip:%u.%u.%u.%u, port:%u", pIceCandidatePair->remote->ipAddress.address[0],
              pIceCandidatePair->remote->ipAddress.address[1], pIceCandidatePair->remote->ipAddress.address[2],
              pIceCandidatePair->remote->ipAddress.address[3], (UINT16) getInt16(pIceCandidatePair->remote->ipAddress.port),
              pIceCandidatePair->local->ipAddress.address[0], pIceCandidatePair->local->ipAddress.address[1],
              pIceCandidatePair->local->ipAddress.address[2], pIceCandidatePair->local->ipAddress.address[3],
              (UINT16) getInt16(pIceCandidatePair->local->ipAddress.port));
    }

    // update priority and transaction id
    pStunAttributePriority->priority = pIceCandidatePair->local->priority;
    CHK_STATUS(iceUtilsGenerateTransactionId(pStunBindingRequest->header.transactionId, ARRAY_SIZE(pStunBindingRequest->header.transactionId)));
    CHK(pIceCandidatePair->pTransactionIdStore != NULL, STATUS_INVALID_OPERATION);
    transactionIdStoreInsert(pIceCandidatePair->pTransactionIdStore, pStunBindingRequest->header.transactionId);
    checkSum = COMPUTE_CRC32(pStunBindingRequest->header.transactionId, ARRAY_SIZE(pStunBindingRequest->header.transactionId));
    CHK_STATUS(hashTableUpsert(pIceCandidatePair->requestSentTime, checkSum, GETTIME()));
    CHK_STATUS(hashTableUpsert(pIceAgent->requestTimestampDiagnostics, checkSum, GETTIME()));

    if (pIceCandidatePair->local->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED &&
        pIceAgent->pRtcIceServerDiagnostics[pIceCandidatePair->local->iceServerIndex] != NULL) {
        pIceAgent->pRtcIceServerDiagnostics[pIceCandidatePair->local->iceServerIndex]->totalRequestsSent++;
    }

    CHK_STATUS(iceAgentSendStunPacket(pStunBindingRequest, (PBYTE) pIceAgent->remotePassword,
                                      (UINT32) STRLEN(pIceAgent->remotePassword) * SIZEOF(CHAR), pIceAgent, pIceCandidatePair->local,
                                      &pIceCandidatePair->remote->ipAddress));

    if (pIceCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
        pIceCandidatePair->pRtcIceCandidatePairDiagnostics->lastRequestTimestamp = GETTIME();
        pIceCandidatePair->pRtcIceCandidatePairDiagnostics->requestsSent++;
    }
CleanUp:

    CHK_LOG_ERR(retStatus);

    return retStatus;
}

STATUS iceAgentSendStunPacket(PStunPacket pStunPacket, PBYTE password, UINT32 passwordLen, PIceAgent pIceAgent, PIceCandidate pLocalCandidate,
                              PKvsIpAddress pDestAddr)
{
    STATUS retStatus = STATUS_SUCCESS;
    PIceCandidatePair pIceCandidatePair = NULL;

    // Assuming holding pIceAgent->lock

    CHK(pStunPacket != NULL && pIceAgent != NULL && pLocalCandidate != NULL && pDestAddr != NULL, STATUS_NULL_ARG);

    retStatus = iceUtilsSendStunPacket(pStunPacket, password, passwordLen, pDestAddr, pLocalCandidate->pSocketConnection,
                                       pLocalCandidate->pTurnConnection, pLocalCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED);

    if (STATUS_FAILED(retStatus)) {
        DLOGW("iceUtilsSendStunPacket failed with 0x%08x", retStatus);

        if (retStatus == STATUS_SOCKET_CONNECTION_CLOSED_ALREADY) {
            pLocalCandidate->state = ICE_CANDIDATE_STATE_INVALID;
            iceAgentInvalidateCandidatePair(pIceAgent);
        }

        retStatus = STATUS_SUCCESS;

        /* Update iceCandidatePair state to failed.
         * pIceCandidatePair could no longer exist. */
        CHK_STATUS(findIceCandidatePairWithLocalSocketConnectionAndRemoteAddr(pIceAgent, pLocalCandidate->pSocketConnection, pDestAddr, TRUE,
                                                                              &pIceCandidatePair));

        if (pIceCandidatePair != NULL) {
            DLOGD("mark candidate pair %s_%s as failed", pIceCandidatePair->local->id, pIceCandidatePair->remote->id);
            pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_FAILED;
        }
    } else {
        CHK_STATUS(findIceCandidatePairWithLocalSocketConnectionAndRemoteAddr(pIceAgent, pLocalCandidate->pSocketConnection, pDestAddr, TRUE,
                                                                              &pIceCandidatePair));
        if (pIceCandidatePair != NULL && pIceCandidatePair == pIceAgent->pDataSendingIceCandidatePair &&
            pIceAgent->pDataSendingIceCandidatePair->firstStunRequest) {
            if (pIceCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
                pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics->firstRequestTimestamp = GETTIME();
            }
            pIceAgent->pDataSendingIceCandidatePair->firstStunRequest = FALSE;
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    return retStatus;
}

/**
 * timer queue callbacks are interlocked by time queue lock.
 *
 * @param timerId - timer queue task id
 * @param currentTime
 * @param customData - custom data passed to timer queue when task was added
 * @return
 */
STATUS iceAgentStateTransitionTimerCallback(UINT32 timerId, UINT64 currentTime, UINT64 customData)
{
    UNUSED_PARAM(timerId);
    UNUSED_PARAM(currentTime);
    STATUS retStatus = STATUS_SUCCESS;
    PIceAgent pIceAgent = (PIceAgent) customData;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    // Do not acquire lock because from/execute methods
    // in state machine acquire lock
    // Drive the state machine
    CHK_STATUS(stepIceAgentStateMachine(pIceAgent));

    // Outside the agent lock, which the state machine holds while stepping
    CHK_LOG_ERR(iceAgentFreeUnusedSockets(pIceAgent));

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

/* Detach the sockets of the host and srflx candidates that are not selected and are not the local
 * candidate of a nominated pair: with aggressive nomination the peer may have selected another
 * nominated pair and keeps sending on it. Relays are freed by executeReadyIceAgentState once their
 * allocation is released. Skip if shutdown or restart already owns the candidates.
 * Called with the agent lock held. */
static STATUS iceAgentDetachUnusedSockets(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL, pPairNode = NULL;
    PIceCandidate pIceCandidate = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;
    BOOL nominatedPair = FALSE;

    CHK(pIceAgent->iceAgentState == ICE_AGENT_STATE_READY && pIceAgent->pDataSendingIceCandidatePair != NULL &&
            !ATOMIC_LOAD_BOOL(&pIceAgent->shutdown) && ATOMIC_LOAD(&pIceAgent->restartState) == ICE_AGENT_RESTART_STATE_NONE,
        retStatus);

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL && pIceAgent->unusedSocketCount < ARRAY_SIZE(pIceAgent->unusedSockets)) {
        pIceCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidate == pIceAgent->pDataSendingIceCandidatePair->local || pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED ||
            pIceCandidate->pSocketConnection == NULL) {
            continue;
        }

        nominatedPair = FALSE;
        CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pPairNode));
        while (pPairNode != NULL && !nominatedPair) {
            pIceCandidatePair = (PIceCandidatePair) pPairNode->data;
            pPairNode = pPairNode->pNext;
            nominatedPair = pIceCandidatePair->local == pIceCandidate && pIceCandidatePair->nominated;
        }

        if (!nominatedPair) {
            pIceAgent->unusedSockets[pIceAgent->unusedSocketCount++] = pIceCandidate->pSocketConnection;
            pIceCandidate->pSocketConnection = NULL;
        }
    }

CleanUp:

    return retStatus;
}

STATUS iceAgentFreeUnusedSockets(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    PSocketConnection sockets[ARRAY_SIZE(pIceAgent->unusedSockets)];
    UINT32 count = 0, busyCount = 0, i;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    if (pIceAgent->unusedSocketsDetachTime != INVALID_TIMESTAMP_VALUE && GETTIME() >= pIceAgent->unusedSocketsDetachTime) {
        pIceAgent->unusedSocketsDetachTime = INVALID_TIMESTAMP_VALUE;
        CHK_LOG_ERR(iceAgentDetachUnusedSockets(pIceAgent));
    }
    count = pIceAgent->unusedSocketCount;
    MEMCPY(sockets, pIceAgent->unusedSockets, count * SIZEOF(PSocketConnection));
    pIceAgent->unusedSocketCount = 0;
    MUTEX_UNLOCK(pIceAgent->lock);

    // A send that picked the previous data sending pair may still be using one of these sockets.
    // Sends that start now use the nominated pair, whose socket is not detached.
    if (count > 0) {
        iceAgentWaitForSendsInFlight(pIceAgent);
    }

    // Not under the agent lock, which a listener callback on the socket may be waiting for.
    // Once removed, the listener does not pick the socket up again, so it is free to release when
    // idle; otherwise keep it for the next tick rather than let freeSocketConnection time out.
    for (i = 0; i < count; i++) {
        CHK_LOG_ERR(connectionListenerRemoveConnection(pIceAgent->pConnectionListener, sockets[i]));
        if (ATOMIC_LOAD(&sockets[i]->inUse) == SOCKET_CONNECTION_IN_USE) {
            sockets[busyCount++] = sockets[i];
        } else {
            CHK_LOG_ERR(freeSocketConnection(&sockets[i]));
        }
    }

    if (busyCount > 0) {
        MUTEX_LOCK(pIceAgent->lock);
        for (i = 0; i < busyCount && pIceAgent->unusedSocketCount < ARRAY_SIZE(pIceAgent->unusedSockets); i++) {
            pIceAgent->unusedSockets[pIceAgent->unusedSocketCount++] = sockets[i];
        }
        MUTEX_UNLOCK(pIceAgent->lock);
    }

CleanUp:

    return retStatus;
}

STATUS iceAgentSendSrflxCandidateRequest(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    UINT64 data;
    PIceCandidate pCandidate = NULL;
    PIceServer pIceServer = NULL;
    PSocketConnection pSocketConnection = NULL;
    PDtlsSession pDtlsSession = NULL;
    PStunPacket pBindingRequest = NULL;
    UINT64 checkSum = 0;
    PKvsIpAddress pStunServerAddr = NULL;
    BOOL requestSent = FALSE;
    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    // Assume holding pIceAgent->lock

    /* Can't reuse pIceAgent->pBindingRequest because candidate gathering could be running in parallel with
     * connection check. */
    CHK_STATUS(createStunPacket(STUN_PACKET_TYPE_BINDING_REQUEST, NULL, &pBindingRequest));

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pCurNode = pCurNode->pNext;
        pCandidate = (PIceCandidate) data;

        if (pCandidate->state == ICE_CANDIDATE_STATE_NEW) {
            switch (pCandidate->iceCandidateType) {
                case ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE:
                    pIceServer = &(pIceAgent->iceServers[pCandidate->iceServerIndex]);

                    if (pIceServer->scheme == ICE_SERVER_SCHEME_STUNS) {
                        pSocketConnection = pCandidate->pSocketConnection;
                        if (pSocketConnection == NULL || socketConnectionIsClosed(pSocketConnection)) {
                            MARK_STUNS_SRFLX_CANDIDATE_INVALID(DLOGD, pCandidate, "STUNS srflx candidate socket closed or null, marking invalid");
                            break;
                        }

                        pDtlsSession = pSocketConnection->pDtlsSession;
                        if (pDtlsSession == NULL) {
                            DLOGD("STUNS srflx candidate initiating DTLS handshake to %s", pIceServer->url);
                            retStatus = socketConnectionInitSecureConnection(pSocketConnection, FALSE, pIceAgent->timerQueueHandle,
                                                                             pIceAgent->kvsRtcConfiguration.dtlsKeyExchangeGroups);
                            if (STATUS_FAILED(retStatus)) {
                                MARK_STUNS_SRFLX_CANDIDATE_INVALID(
                                    DLOGW, pCandidate, "Failed to init DTLS for STUNS srflx candidate, marking invalid. Status: 0x%08x", retStatus);
                                retStatus = STATUS_SUCCESS;
                            }
                            break;
                        }

                        if (pDtlsSession->state == RTC_DTLS_TRANSPORT_STATE_CLOSED || pDtlsSession->state == RTC_DTLS_TRANSPORT_STATE_FAILED) {
                            MARK_STUNS_SRFLX_CANDIDATE_INVALID(DLOGW, pCandidate, "STUNS srflx candidate DTLS handshake failed, marking invalid");
                            break;
                        }

                        if (pDtlsSession->state != RTC_DTLS_TRANSPORT_STATE_CONNECTED) {
                            DLOGV("STUNS srflx candidate DTLS handshake in progress...");
                            break;
                        }

                        DLOGD("STUNS srflx candidate DTLS handshake complete, sending binding request");
                    }

                    if (pIceServer->ipAddresses.ipv4Address.family != KVS_IP_FAMILY_TYPE_NOT_SET &&
                        pCandidate->ipAddress.family == KVS_IP_FAMILY_TYPE_IPV4) {
                        DLOGD("Sending STUN binding request to IPv4 STUN server address.");
                        pStunServerAddr = &pIceServer->ipAddresses.ipv4Address;
                    } else if (pIceServer->ipAddresses.ipv6Address.family != KVS_IP_FAMILY_TYPE_NOT_SET &&
                               pCandidate->ipAddress.family == KVS_IP_FAMILY_TYPE_IPV6) {
                        DLOGD("Sending STUN binding request to IPv6 STUN server address.");
                        pStunServerAddr = &pIceServer->ipAddresses.ipv6Address;
                    }
                    CHK_ERR(pStunServerAddr != NULL, STATUS_INVALID_ARG, "No IP-family-compatible STUN server address found for candidate %s",
                            pCandidate->id);

                    // A re-send keeps the candidate's transaction ID, so a reply to any earlier send still matches (RFC 5389 7.2.1)
                    MEMCPY(pBindingRequest->header.transactionId, pCandidate->srflxTransactionId, STUN_TRANSACTION_ID_LEN);
                    checkSum = COMPUTE_CRC32(pBindingRequest->header.transactionId, ARRAY_SIZE(pBindingRequest->header.transactionId));

                    CHK_STATUS(iceAgentSendStunPacket(pBindingRequest, NULL, 0, pIceAgent, pCandidate, pStunServerAddr));
                    if (pIceAgent->pRtcIceServerDiagnostics[pCandidate->iceServerIndex] != NULL) {
                        // A request and its re-sends are one transaction: count it once, and time it from the first send
                        CHK_STATUS(hashTableContains(pIceAgent->requestTimestampDiagnostics, checkSum, &requestSent));
                        if (!requestSent) {
                            pIceAgent->pRtcIceServerDiagnostics[pCandidate->iceServerIndex]->totalRequestsSent++;
                            CHK_STATUS(hashTableUpsert(pIceAgent->requestTimestampDiagnostics, checkSum, GETTIME()));
                        }
                    }
                    break;

                default:
                    break;
            }
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (pBindingRequest != NULL) {
        freeStunPacket(&pBindingRequest);
    }

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS iceAgentCheckCandidatePairConnection(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    BOOL triggeredCheckQueueEmpty;
    UINT64 data;
    PIceCandidatePair pIceCandidatePair = NULL;
    PDoubleListNode pCurNode = NULL;
    BOOL locked = FALSE;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    // Assuming pIceAgent->candidatePairs is sorted by priority
    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    CHK_STATUS(stackQueueIsEmpty(pIceAgent->triggeredCheckQueue, &triggeredCheckQueueEmpty));
    if (!triggeredCheckQueueEmpty) {
        // if triggeredCheckQueue is not empty, check its candidate pair first
        stackQueueDequeue(pIceAgent->triggeredCheckQueue, &data);
        pIceCandidatePair = (PIceCandidatePair) data;

        CHK_STATUS(iceCandidatePairCheckConnection(pIceAgent->pBindingRequest, pIceAgent, pIceCandidatePair));
    } else {
        CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
        while (pCurNode != NULL) {
            pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
            pCurNode = pCurNode->pNext;

            switch (pIceCandidatePair->state) {
                case ICE_CANDIDATE_PAIR_STATE_WAITING:
                    pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS;
                    // fallthrough
                case ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS:
                    CHK_STATUS(iceCandidatePairCheckConnection(pIceAgent->pBindingRequest, pIceAgent, pIceCandidatePair));
                    break;
                default:
                    break;
            }
        }
    }

CleanUp:
    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS iceAgentSendKeepAliveTimerCallback(UINT32 timerId, UINT64 currentTime, UINT64 customData)
{
    UNUSED_PARAM(timerId);
    STATUS retStatus = STATUS_SUCCESS;
    PIceAgent pIceAgent = (PIceAgent) customData;
    BOOL locked = FALSE;
    PIceCandidatePair pIceCandidatePair = NULL;
    PDoubleListNode pCurNode = NULL;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_SUCCEEDED) {
            pIceCandidatePair->lastDataSentTime = currentTime;
            DLOGV("send keep alive");
            CHK_STATUS(iceAgentSendStunPacket(pIceAgent->pBindingIndication, NULL, 0, pIceAgent, pIceCandidatePair->local,
                                              &pIceCandidatePair->remote->ipAddress));
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    return retStatus;
}

STATUS iceAgentConsentTimerCallback(UINT32 timerId, UINT64 currentTime, UINT64 customData)
{
    STATUS retStatus = STATUS_SUCCESS;
    PIceAgent pIceAgent = (PIceAgent) customData;
    PIceCandidatePair pIceCandidatePair = NULL;
    BOOL locked = FALSE;
    UINT64 period;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    // The peer's answer renews consent both ways; a missed one is not an error, the next check follows. Consent lost,
    // KVS stops sending on the pair (RFC 7675 section 5.1) and fails ICE, like a closed socket. The peer connection reports
    // DISCONNECTED, then FAILED (onIceConnectionStateChange).
    pIceCandidatePair = pIceAgent->pDataSendingIceCandidatePair;
    if (pIceCandidatePair != NULL && pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_SUCCEEDED && pIceAgent->pBindingRequest != NULL) {
        if (currentTime >= pIceAgent->lastConsentTime + KVS_ICE_CONSENT_EXPIRY) {
            DLOGW("No answer to consent checks for %" PRIu64 " s, consent expired",
                  (currentTime - pIceAgent->lastConsentTime) / HUNDREDS_OF_NANOS_IN_A_SECOND);
            pIceAgent->iceAgentStatus = STATUS_ICE_CONSENT_EXPIRED;
            // Sending, keepalives and consent checks all skip a failed pair
            pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_FAILED;
        } else {
            CHK_STATUS(iceCandidatePairCheckConnection(pIceAgent->pBindingRequest, pIceAgent, pIceCandidatePair));
        }
    }

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    // Randomized, so that checks of many sessions do not go out together (RFC 7675 section 5.1)
    period =
        KVS_ICE_CONSENT_CHECK_INTERVAL * (100 - KVS_ICE_CONSENT_CHECK_JITTER_PERCENT + RAND() % (2 * KVS_ICE_CONSENT_CHECK_JITTER_PERCENT + 1)) / 100;
    DLOGD("Next consent check in %" PRIu64 " ms", period / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    CHK_STATUS(timerQueueUpdateTimerPeriod(pIceAgent->timerQueueHandle, (UINT64) pIceAgent, timerId, period));

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    return STATUS_SUCCESS;
}

STATUS iceAgentGatherCandidateTimerCallback(UINT32 timerId, UINT64 currentTime, UINT64 customData)
{
    UNUSED_PARAM(timerId);
    STATUS retStatus = STATUS_SUCCESS;
    IceCandidate newLocalCandidates[KVS_ICE_MAX_NEW_LOCAL_CANDIDATES_TO_REPORT_AT_ONCE];
    UINT32 newLocalCandidateCount = 0;
    PIceAgent pIceAgent = (PIceAgent) customData;
    BOOL locked = FALSE, stopScheduling = FALSE, moreNewLocalCandidates = FALSE;
    PDoubleListNode pCurNode = NULL;
    UINT64 data;
    PIceCandidate pIceCandidate = NULL;
    UINT32 pendingSrflxCandidateCount = 0, pendingCandidateCount = 0, i, totalCandidateCount = 0;
    KvsIpAddress relayAddress;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    MEMSET(newLocalCandidates, 0x00, SIZEOF(newLocalCandidates));
    MEMSET(&relayAddress, 0x00, SIZEOF(KvsIpAddress));
    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pCurNode = pCurNode->pNext;
        pIceCandidate = (PIceCandidate) data;

        totalCandidateCount++;
        if (pIceCandidate->state == ICE_CANDIDATE_STATE_NEW) {
            pendingCandidateCount++;
            if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE) {
                pendingSrflxCandidateCount++;
            } else if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED && pIceCandidate->pTurnConnection != NULL &&
                       turnConnectionGetRelayAddress(pIceCandidate->pTurnConnection, &relayAddress)) {
                /* Check if any relay address has been obtained. */
                CHK_STATUS(updateCandidateAddress(pIceCandidate, &relayAddress));
                CHK_STATUS(createIceCandidatePairs(pIceAgent, pIceCandidate, FALSE));
            }
        }

        // If the candidate has moved to valid state, then we can report it and start creating pairs with
        // srflx candidates.
        else if (pIceCandidate->state == ICE_CANDIDATE_STATE_VALID && !pIceCandidate->reported) {
            if (newLocalCandidateCount < ARRAY_SIZE(newLocalCandidates)) {
                newLocalCandidates[newLocalCandidateCount++] = *pIceCandidate;
                pIceCandidate->reported = TRUE;

                if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE) {
                    CHK_STATUS(createIceCandidatePairs(pIceAgent, pIceCandidate, FALSE));
                }
            } else {
                moreNewLocalCandidates = TRUE;
            }
        }
    }

    /* keep sending binding request if there is still pending srflx candidate */
    if (pendingSrflxCandidateCount > 0) {
        CHK_STATUS(iceAgentSendSrflxCandidateRequest(pIceAgent));
    }
    /* stop scheduling if there is a nominated candidate pair (in cases where the pair does not have relay, which is set via stopGathering flag), if
     * the ICE servers are final and no candidate is pending (relay candidates are created before gathering starts and stay NEW until
     * allocated; servers added later through iceAgentAddIceServers would come too late), or if timeout is reached. */
    if (ATOMIC_LOAD_BOOL(&pIceAgent->stopGathering) ||
        (pIceAgent->kvsRtcConfiguration.iceServersFinal && totalCandidateCount > 0 && pendingCandidateCount == 0) ||
        currentTime >= pIceAgent->candidateGatheringEndTime) {
        if (moreNewLocalCandidates) {
            DLOGD("Deferring candidate gathering completion while there are new local candidates to report.");
        } else {
            DLOGI("Candidate gathering completed.");
            PROFILE_WITH_START_END_TIME_OBJ(pIceAgent->candidateGatheringStartTime, pIceAgent->candidateGatheringProcessEndTime,
                                            pIceAgent->iceAgentProfileDiagnostics.candidateGatheringTime, "Candidate gathering time");
            stopScheduling = TRUE;
            pIceAgent->iceCandidateGatheringTimerTask = MAX_UINT32;
        }
    }

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    /* newLocalCandidateCount is at most ARRAY_SIZE(newLocalCandidates). Candidates not reported in this invocation
     * will be reported in next invocation. */
    for (i = 0; i < newLocalCandidateCount; ++i) {
        CHK_STATUS(iceAgentReportNewLocalCandidate(pIceAgent, &newLocalCandidates[i]));
    }

    if (stopScheduling) {
        ATOMIC_STORE_BOOL(&pIceAgent->candidateGatheringFinished, TRUE);
        /* notify that candidate gathering is finished. */
        if (pIceAgent->iceAgentCallbacks.newLocalCandidateFn != NULL) {
            pIceAgent->iceAgentCallbacks.newLocalCandidateFn(pIceAgent->iceAgentCallbacks.customData, NULL);
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }
    if (stopScheduling) {
        retStatus = STATUS_TIMER_QUEUE_STOP_SCHEDULING;
    }

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    return retStatus;
}

STATUS iceAgentSendCandidateNomination(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;
    BOOL locked = FALSE;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    // do nothing if not controlling
    CHK(pIceAgent->isControlling, retStatus);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    // send packet with USE_CANDIDATE flag if is controlling
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidatePair->nominated) {
            CHK_STATUS(iceCandidatePairCheckConnection(pIceAgent->pBindingRequest, pIceAgent, pIceCandidatePair));
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS iceAgentInitSrflxCandidate(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    UINT64 data;
    PIceServer pIceServer = NULL;
    PIceCandidate pCandidate = NULL, pNewCandidate = NULL;
    UINT32 j, srflxCount = 0;
    BOOL locked = FALSE;
    PIceCandidate srflxCandidates[KVS_ICE_MAX_LOCAL_CANDIDATE_COUNT];
    BOOL noAddressWarned[MAX_ICE_SERVERS_COUNT] = {FALSE};
    PKvsIpAddress pStunServerAddress = NULL;
    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    // Interlock the loop as there could be accessors with the connection
    // listener which is active with just prior adding local candidates.
    // We will create the reflexive candidates and add them to the list
    // in an interlocked fashion but will also store the pointers locally
    // which we will run outside of the locks.
    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pCurNode = pCurNode->pNext;
        pCandidate = (PIceCandidate) data;

        if (pCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_HOST) {
            for (j = 0; j < pIceAgent->iceServersCount; j++) {
                pIceServer = &pIceAgent->iceServers[j];

                if (pCandidate->ipAddress.family == KVS_IP_FAMILY_TYPE_NOT_SET) {
                    DLOGW("Skipping local host candidate %s with unset IP family for srflx candidate generation", pCandidate->id);
                    continue;
                }

                if (pIceServer->isTurn) {
                    continue;
                }

                if (pIceServer->ipAddresses.ipv4Address.family == pCandidate->ipAddress.family ||
                    pIceServer->ipAddresses.ipv6Address.family == pCandidate->ipAddress.family) {
                    CHK((pNewCandidate = (PIceCandidate) MEMCALLOC(1, SIZEOF(IceCandidate))) != NULL, STATUS_NOT_ENOUGH_MEMORY);
                    generateJSONSafeString(pNewCandidate->id, ARRAY_SIZE(pNewCandidate->id));
                    pNewCandidate->isRemote = FALSE;

                    // copy over host candidate's address to open up a new socket at that address.
                    pNewCandidate->ipAddress = pCandidate->ipAddress;
                    pNewCandidate->iceCandidateType = ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE;
                    pNewCandidate->state = ICE_CANDIDATE_STATE_NEW;
                    pNewCandidate->iceServerIndex = j;
                    CHK_STATUS(iceUtilsGenerateTransactionId(pNewCandidate->srflxTransactionId, ARRAY_SIZE(pNewCandidate->srflxTransactionId)));
                    pNewCandidate->foundation = pIceAgent->foundationCounter++; // we dont generate candidates that have the same foundation.
                    pNewCandidate->priority = computeCandidatePriority(pNewCandidate);

                    CHK_STATUS(doubleListInsertItemHead(pIceAgent->localCandidates, (UINT64) pNewCandidate));

                    // Store the pointer so we can start the connection listener outside the locks
                    srflxCandidates[srflxCount++] = pNewCandidate;

                    pNewCandidate = NULL;
                } else if (pIceServer->ipAddresses.ipv4Address.family == KVS_IP_FAMILY_TYPE_NOT_SET &&
                           pIceServer->ipAddresses.ipv6Address.family == KVS_IP_FAMILY_TYPE_NOT_SET) {
                    // The STUN server has no resolved address at all, so no srflx candidate can be gathered from it.
                    // This used to fail silently (#2408) and leave the session with host and relay candidates only.
                    // Warn once per server rather than once per host candidate.
                    if (!noAddressWarned[j]) {
                        noAddressWarned[j] = TRUE;
                        DLOGW("Skipping srflx candidate generation: STUN server %s has no resolved address (family not set)", pIceServer->url);
                    }
                } else {
                    // Expected on dual-stack hosts, e.g. an IPv6 host candidate with an IPv4-only STUN server.
                    DLOGD("Skipping srflx candidate generation for host candidate %s (family %u): STUN server %s has no address of that family",
                          pCandidate->id, (UINT32) pCandidate->ipAddress.family, pIceServer->url);
                }
            }
        }
    }

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    // Create and start the connection listener outside of the locks
    for (j = 0; j < srflxCount; j++) {
        pCandidate = srflxCandidates[j];
        pIceServer = &pIceAgent->iceServers[pCandidate->iceServerIndex];
        if (IS_IPV4_ADDR(&(pCandidate->ipAddress))) {
            DLOGI("Initializing an IPv4 %s srflx candidate (server: %s, transport: %s)...",
                  pIceServer->scheme == ICE_SERVER_SCHEME_STUNS ? "STUNS" : "STUN", pIceServer->url,
                  pIceServer->scheme == ICE_SERVER_SCHEME_STUNS ? "UDP/DTLS" : "UDP");
            pStunServerAddress = &pIceServer->ipAddresses.ipv4Address;
        } else {
            DLOGI("Initializing an IPv6 %s srflx candidate (server: %s, transport: %s)...",
                  pIceServer->scheme == ICE_SERVER_SCHEME_STUNS ? "STUNS" : "STUN", pIceServer->url,
                  pIceServer->scheme == ICE_SERVER_SCHEME_STUNS ? "UDP/DTLS" : "UDP");
            pStunServerAddress = &pIceServer->ipAddresses.ipv6Address;
        }

        CHK(pStunServerAddress != NULL && pStunServerAddress->family != KVS_IP_FAMILY_TYPE_NOT_SET, STATUS_INVALID_ARG);
        CHK_ERR(pIceServer->transport == KVS_SOCKET_PROTOCOL_UDP, STATUS_INVALID_ARG,
                "srflx candidate gathering only supports UDP ICE server transport. Server: %s, transport: %u", pIceServer->url,
                pIceServer->transport);

        // Open up a new socket at host candidate's IP address for server reflex candidate.
        // `stuns:` uses the same UDP socket type as `stun:`, but wraps the exchange in DTLS before the binding request is sent.
        CHK_STATUS(createSocketConnection(pCandidate->ipAddress.family, KVS_SOCKET_PROTOCOL_UDP, &pCandidate->ipAddress,
                                          pIceServer->scheme == ICE_SERVER_SCHEME_STUNS ? pStunServerAddress : NULL, (UINT64) pIceAgent,
                                          incomingDataHandler, pIceAgent->kvsRtcConfiguration.sendBufSize, &pCandidate->pSocketConnection));
        if (pIceServer->scheme == ICE_SERVER_SCHEME_STUNS) {
            UINT32 hostnameLen = (UINT32) STRLEN(pIceServer->url);
            pCandidate->pSocketConnection->hostname = (PCHAR) MEMCALLOC(1, hostnameLen + 1);
            CHK(pCandidate->pSocketConnection->hostname != NULL, STATUS_NOT_ENOUGH_MEMORY);
            STRNCPY(pCandidate->pSocketConnection->hostname, pIceServer->url, hostnameLen);
        }
        ATOMIC_STORE_BOOL(&pCandidate->pSocketConnection->receiveData, TRUE);
        // connectionListener will free the pSocketConnection at the end.
        CHK_STATUS(connectionListenerAddConnection(pIceAgent->pConnectionListener, pCandidate->pSocketConnection));
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    if (pNewCandidate != NULL) {
        SAFE_MEMFREE(pNewCandidate);
    }

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS iceAgentInitRelayCandidates(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 j;
    UINT64 startTime = 0;

    BOOL wasARelayCandidateInitialized = FALSE;

    BOOL isIPv6TurnDisabled = isEnvVarEnabled(DISABLE_IPV6_TURN_ENV_VAR);
    BOOL isIPv4TurnDisabled = isEnvVarEnabled(DISABLE_IPV4_TURN_ENV_VAR);

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    for (j = 0; j < pIceAgent->iceServersCount; j++) {
        if (pIceAgent->iceServers[j].isTurn) {
            DLOGD("Initializing TURN relay candidates for ICE server %u with IPv4 family %u and IPv6 family (if available) %u", j,
                  pIceAgent->iceServers[j].ipAddresses.ipv4Address.family, pIceAgent->iceServers[j].ipAddresses.ipv6Address.family);

            if (!isIPv6TurnDisabled && pIceAgent->iceServers[j].ipAddresses.ipv6Address.family != KVS_IP_FAMILY_TYPE_NOT_SET) {
                if (pIceAgent->iceServers[j].transport == KVS_SOCKET_PROTOCOL_UDP || pIceAgent->iceServers[j].transport == KVS_SOCKET_PROTOCOL_NONE) {
                    DLOGD("Initializing an IPv6 TURN UDP relay candidate...");
                    startTime = GETTIME();
                    if (iceAgentInitRelayCandidate(pIceAgent, j, KVS_SOCKET_PROTOCOL_UDP, KVS_IP_FAMILY_TYPE_IPV6) == STATUS_SUCCESS) {
                        wasARelayCandidateInitialized = TRUE;
                    }
                    DLOGD("Finished initializing an IPv6 TURN UDP relay candidate. Time taken: %" PRIu64 " ms",
                          (GETTIME() - startTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
                }

                if (pIceAgent->iceServers[j].transport == KVS_SOCKET_PROTOCOL_TCP || pIceAgent->iceServers[j].transport == KVS_SOCKET_PROTOCOL_NONE) {
                    DLOGD("Initializing an IPv6 TURN TCP relay candidate...");
                    startTime = GETTIME();
                    if (iceAgentInitRelayCandidate(pIceAgent, j, KVS_SOCKET_PROTOCOL_TCP, KVS_IP_FAMILY_TYPE_IPV6) == STATUS_SUCCESS) {
                        wasARelayCandidateInitialized = TRUE;
                    }
                    DLOGD("Finished initializing an IPv6 TURN TCP relay candidate. Time taken: %" PRIu64 " ms",
                          (GETTIME() - startTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
                }
            }

            if (!isIPv4TurnDisabled && pIceAgent->iceServers[j].ipAddresses.ipv4Address.family != KVS_IP_FAMILY_TYPE_NOT_SET) {
                if (pIceAgent->iceServers[j].transport == KVS_SOCKET_PROTOCOL_UDP || pIceAgent->iceServers[j].transport == KVS_SOCKET_PROTOCOL_NONE) {
                    DLOGD("Initializing an IPv4 TURN UDP relay candidate...");
                    startTime = GETTIME();
                    if (iceAgentInitRelayCandidate(pIceAgent, j, KVS_SOCKET_PROTOCOL_UDP, KVS_IP_FAMILY_TYPE_IPV4) == STATUS_SUCCESS) {
                        wasARelayCandidateInitialized = TRUE;
                    }
                    DLOGD("Finished initializing an IPv4 TURN UDP relay candidate. Time taken: %" PRIu64 " ms",
                          (GETTIME() - startTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
                }

                if (pIceAgent->iceServers[j].transport == KVS_SOCKET_PROTOCOL_TCP || pIceAgent->iceServers[j].transport == KVS_SOCKET_PROTOCOL_NONE) {
                    DLOGD("Initializing an IPv4 TURN TCP relay candidate...");
                    startTime = GETTIME();
                    if (iceAgentInitRelayCandidate(pIceAgent, j, KVS_SOCKET_PROTOCOL_TCP, KVS_IP_FAMILY_TYPE_IPV4) == STATUS_SUCCESS) {
                        wasARelayCandidateInitialized = TRUE;
                    }
                    DLOGD("Finished initializing an IPv4 TURN TCP relay candidate. Time taken: %" PRIu64 " ms",
                          (GETTIME() - startTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
                }
            }

            CHK_ERR(wasARelayCandidateInitialized, STATUS_FAILED_TO_INIT_RELAY_CANDIDATES,
                    "No relay candidate could be initialized for ICE server %u", j);
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS turnStateFailedFn(PSocketConnection pSocketConnection, UINT64 data)
{
    UNUSED_PARAM(pSocketConnection);

    STATUS retStatus = STATUS_SUCCESS;

    PIceCandidate pNewCandidate = (PIceCandidate) data;
    CHK(pNewCandidate != NULL, STATUS_NULL_ARG);
    MUTEX_LOCK(pNewCandidate->pIceAgent->lock);

    if (pNewCandidate->state == ICE_CANDIDATE_STATE_NEW) {
        pNewCandidate->state = ICE_CANDIDATE_STATE_INVALID;
    }

CleanUp:
    MUTEX_UNLOCK(pNewCandidate->pIceAgent->lock);
    return retStatus;
}

STATUS iceAgentInitRelayCandidate(PIceAgent pIceAgent, UINT32 iceServerIndex, KVS_SOCKET_PROTOCOL protocol, KVS_IP_FAMILY_TYPE turnServerIpFamily)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    UINT64 data;
    PIceCandidate pNewCandidate = NULL, pCandidate = NULL;
    BOOL locked = FALSE;
    PTurnConnection pTurnConnection = NULL;
    PKvsIpAddress pTurnServerAddress = NULL;
    BOOL isMatchingTurnFamily = FALSE;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    CHK(turnServerIpFamily != KVS_IP_FAMILY_TYPE_NOT_SET, STATUS_INVALID_ARG);

    /* we dont support TURN on DTLS yet. */
    CHK(protocol != KVS_SOCKET_PROTOCOL_UDP || !pIceAgent->iceServers[iceServerIndex].isSecure, retStatus);
    CHK_WARN(pIceAgent->relayCandidateCount < KVS_ICE_MAX_RELAY_CANDIDATE_COUNT, retStatus,
             "Cannot create more relay candidate because max count of %u is reached", KVS_ICE_MAX_RELAY_CANDIDATE_COUNT);

    CHK((pNewCandidate = (PIceCandidate) MEMCALLOC(1, SIZEOF(IceCandidate))) != NULL, STATUS_NOT_ENOUGH_MEMORY);

    generateJSONSafeString(pNewCandidate->id, ARRAY_SIZE(pNewCandidate->id));
    pNewCandidate->isRemote = FALSE;

    if (turnServerIpFamily == KVS_IP_FAMILY_TYPE_IPV4) {
        pTurnServerAddress = &pIceAgent->iceServers[iceServerIndex].ipAddresses.ipv4Address;
    } else {
        pTurnServerAddress = &pIceAgent->iceServers[iceServerIndex].ipAddresses.ipv6Address;
    }

    // Open up a new socket without binding to any host address. The candidate IP address will later be updated
    // with the correct relay IP address once the Allocation success response is received. Relay candidate's socket is managed
    // by TurnConnection struct.
    CHK_STATUS(createSocketConnection(turnServerIpFamily, protocol, NULL, pTurnServerAddress, (UINT64) pNewCandidate, incomingRelayedDataHandler,
                                      pIceAgent->kvsRtcConfiguration.sendBufSize, &pNewCandidate->pSocketConnection));
    // connectionListener will free the pSocketConnection at the end.
    CHK_STATUS(connectionListenerAddConnection(pIceAgent->pConnectionListener, pNewCandidate->pSocketConnection));

    pNewCandidate->iceCandidateType = ICE_CANDIDATE_TYPE_RELAYED;
    pNewCandidate->state = ICE_CANDIDATE_STATE_NEW;
    pNewCandidate->iceServerIndex = iceServerIndex;
    pNewCandidate->foundation = pIceAgent->foundationCounter++; // we dont generate candidates that have the same foundation.
    pNewCandidate->priority = computeCandidatePriority(pNewCandidate);

    TurnConnectionCallbacks callback = {0};
    callback.customData = (UINT64) pNewCandidate;
    callback.relayAddressAvailableFn = NULL;
    callback.turnStateFailedFn = turnStateFailedFn;

    CHK_STATUS(createTurnConnection(&pIceAgent->iceServers[iceServerIndex], pIceAgent->timerQueueHandle,
                                    TURN_CONNECTION_DATA_TRANSFER_MODE_DATA_CHANNEL, protocol, &callback, pNewCandidate->pSocketConnection,
                                    pIceAgent->pConnectionListener, turnServerIpFamily, &pTurnConnection));
    pNewCandidate->pIceAgent = pIceAgent;
    pNewCandidate->pTurnConnection = pTurnConnection;
    // Propagate the non-routable peer filter policy so turnConnectionAddPeer can honor it.
    pTurnConnection->disableNonRoutablePeersFilterForRelay = pIceAgent->kvsRtcConfiguration.disableNonRoutablePeersFilterForRelay;

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    CHK_STATUS(doubleListInsertItemHead(pIceAgent->localCandidates, (UINT64) pNewCandidate));
    pNewCandidate = NULL;

    /* add existing remote candidates to turn. Need to acquire lock because remoteCandidates can be mutated by
     * iceAgentAddRemoteCandidate calls. */
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->remoteCandidates, &pCurNode));
    while (pCurNode != NULL) {
        CHK_STATUS(doubleListGetNodeData(pCurNode, &data));
        pCurNode = pCurNode->pNext;
        pCandidate = (PIceCandidate) data;

        // Check IP family match and add peer
        isMatchingTurnFamily = (turnServerIpFamily == KVS_IP_FAMILY_TYPE_IPV4 && IS_IPV4_ADDR(&pCandidate->ipAddress)) ||
            (turnServerIpFamily == KVS_IP_FAMILY_TYPE_IPV6 && IS_IPV6_ADDR(&pCandidate->ipAddress));

        if (isMatchingTurnFamily) {
            CHK_STATUS(turnConnectionAddPeer(pTurnConnection, &pCandidate->ipAddress));
        }
    }

    pIceAgent->relayCandidateCount++;

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

    CHK_STATUS(turnConnectionStart(pTurnConnection));

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    SAFE_MEMFREE(pNewCandidate);

    return retStatus;
}

STATUS iceAgentCheckConnectionStateSetup(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 iceCandidatePairCount = 0;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;
    BOOL locked = FALSE;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    CHK_STATUS(doubleListGetNodeCount(pIceAgent->iceCandidatePairs, &iceCandidatePairCount));

    DLOGD("ice candidate pair count %u", iceCandidatePairCount);

    // move all candidate pairs out of frozen state
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_WAITING;
    }

    if (pIceAgent->pBindingRequest != NULL) {
        CHK_STATUS(freeStunPacket(&pIceAgent->pBindingRequest));
    }
    CHK_STATUS(createStunPacket(STUN_PACKET_TYPE_BINDING_REQUEST, NULL, &pIceAgent->pBindingRequest));
    CHK_STATUS(appendStunUsernameAttribute(pIceAgent->pBindingRequest, pIceAgent->combinedUserName));
    CHK_STATUS(appendStunPriorityAttribute(pIceAgent->pBindingRequest, 0));
    CHK_STATUS(appendStunIceControllAttribute(pIceAgent->pBindingRequest,
                                              pIceAgent->isControlling ? STUN_ATTRIBUTE_TYPE_ICE_CONTROLLING : STUN_ATTRIBUTE_TYPE_ICE_CONTROLLED,
                                              pIceAgent->tieBreaker));

    pIceAgent->stateEndTime = GETTIME() + pIceAgent->kvsRtcConfiguration.iceConnectionCheckTimeout;

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS updateCandidateStats(PIceAgent pIceAgent, BOOL isRemote)
{
    STATUS retStatus = STATUS_SUCCESS;
    CHK(pIceAgent != NULL && pIceAgent->pDataSendingIceCandidatePair != NULL, STATUS_NULL_ARG);
    PIceCandidate pIceCandidate = pIceAgent->pDataSendingIceCandidatePair->remote;
    PRtcIceCandidateDiagnostics pRtcIceCandidateDiagnostics = pIceAgent->pRtcSelectedRemoteIceCandidateDiagnostics;
    if (!isRemote) {
        pIceCandidate = pIceAgent->pDataSendingIceCandidatePair->local;
        pRtcIceCandidateDiagnostics = pIceAgent->pRtcSelectedLocalIceCandidateDiagnostics;
        CHK(pRtcIceCandidateDiagnostics != NULL, STATUS_SUCCESS);
        STRNCPY(pRtcIceCandidateDiagnostics->url, STATS_NOT_APPLICABLE_STR, ARRAY_SIZE(pRtcIceCandidateDiagnostics->url));
        // URL and relay protocol are populated only for local candidate by spec.
        // If candidate type is host, there is no URL and is set to N/A
        if (pIceCandidate->iceCandidateType != ICE_CANDIDATE_TYPE_HOST) {
            STRNCPY(pRtcIceCandidateDiagnostics->url, pIceAgent->iceServers[pIceCandidate->iceServerIndex].url,
                    ARRAY_SIZE(pRtcIceCandidateDiagnostics->url));
        }
        // Only if candidate is obtained from TURN server will relay protocol be populated. Else, relay protocol is
        // not applicable.
        STRNCPY(pRtcIceCandidateDiagnostics->relayProtocol, STATS_NOT_APPLICABLE_STR, ARRAY_SIZE(pRtcIceCandidateDiagnostics->relayProtocol));
        if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED && pIceCandidate->pTurnConnection != NULL) {
            switch (pIceCandidate->pTurnConnection->protocol) {
                case KVS_SOCKET_PROTOCOL_UDP:
                    STRNCPY(pRtcIceCandidateDiagnostics->relayProtocol, ICE_TRANSPORT_TYPE_UDP,
                            ARRAY_SIZE(pRtcIceCandidateDiagnostics->relayProtocol));
                    break;
                case KVS_SOCKET_PROTOCOL_TCP:
                    STRNCPY(pRtcIceCandidateDiagnostics->relayProtocol, ICE_TRANSPORT_TYPE_TCP,
                            ARRAY_SIZE(pIceAgent->pRtcSelectedLocalIceCandidateDiagnostics->relayProtocol));
                    break;
                default:
                    MEMSET(pRtcIceCandidateDiagnostics->relayProtocol, 0, SIZEOF(pRtcIceCandidateDiagnostics->relayProtocol));
            }
        }
    }
    CHK(pRtcIceCandidateDiagnostics != NULL, STATUS_SUCCESS);
    getIpAddrStr(&pIceCandidate->ipAddress, pRtcIceCandidateDiagnostics->address, ARRAY_SIZE(pRtcIceCandidateDiagnostics->address));
    pRtcIceCandidateDiagnostics->port = (UINT16) getInt16(pIceCandidate->ipAddress.port);
    pRtcIceCandidateDiagnostics->priority = pIceCandidate->priority;
    STRNCPY(pRtcIceCandidateDiagnostics->candidateType, iceAgentGetCandidateTypeStr(pIceCandidate->iceCandidateType),
            ARRAY_SIZE(pRtcIceCandidateDiagnostics->candidateType));

    STRNCPY(pRtcIceCandidateDiagnostics->protocol, ICE_TRANSPORT_TYPE_UDP, ARRAY_SIZE(pRtcIceCandidateDiagnostics->protocol));
    if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED && pIceAgent->pRtcIceServerDiagnostics[pIceCandidate->iceServerIndex] != NULL) {
        STRNCPY(pRtcIceCandidateDiagnostics->protocol, pIceAgent->pRtcIceServerDiagnostics[pIceCandidate->iceServerIndex]->protocol,
                ARRAY_SIZE(pRtcIceCandidateDiagnostics->protocol));
    }
CleanUp:
    return retStatus;
}
STATUS updateSelectedLocalRemoteCandidateStats(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    CHK(pIceAgent != NULL, STATUS_NULL_ARG);
    // Update local candidate stats
    CHK_STATUS(updateCandidateStats(pIceAgent, FALSE));
    // Update remote candidate stats
    CHK_STATUS(updateCandidateStats(pIceAgent, TRUE));
CleanUp:
    return retStatus;
}

STATUS iceAgentConnectedStateSetup(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    PDoubleListNode pCurNode = NULL;
    PIceCandidatePair pIceCandidatePair = NULL, pLastDataSendingIceCandidatePair = NULL;
    BOOL locked = FALSE;
    SIZE_T expectedRestartState = ICE_AGENT_RESTART_STATE_AWAITING_CONNECTED;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    /* A restart awaiting CONNECTED is complete, including one that began before any pair was selected. A restart that is
     * running now stays RUNNING, and a later session completes it. */
    MUTEX_LOCK(pIceAgent->lock);
    if (ATOMIC_COMPARE_EXCHANGE(&pIceAgent->restartState, &expectedRestartState, ICE_AGENT_RESTART_STATE_NONE)) {
        DLOGI("ICE restart from %s reached CONNECTED after %" PRIu64 " ms", iceAgentRestartTriggerToString(pIceAgent->restartTrigger),
              (GETTIME() - pIceAgent->restartStartTime) / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
    }
    MUTEX_UNLOCK(pIceAgent->lock);

    if (pIceAgent->pDataSendingIceCandidatePair != NULL) {
        MUTEX_LOCK(pIceAgent->lock);
        // Not currently used since no jumps to CleanUp between lock/unlock.
        // locked = TRUE;

        pLastDataSendingIceCandidatePair = pIceAgent->pDataSendingIceCandidatePair;
        pIceAgent->pDataSendingIceCandidatePair = NULL;

        MUTEX_UNLOCK(pIceAgent->lock);
        // Not currently used since no jumps to CleanUp between lock/unlock.
        // locked = FALSE;

        // A send that picked the old pair before it was cleared may still be using its socket.
        iceAgentWaitForSendsInFlight(pIceAgent);

        /* If pDataSendingIceCandidatePair is not NULL, then it must be the data sending pair before ice restart.
         * Free its resource here since not there is a new connected pair to replace it. */
        if (IS_CANN_PAIR_SENDING_FROM_RELAYED(pLastDataSendingIceCandidatePair)) {
            CHK_STATUS(turnConnectionShutdown(pLastDataSendingIceCandidatePair->local->pTurnConnection, KVS_ICE_TURN_CONNECTION_SHUTDOWN_TIMEOUT));
            CHK_STATUS(freeTurnConnection(&pLastDataSendingIceCandidatePair->local->pTurnConnection));

        } else {
            CHK_STATUS(
                connectionListenerRemoveConnection(pIceAgent->pConnectionListener, pLastDataSendingIceCandidatePair->local->pSocketConnection));
            CHK_STATUS(freeSocketConnection(&pLastDataSendingIceCandidatePair->local->pSocketConnection));
        }

        MEMFREE(pLastDataSendingIceCandidatePair->local);
        CHK_STATUS(freeIceCandidatePair(&pLastDataSendingIceCandidatePair));
    }

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    // use the first connected pair as the data sending pair
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_SUCCEEDED && pIceCandidatePair->nominated) {
            pIceAgent->pDataSendingIceCandidatePair = pIceCandidatePair;
            break;
        }
    }

    // schedule sending keep alive
    CHK_STATUS(timerQueueAddTimer(pIceAgent->timerQueueHandle, KVS_ICE_DEFAULT_TIMER_START_DELAY, KVS_ICE_SEND_KEEP_ALIVE_INTERVAL,
                                  iceAgentSendKeepAliveTimerCallback, (UINT64) pIceAgent, &pIceAgent->keepAliveTimerTask));
    if (!pIceAgent->kvsRtcConfiguration.disableIceConsentChecks) {
        pIceAgent->lastConsentTime = GETTIME();
        CHK_STATUS(timerQueueAddTimer(pIceAgent->timerQueueHandle, KVS_ICE_CONSENT_CHECK_INTERVAL, KVS_ICE_CONSENT_CHECK_INTERVAL,
                                      iceAgentConsentTimerCallback, (UINT64) pIceAgent, &pIceAgent->consentTimerTask));
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS iceAgentNominatingStateSetup(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    BOOL locked = FALSE;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    if (pIceAgent->isControlling) {
        CHK_STATUS(iceAgentNominateCandidatePair(pIceAgent));

        if (pIceAgent->pBindingRequest != NULL) {
            CHK_STATUS(freeStunPacket(&pIceAgent->pBindingRequest));
        }
        CHK_STATUS(createStunPacket(STUN_PACKET_TYPE_BINDING_REQUEST, NULL, &pIceAgent->pBindingRequest));
        CHK_STATUS(appendStunUsernameAttribute(pIceAgent->pBindingRequest, pIceAgent->combinedUserName));
        CHK_STATUS(appendStunPriorityAttribute(pIceAgent->pBindingRequest, 0));
        CHK_STATUS(appendStunIceControllAttribute(pIceAgent->pBindingRequest, STUN_ATTRIBUTE_TYPE_ICE_CONTROLLING, pIceAgent->tieBreaker));
        CHK_STATUS(appendStunFlagAttribute(pIceAgent->pBindingRequest, STUN_ATTRIBUTE_TYPE_USE_CANDIDATE));
    }

    pIceAgent->stateEndTime = GETTIME() + pIceAgent->kvsRtcConfiguration.iceCandidateNominationTimeout;

    MUTEX_UNLOCK(pIceAgent->lock);
    locked = FALSE;

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS iceAgentReadyStateSetup(PIceAgent pIceAgent)
{
    STATUS retStatus = STATUS_SUCCESS;
    PIceCandidatePair pNominatedAndValidCandidatePair = NULL;
    CHAR ipAddrStr[KVS_IP_ADDRESS_STRING_BUFFER_LEN];
    PDoubleListNode pCurNode = NULL, pNodeToDelete = NULL;
    PIceCandidatePair pIceCandidatePair = NULL;
    BOOL locked = FALSE;
    PIceCandidate pIceCandidate = NULL;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    CHK_STATUS(timerQueueUpdateTimerPeriod(pIceAgent->timerQueueHandle, (UINT64) pIceAgent, pIceAgent->iceAgentStateTimerTask,
                                           KVS_ICE_STATE_READY_TIMER_POLLING_INTERVAL));

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    // if data sending pair already selected and is nominated, no need to find it again
    if (pIceAgent->pDataSendingIceCandidatePair == NULL) {
        // find nominated pair
        CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
        while (pCurNode != NULL && pNominatedAndValidCandidatePair == NULL) {
            pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
            pCurNode = pCurNode->pNext;
            if (pIceCandidatePair->nominated && pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_SUCCEEDED) {
                pNominatedAndValidCandidatePair = pIceCandidatePair;
                if (pNominatedAndValidCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
                    pNominatedAndValidCandidatePair->pRtcIceCandidatePairDiagnostics->nominated = pIceCandidatePair->nominated;
                }
                break;
            }
        }
        CHK(pNominatedAndValidCandidatePair != NULL, STATUS_ICE_NO_NOMINATED_VALID_CANDIDATE_PAIR_AVAILABLE);
        pIceAgent->pDataSendingIceCandidatePair = pNominatedAndValidCandidatePair;
        // Set to stop gathering
        ATOMIC_STORE_BOOL(&pIceAgent->stopGathering, TRUE);
    }

    CHK_STATUS(getIpAddrStr(&pIceAgent->pDataSendingIceCandidatePair->local->ipAddress, ipAddrStr, ARRAY_SIZE(ipAddrStr)));
    DLOGP("Selected pair %s_%s, local candidate type: %s. remote candidate type: %s. Round trip time %u ms. Local candidate priority: %u, ice "
          "candidate pair priority: %" PRIu64,
          pIceAgent->pDataSendingIceCandidatePair->local->id, pIceAgent->pDataSendingIceCandidatePair->remote->id,
          iceAgentGetCandidateTypeStr(pIceAgent->pDataSendingIceCandidatePair->local->iceCandidateType),
          iceAgentGetCandidateTypeStr(pIceAgent->pDataSendingIceCandidatePair->remote->iceCandidateType),
          pIceAgent->pDataSendingIceCandidatePair->roundTripTime / HUNDREDS_OF_NANOS_IN_A_MILLISECOND,
          pIceAgent->pDataSendingIceCandidatePair->local->priority, pIceAgent->pDataSendingIceCandidatePair->priority);

    CHK_LOG_ERR(updateSelectedLocalRemoteCandidateStats(pIceAgent));

    /* no state timeout for ready state */
    pIceAgent->stateEndTime = INVALID_TIMESTAMP_VALUE;

    /* Peers may nominate more pairs after this one, so detach the unused sockets a bit later
     * (iceAgentFreeUnusedSockets). */
    pIceAgent->unusedSocketsDetachTime = GETTIME() + KVS_ICE_UNUSED_SOCKETS_DETACH_DELAY;

    /* shutdown turn allocations that are not needed. Invalidate not selected local ice candidates. */
    DLOGD("Freeing Turn allocations that are not selected. Total turn allocation count %u", pIceAgent->relayCandidateCount);
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->localCandidates, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidate = (PIceCandidate) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidate != pIceAgent->pDataSendingIceCandidatePair->local) {
            if (pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
                CHK_STATUS(turnConnectionShutdown(pIceCandidate->pTurnConnection, 0));
            }
            pIceCandidate->state = ICE_CANDIDATE_STATE_INVALID;
        }
    }
    CHK_STATUS(iceAgentInvalidateCandidatePair(pIceAgent));

    /* Free not selected ice candidate pairs */
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pNodeToDelete = pCurNode;
        pCurNode = pCurNode->pNext;

        if (pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_FAILED) {
            freeIceCandidatePair(&pIceCandidatePair);
            doubleListDeleteNode(pIceAgent->iceCandidatePairs, pNodeToDelete);
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
        locked = FALSE;
    }

    if (STATUS_FAILED(retStatus)) {
        iceAgentFatalError(pIceAgent, retStatus);
    }

    return retStatus;
}

STATUS iceAgentNominateCandidatePair(PIceAgent pIceAgent)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PIceCandidatePair pNominatedCandidatePair = NULL, pIceCandidatePair = NULL;
    UINT32 iceCandidatePairsCount = FALSE;
    PDoubleListNode pCurNode = NULL;

    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    // Assume holding pIceAgent->lock
    // do nothing if not controlling
    CHK(pIceAgent->isControlling, retStatus);

    DLOGD("Nominating candidate pair");

    CHK_STATUS(doubleListGetNodeCount(pIceAgent->iceCandidatePairs, &iceCandidatePairsCount));
    CHK(iceCandidatePairsCount > 0, STATUS_ICE_CANDIDATE_PAIR_LIST_EMPTY);

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL && pNominatedCandidatePair == NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        // nominate first connected iceCandidatePair. it should have the highest priority since
        // iceCandidatePairs is already sorted by priority.
        if (pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_SUCCEEDED) {
            pNominatedCandidatePair = pIceCandidatePair;
        }
    }

    // should have a nominated pair.
    CHK(pNominatedCandidatePair != NULL, STATUS_ICE_FAILED_TO_NOMINATE_CANDIDATE_PAIR);

    pNominatedCandidatePair->nominated = TRUE;

    // reset transaction id list to ignore future connectivity check response.
    transactionIdStoreClear(pNominatedCandidatePair->pTransactionIdStore);

    // move not nominated candidate pairs to frozen state so the second connectivity check only checks the nominated pair.
    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (!pIceCandidatePair->nominated) {
            pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_FROZEN;
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS iceAgentInvalidateCandidatePair(PIceAgent pIceAgent)
{
    ENTERS();

    STATUS retStatus = STATUS_SUCCESS;
    PIceCandidatePair pIceCandidatePair = NULL;
    PDoubleListNode pCurNode = NULL;

    // Assume holding pIceAgent->lock
    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    CHK_STATUS(doubleListGetHeadNode(pIceAgent->iceCandidatePairs, &pCurNode));
    while (pCurNode != NULL) {
        pIceCandidatePair = (PIceCandidatePair) pCurNode->data;
        pCurNode = pCurNode->pNext;

        if (pIceCandidatePair->local->state != ICE_CANDIDATE_STATE_VALID) {
            pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_FAILED;
        }
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    LEAVES();
    return retStatus;
}

STATUS incomingRelayedDataHandler(UINT64 customData, PSocketConnection pSocketConnection, PBYTE pBuffer, UINT32 bufferLen, PKvsIpAddress pSrc,
                                  PKvsIpAddress pDest)
{
    STATUS retStatus = STATUS_SUCCESS;
    PIceCandidate pRelayedCandidate = (PIceCandidate) customData;
    // this should be more than enough. Usually the number of channel data in each tcp message is around 4
#ifdef PREFER_DYNAMIC_ALLOCS
    // ~16 KB: too large for the small thread stacks of constrained platforms
    PTurnChannelData turnChannelData = NULL;
#else
    TurnChannelData turnChannelData[DEFAULT_TURN_CHANNEL_DATA_BUFFER_SIZE] = {0};
#endif
    UINT32 turnChannelDataCount = DEFAULT_TURN_CHANNEL_DATA_BUFFER_SIZE, i = 0;

    CHK(pRelayedCandidate != NULL && pSocketConnection != NULL, STATUS_NULL_ARG);

#ifdef PREFER_DYNAMIC_ALLOCS
    CHK(NULL != (turnChannelData = (PTurnChannelData) MEMCALLOC(DEFAULT_TURN_CHANNEL_DATA_BUFFER_SIZE, SIZEOF(TurnChannelData))),
        STATUS_NOT_ENOUGH_MEMORY);
#endif

    CHK_STATUS(turnConnectionIncomingDataHandler(pRelayedCandidate->pTurnConnection, pBuffer, bufferLen, pSrc, pDest, turnChannelData,
                                                 &turnChannelDataCount));
    for (i = 0; i < turnChannelDataCount; ++i) {
        incomingDataHandler((UINT64) pRelayedCandidate->pIceAgent, pSocketConnection, turnChannelData[i].data, turnChannelData[i].size,
                            &turnChannelData[i].senderAddr, NULL);
    }

CleanUp:
#ifdef PREFER_DYNAMIC_ALLOCS
    SAFE_MEMFREE(turnChannelData);
#endif
    CHK_LOG_ERR(retStatus);

    return retStatus;
}

STATUS incomingDataHandler(UINT64 customData, PSocketConnection pSocketConnection, PBYTE pBuffer, UINT32 bufferLen, PKvsIpAddress pSrc,
                           PKvsIpAddress pDest)
{
    STATUS retStatus = STATUS_SUCCESS;
    PIceAgent pIceAgent = (PIceAgent) customData;
    PSocketConnection pSocketConnectionToShutdown = NULL;
    BOOL locked = FALSE;
    UINT32 addrLen = 0;
    CHK(pIceAgent != NULL && pSocketConnection != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    locked = TRUE;

    pIceAgent->lastDataReceivedTime = GETTIME();

    // for stun packets, first 8 bytes are 4 byte type and length, then 4 byte magic byte
    if ((bufferLen < 8 || !IS_STUN_PACKET(pBuffer)) && pIceAgent->iceAgentCallbacks.inboundPacketFn != NULL) {
        // release lock early

        MUTEX_UNLOCK(pIceAgent->lock);
        // Not currently used since inboundPacketFn returns VOID. No jumps to CleanUp.
        // locked = FALSE;
        pIceAgent->iceAgentCallbacks.inboundPacketFn(pIceAgent->iceAgentCallbacks.customData, pBuffer, bufferLen);

        MUTEX_LOCK(pIceAgent->lock);
        // Not currently used since inboundPacketFn returns VOID. No jumps to CleanUp.
        // locked = TRUE;
        addrLen = IS_IPV4_ADDR(pSrc) ? IPV4_ADDRESS_LENGTH : IPV6_ADDRESS_LENGTH;
        if (pIceAgent->pDataSendingIceCandidatePair != NULL &&
            pIceAgent->pDataSendingIceCandidatePair->local->pSocketConnection == pSocketConnection &&
            pIceAgent->pDataSendingIceCandidatePair->remote->ipAddress.family == pSrc->family &&
            MEMCMP(pIceAgent->pDataSendingIceCandidatePair->remote->ipAddress.address, pSrc->address, addrLen) == 0 &&
            (pIceAgent->pDataSendingIceCandidatePair->remote->ipAddress.port == pSrc->port)) {
            if (pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
                pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics->lastPacketReceivedTimestamp = GETTIME();
                pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics->bytesReceived += bufferLen;
                pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics
                    ->packetsReceived++; // Since every byte buffer translates to a single RTP packet
            }
        }
    } else {
        if (ATOMIC_LOAD_BOOL(&pIceAgent->processStun)) {
            CHK_STATUS(handleStunPacket(pIceAgent, pBuffer, bufferLen, pSocketConnection, pSrc, pDest, &pSocketConnectionToShutdown));
            MUTEX_UNLOCK(pIceAgent->lock);
            locked = FALSE;
            if (pSocketConnectionToShutdown != NULL) {
                CHK_STATUS(socketConnectionShutdownSecureSession(pSocketConnectionToShutdown));
            }
        }
    }

CleanUp:
    CHK_LOG_ERR(retStatus);
    if (locked) {
        MUTEX_UNLOCK(pIceAgent->lock);
    }

    return retStatus;
}

STATUS iceCandidateSerialize(PIceCandidate pIceCandidate, PCHAR pOutputData, PUINT32 pOutputLength)
{
    STATUS retStatus = STATUS_SUCCESS;
    INT32 amountWritten = 0;

    CHK(pIceCandidate != NULL && pOutputLength != NULL, STATUS_NULL_ARG);

    // TODO FIXME real source of randomness
    if (IS_IPV4_ADDR(&(pIceCandidate->ipAddress))) {
        amountWritten = SNPRINTF(pOutputData, pOutputData == NULL ? 0 : *pOutputLength,
                                 "%" PRIu32 " 1 udp %" PRIu32 " %d.%d.%d.%d %d typ %s raddr 0.0.0.0 rport 0 generation 0 network-cost 999",
                                 pIceCandidate->foundation, pIceCandidate->priority, pIceCandidate->ipAddress.address[0],
                                 pIceCandidate->ipAddress.address[1], pIceCandidate->ipAddress.address[2], pIceCandidate->ipAddress.address[3],
                                 (UINT16) getInt16(pIceCandidate->ipAddress.port), iceAgentGetCandidateTypeStr(pIceCandidate->iceCandidateType));
    } else {
        amountWritten = SNPRINTF(pOutputData, pOutputData == NULL ? 0 : *pOutputLength,
                                 "%" PRIu32 " 1 udp %" PRIu32 " %02X%02X:%02X%02X:%02X%02X:%02X%02X:%02X%02X:%02X%02X:%02X%02X:%02X%02X "
                                 "%d typ %s raddr ::/0 rport 0 generation 0 network-cost 999",
                                 pIceCandidate->foundation, pIceCandidate->priority, pIceCandidate->ipAddress.address[0],
                                 pIceCandidate->ipAddress.address[1], pIceCandidate->ipAddress.address[2], pIceCandidate->ipAddress.address[3],
                                 pIceCandidate->ipAddress.address[4], pIceCandidate->ipAddress.address[5], pIceCandidate->ipAddress.address[6],
                                 pIceCandidate->ipAddress.address[7], pIceCandidate->ipAddress.address[8], pIceCandidate->ipAddress.address[9],
                                 pIceCandidate->ipAddress.address[10], pIceCandidate->ipAddress.address[11], pIceCandidate->ipAddress.address[12],
                                 pIceCandidate->ipAddress.address[13], pIceCandidate->ipAddress.address[14], pIceCandidate->ipAddress.address[15],
                                 (UINT16) getInt16(pIceCandidate->ipAddress.port), iceAgentGetCandidateTypeStr(pIceCandidate->iceCandidateType));
    }

    CHK_WARN(amountWritten > 0, STATUS_INTERNAL_ERROR, "SNPRINTF failed");

    if (pOutputData == NULL) {
        *pOutputLength = ((UINT32) amountWritten) + 1; // +1 for null terminator
    } else {
        // amountWritten doesn't account for null char
        CHK(amountWritten < (INT32) *pOutputLength, STATUS_BUFFER_TOO_SMALL);
    }

CleanUp:

    return retStatus;
}

STATUS iceAgentDeserializeBindingRequest(PBYTE pBuffer, UINT32 bufferLen, PCHAR localUsername, PCHAR localPassword, PStunPacket* ppStunPacket)
{
    STATUS retStatus = STATUS_SUCCESS;
    PCHAR pUsername = NULL;
    UINT16 usernameLen = 0;
    BOOL hasMessageIntegrity = FALSE;
    UINT32 localUsernameLen;

    CHK(pBuffer != NULL && localUsername != NULL && localPassword != NULL && ppStunPacket != NULL, STATUS_NULL_ARG);

    // deserializeStunPacket() only verifies MESSAGE-INTEGRITY when present, so presence and USERNAME are checked here first
    CHK_STATUS(getStunUsernameAndIntegrity(pBuffer, bufferLen, &pUsername, &usernameLen, &hasMessageIntegrity));
    CHK(hasMessageIntegrity, STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND);
    CHK(pUsername != NULL, STATUS_STUN_USERNAME_NOT_FOUND);

    // USERNAME is "<local ufrag>:<remote ufrag>"
    localUsernameLen = (UINT32) STRLEN(localUsername);
    CHK(usernameLen > localUsernameLen && pUsername[localUsernameLen] == ':' && STRNCMP(pUsername, localUsername, localUsernameLen) == 0,
        STATUS_STUN_USERNAME_MISMATCH);

    CHK_STATUS(deserializeStunPacket(pBuffer, bufferLen, (PBYTE) localPassword, (UINT32) STRLEN(localPassword) * SIZEOF(CHAR), ppStunPacket));

CleanUp:

    return retStatus;
}

UINT16 iceAgentGetBindingErrorCode(STATUS status)
{
    switch (status) {
        case STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND:
        case STATUS_STUN_USERNAME_NOT_FOUND:
            return STUN_ERROR_BAD_REQUEST;
        case STATUS_STUN_USERNAME_MISMATCH:
        case STATUS_STUN_MESSAGE_INTEGRITY_MISMATCH:
            return STUN_ERROR_UNAUTHORIZED;
        default:
            return 0;
    }
}

STATUS iceAgentCreateBindingErrorResponse(PBYTE transactionId, UINT16 errorCode, PStunPacket* ppStunResponse)
{
    STATUS retStatus = STATUS_SUCCESS;
    PStunPacket pStunResponse = NULL;

    CHK(transactionId != NULL && ppStunResponse != NULL, STATUS_NULL_ARG);
    CHK(errorCode == STUN_ERROR_BAD_REQUEST || errorCode == STUN_ERROR_UNAUTHORIZED, STATUS_INVALID_ARG);

    CHK_STATUS(createStunPacket(STUN_PACKET_TYPE_BINDING_RESPONSE_ERROR, transactionId, &pStunResponse));
    // The reason phrases RFC 8489 section 14.8 recommends
    CHK_STATUS(appendStunErrorCodeAttribute(pStunResponse, errorCode == STUN_ERROR_BAD_REQUEST ? (PCHAR) "Bad Request" : (PCHAR) "Unauthenticated",
                                            errorCode));

CleanUp:

    if (STATUS_FAILED(retStatus)) {
        freeStunPacket(&pStunResponse);
    }

    if (ppStunResponse != NULL) {
        *ppStunResponse = pStunResponse;
    }

    return retStatus;
}

STATUS iceAgentSendBindingErrorResponse(PIceAgent pIceAgent, PBYTE transactionId, UINT16 errorCode, PSocketConnection pSocketConnection,
                                        PKvsIpAddress pDestAddr)
{
    STATUS retStatus = STATUS_SUCCESS;
    PStunPacket pStunResponse = NULL;
    PIceCandidate pIceCandidate = NULL;

    CHK(pIceAgent != NULL && pSocketConnection != NULL && pDestAddr != NULL, STATUS_NULL_ARG);

    CHK_STATUS(findCandidateWithSocketConnection(pSocketConnection, pIceAgent->localCandidates, &pIceCandidate));
    // After an ICE restart, a socket kept for the selected pair has no local candidate: the request is dropped without a response
    if (pIceCandidate == NULL) {
        DLOGD("No local candidate for the socket, no STUN error response sent");
        CHK(FALSE, retStatus);
    }
    CHK_STATUS(iceAgentCreateBindingErrorResponse(transactionId, errorCode, &pStunResponse));
    // Without MESSAGE-INTEGRITY: the request was not authenticated
    CHK_STATUS(iceAgentSendStunPacket(pStunResponse, NULL, 0, pIceAgent, pIceCandidate, pDestAddr));

CleanUp:

    if (pStunResponse != NULL) {
        freeStunPacket(&pStunResponse);
    }

    return retStatus;
}

STATUS handleStunPacket(PIceAgent pIceAgent, PBYTE pBuffer, UINT32 bufferLen, PSocketConnection pSocketConnection, PKvsIpAddress pSrcAddr,
                        PKvsIpAddress pDestAddr, PSocketConnection* ppSocketConnectionToShutdown)
{
    UNUSED_PARAM(pDestAddr);

    STATUS retStatus = STATUS_SUCCESS;
    PStunPacket pStunPacket = NULL, pStunResponse = NULL;
    PStunAttributeHeader pStunAttr = NULL;
    UINT16 stunPacketType = 0;
    PIceCandidatePair pIceCandidatePair = NULL;
    PStunAttributeAddress pStunAttributeAddress = NULL;
    PStunAttributePriority pStunAttributePriority = NULL;
    UINT32 priority = 0;
    PIceCandidate pIceCandidate = NULL;
    CHAR ipAddrStr[KVS_IP_ADDRESS_STRING_BUFFER_LEN], ipAddrStr2[KVS_IP_ADDRESS_STRING_BUFFER_LEN];
    PCHAR hexStr = NULL;
    UINT32 hexStrLen = 0, checkSum = 0;
    UINT64 requestSentTime = 0;
    UINT64 connectivityCheckRequestsReceived = 0;
    UINT64 connectivityCheckResponsesSent = 0;
    UINT64 connectivityCheckResponsesReceived = 0;
    UINT32 count = 0;
    UINT16 errorCode = 0;

    CHK(ppSocketConnectionToShutdown != NULL, STATUS_NULL_ARG);
    *ppSocketConnectionToShutdown = NULL;

    // need to determine stunPacketType before deserializing because different password should be used depending on the packet type
    stunPacketType = (UINT16) getInt16(*((PUINT16) pBuffer));

    switch (stunPacketType) {
        case STUN_PACKET_TYPE_BINDING_REQUEST:
            connectivityCheckRequestsReceived++;
            retStatus = iceAgentDeserializeBindingRequest(pBuffer, bufferLen, pIceAgent->localUsername, pIceAgent->localPassword, &pStunPacket);
            if (STATUS_FAILED(retStatus) && (errorCode = iceAgentGetBindingErrorCode(retStatus)) != 0) {
                // RFC 8489 section 9.1.3: an unauthenticated request gets an error response, sent back as a success response would be.
                // A USERNAME for another ufrag is expected after an ICE restart, from checks with the previous credentials.
                if (retStatus == STATUS_STUN_USERNAME_MISMATCH) {
                    DLOGD("Binding request for another ufrag rejected with %u", errorCode);
                } else {
                    DLOGW("Binding request rejected with %u (0x%08x)", errorCode, retStatus);
                }
                CHK_LOG_ERR(
                    iceAgentSendBindingErrorResponse(pIceAgent, pBuffer + STUN_PACKET_TRANSACTION_ID_OFFSET, errorCode, pSocketConnection, pSrcAddr));
                CHK(FALSE, STATUS_SUCCESS);
            }
            CHK_STATUS(retStatus);
            CHK_STATUS(createStunPacket(STUN_PACKET_TYPE_BINDING_RESPONSE_SUCCESS, pStunPacket->header.transactionId, &pStunResponse));
            CHK_STATUS(appendStunAddressAttribute(pStunResponse, STUN_ATTRIBUTE_TYPE_XOR_MAPPED_ADDRESS, pSrcAddr));
            CHK_STATUS(appendStunIceControllAttribute(
                pStunResponse, pIceAgent->isControlling ? STUN_ATTRIBUTE_TYPE_ICE_CONTROLLING : STUN_ATTRIBUTE_TYPE_ICE_CONTROLLED,
                pIceAgent->tieBreaker));

            CHK_STATUS(getStunAttribute(pStunPacket, STUN_ATTRIBUTE_TYPE_PRIORITY, (PStunAttributeHeader*) &pStunAttributePriority));
            priority = pStunAttributePriority == NULL ? 0 : pStunAttributePriority->priority;
            CHK_STATUS(iceAgentCheckPeerReflexiveCandidate(pIceAgent, pSrcAddr, priority, TRUE, 0));

            CHK_STATUS(findCandidateWithSocketConnection(pSocketConnection, pIceAgent->localCandidates, &pIceCandidate));
            CHK_WARN(pIceCandidate != NULL, retStatus, "Could not find local candidate to send STUN response");
            CHK_STATUS(iceAgentSendStunPacket(pStunResponse, (PBYTE) pIceAgent->localPassword,
                                              (UINT32) STRLEN(pIceAgent->localPassword) * SIZEOF(CHAR), pIceAgent, pIceCandidate, pSrcAddr));

            connectivityCheckResponsesSent++;
            // return early if there is no candidate pair. This can happen when we get connectivity check from the peer
            // before we receive the answer.
            CHK_STATUS(findIceCandidatePairWithLocalSocketConnectionAndRemoteAddr(pIceAgent, pSocketConnection, pSrcAddr, TRUE, &pIceCandidatePair));
            CHK(pIceCandidatePair != NULL, retStatus);
            DLOGD("Pair binding request! %s %s", pIceCandidatePair->local->id, pIceCandidatePair->remote->id);

            if (!pIceCandidatePair->nominated) {
                CHK_STATUS(getStunAttribute(pStunPacket, STUN_ATTRIBUTE_TYPE_USE_CANDIDATE, &pStunAttr));
                if (pStunAttr != NULL) {
                    DLOGI("received candidate with USE_CANDIDATE flag, local candidate type %s(%s:%s).",
                          iceAgentGetCandidateTypeStr(pIceCandidatePair->local->iceCandidateType), pIceCandidatePair->local->id,
                          pIceCandidatePair->remote->id);
                    pIceCandidatePair->nominated = TRUE;
                }
            }

            // schedule a connectivity check for the pair
            if (pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_FROZEN || pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_WAITING ||
                pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_IN_PROGRESS) {
                CHK_STATUS(stackQueueEnqueue(pIceAgent->triggeredCheckQueue, (UINT64) pIceCandidatePair));
            }

            if (pIceCandidatePair == pIceAgent->pDataSendingIceCandidatePair) {
                if (pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
                    pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics->requestsReceived += connectivityCheckRequestsReceived;
                    pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics->responsesSent += connectivityCheckResponsesSent;
                    pIceAgent->pDataSendingIceCandidatePair->pRtcIceCandidatePairDiagnostics->nominated = pIceCandidatePair->nominated;
                }
            } else {
                DLOGD("going to change the data sending ice candidate pair.");
            }
            break;

        case STUN_PACKET_TYPE_BINDING_RESPONSE_SUCCESS:
            connectivityCheckResponsesReceived++;
            checkSum = COMPUTE_CRC32(pBuffer + STUN_PACKET_TRANSACTION_ID_OFFSET, STUN_TRANSACTION_ID_LEN);
            // check if Binding Response is for finding srflx candidate
            CHK_STATUS(findCandidateWithSocketConnection(pSocketConnection, pIceAgent->localCandidates, &pIceCandidate));
            if (pIceCandidate != NULL && pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE &&
                pIceCandidate->state == ICE_CANDIDATE_STATE_NEW &&
                MEMCMP(pIceCandidate->srflxTransactionId, pBuffer + STUN_PACKET_TRANSACTION_ID_OFFSET, STUN_TRANSACTION_ID_LEN) == 0) {
                CHK_WARN(pIceCandidate->iceServerIndex < pIceAgent->iceServersCount, retStatus,
                         "Invalid ice server index %u for candidate %s. Dropping STUN binding success response", pIceCandidate->iceServerIndex,
                         pIceCandidate->id);

                if (pIceAgent->pRtcIceServerDiagnostics[pIceCandidate->iceServerIndex] != NULL) {
                    // Update round trip time for server reflexive candidate
                    pIceAgent->pRtcIceServerDiagnostics[pIceCandidate->iceServerIndex]->totalResponsesReceived++;
                    // Transaction ID count be same for candidates coming from same interface, which means there would only
                    // be one entry. It is not necessary to update a return sttaus since it is not indicative of a failure
                    if (STATUS_SUCCEEDED(hashTableGet(pIceAgent->requestTimestampDiagnostics, checkSum, &requestSentTime))) {
                        pIceAgent->pRtcIceServerDiagnostics[pIceCandidate->iceServerIndex]->totalRoundTripTime += GETTIME() - requestSentTime;
                        CHK_STATUS(hashTableRemove(pIceAgent->requestTimestampDiagnostics, checkSum));
                        CHK_STATUS(hashTableGetCount(pIceAgent->requestTimestampDiagnostics, &count));
                    }
                }

                CHK_STATUS(deserializeStunPacket(pBuffer, bufferLen, NULL, 0, &pStunPacket));
                CHK_STATUS(getStunAttribute(pStunPacket, STUN_ATTRIBUTE_TYPE_XOR_MAPPED_ADDRESS, &pStunAttr));
                CHK_WARN(pStunAttr != NULL, retStatus, "No mapped address attribute found in STUN binding response. Dropping Packet");

                pStunAttributeAddress = (PStunAttributeAddress) pStunAttr;

                // Update the server reflexive address which later will be picked up by the timer callback
                CHK_STATUS(updateCandidateAddress(pIceCandidate, &pStunAttributeAddress->address));

                if (pIceAgent->iceServers[pIceCandidate->iceServerIndex].scheme == ICE_SERVER_SCHEME_STUNS) {
                    // Shut down the DTLS session after releasing the ICE agent lock to avoid inverting the
                    // timer-queue and ICE-agent lock order during DTLS timer cancellation.
                    *ppSocketConnectionToShutdown = pIceCandidate->pSocketConnection;
                }

                CHK(FALSE, retStatus);
            }

            if (pIceCandidate != NULL && pIceCandidate->iceCandidateType == ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE) {
                CHK_WARN(pIceCandidate->iceServerIndex < pIceAgent->iceServersCount, retStatus,
                         "Invalid ice server index %u for candidate %s. Dropping STUN binding success response", pIceCandidate->iceServerIndex,
                         pIceCandidate->id);
                PKvsIpAddress pIceServerAddress = IS_IPV4_ADDR(pSrcAddr)
                    ? &pIceAgent->iceServers[pIceCandidate->iceServerIndex].ipAddresses.ipv4Address
                    : &pIceAgent->iceServers[pIceCandidate->iceServerIndex].ipAddresses.ipv6Address;

                // The STUN server can still send responses after this srflx candidate has already been resolved. This packet
                // is not a peer ICE success response and does not belong to any candidate pair and thus can ignored.
                if (pIceServerAddress->family != KVS_IP_FAMILY_TYPE_NOT_SET && isSameIpAddress(pSrcAddr, pIceServerAddress, TRUE)) {
                    DLOGD("Ignoring late STUN binding success response from ICE server %s on srflx candidate %s",
                          pIceAgent->iceServers[pIceCandidate->iceServerIndex].url, pIceCandidate->id);
                    CHK(FALSE, retStatus);
                }
            }

            CHK_STATUS(findIceCandidatePairWithLocalSocketConnectionAndRemoteAddr(pIceAgent, pSocketConnection, pSrcAddr, TRUE, &pIceCandidatePair));
            if (pIceCandidatePair == NULL) {
                CHK_STATUS(getIpAddrStr(pSrcAddr, ipAddrStr, ARRAY_SIZE(ipAddrStr)));
                CHK_STATUS(getIpAddrStr(&pSocketConnection->hostIpAddr, ipAddrStr2, ARRAY_SIZE(ipAddrStr2)));
                CHK_WARN(FALSE, retStatus,
                         "Cannot find candidate pair with local candidate %s and remote candidate %s. Dropping STUN binding success response",
                         ipAddrStr2, ipAddrStr);
            }
            DLOGD("Pair binding response! %s %s", pIceCandidatePair->local->id, pIceCandidatePair->remote->id);
            if (hashTableGet(pIceCandidatePair->requestSentTime, checkSum, &requestSentTime) == STATUS_SUCCESS) {
                pIceCandidatePair->roundTripTime = GETTIME() - requestSentTime;
                if (pIceCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
                    pIceCandidatePair->pRtcIceCandidatePairDiagnostics->currentRoundTripTime =
                        (DOUBLE) (pIceCandidatePair->roundTripTime) / HUNDREDS_OF_NANOS_IN_A_SECOND;
                }
                // Consent checks go on all session long: an answered request is forgotten, here once the pair has
                // succeeded, below for the response that makes it succeed
                if (pIceCandidatePair->state == ICE_CANDIDATE_PAIR_STATE_SUCCEEDED) {
                    CHK_STATUS(hashTableRemove(pIceCandidatePair->requestSentTime, checkSum));
                }
            } else {
                DLOGW("Unable to fetch request Timestamp from the hash table. No update to RTT for the pair (error code: 0x%08x)", retStatus);
            }
            CHK_WARN(transactionIdStoreHasId(pIceCandidatePair->pTransactionIdStore, pBuffer + STUN_PACKET_TRANSACTION_ID_OFFSET), retStatus,
                     "Dropping response packet because transaction id does not match");

            // Update round trip time and responses received only for relay candidates.
            if (pIceCandidatePair->local->iceCandidateType == ICE_CANDIDATE_TYPE_RELAYED) {
                if (pIceAgent->pRtcIceServerDiagnostics[pIceCandidatePair->local->iceServerIndex] != NULL) {
                    pIceAgent->pRtcIceServerDiagnostics[pIceCandidatePair->local->iceServerIndex]->totalResponsesReceived++;
                    retStatus = hashTableGet(pIceAgent->requestTimestampDiagnostics, checkSum, &requestSentTime);
                    if (hashTableGet(pIceAgent->requestTimestampDiagnostics, checkSum, &requestSentTime) == STATUS_SUCCESS) {
                        pIceAgent->pRtcIceServerDiagnostics[pIceCandidatePair->local->iceServerIndex]->totalRoundTripTime +=
                            GETTIME() - requestSentTime;
                        CHK_STATUS(hashTableRemove(pIceAgent->requestTimestampDiagnostics, checkSum));
                    }
                }
            } else if (hashTableGet(pIceAgent->requestTimestampDiagnostics, checkSum, &requestSentTime) == STATUS_SUCCESS) {
                // Only relay candidates read it
                CHK_STATUS(hashTableRemove(pIceAgent->requestTimestampDiagnostics, checkSum));
            }
            CHK_STATUS(deserializeStunPacket(pBuffer, bufferLen, (PBYTE) pIceAgent->remotePassword,
                                             (UINT32) STRLEN(pIceAgent->remotePassword) * SIZEOF(CHAR), &pStunPacket));

            // The response is authenticated too (RFC 8445 section 7.3), and discarded without MESSAGE-INTEGRITY (RFC 8489
            // section 9.1.4)
            CHK_STATUS(getStunAttribute(pStunPacket, STUN_ATTRIBUTE_TYPE_MESSAGE_INTEGRITY, &pStunAttr));
            CHK(pStunAttr != NULL, STATUS_STUN_MESSAGE_INTEGRITY_NOT_FOUND);

            // An authenticated answer on the pair in use renews consent
            if (pIceCandidatePair == pIceAgent->pDataSendingIceCandidatePair) {
                pIceAgent->lastConsentTime = GETTIME();
            }

            CHK_STATUS(getStunAttribute(pStunPacket, STUN_ATTRIBUTE_TYPE_XOR_MAPPED_ADDRESS, &pStunAttr));
            CHK_WARN(pStunAttr != NULL, retStatus, "No mapped address attribute found in STUN response. Dropping Packet");

            pStunAttributeAddress = (PStunAttributeAddress) pStunAttr;

            if (pIceCandidatePair->local->iceCandidateType == ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE &&
                pIceCandidatePair->remote->iceCandidateType == ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE &&
                !isSameIpAddress(&pStunAttributeAddress->address, &pIceCandidatePair->local->ipAddress, FALSE)) {
                // this can happen for host and server reflexive candidates. If the peer
                // is in the same subnet, server reflexive candidate's binding response's xor mapped IP address will be
                // the host candidate IP address. In this case we will ignore the packet since the host candidate will
                // be getting its own response for the connection check.
                DLOGD("local candidate IP address does not match with xor mapped address in binding response");

                // we have a peer reflexive local candidate
                CHK_STATUS(iceAgentCheckPeerReflexiveCandidate(pIceAgent, &pStunAttributeAddress->address, pIceCandidatePair->local->priority, FALSE,
                                                               pSocketConnection));
            }

            if (pIceCandidatePair->state != ICE_CANDIDATE_PAIR_STATE_SUCCEEDED) {
                DLOGD("Pair succeeded! %s %s", pIceCandidatePair->local->id, pIceCandidatePair->remote->id);
                pIceCandidatePair->state = ICE_CANDIDATE_PAIR_STATE_SUCCEEDED;
                retStatus = hashTableGet(pIceCandidatePair->requestSentTime, checkSum, &requestSentTime);
                if (hashTableGet(pIceCandidatePair->requestSentTime, checkSum, &requestSentTime) == STATUS_SUCCESS) {
                    pIceCandidatePair->roundTripTime = GETTIME() - requestSentTime;
                    DLOGD("Ice candidate pair %s_%s is connected. Round trip time: %" PRIu64 "ms", pIceCandidatePair->local->id,
                          pIceCandidatePair->remote->id, pIceCandidatePair->roundTripTime / HUNDREDS_OF_NANOS_IN_A_MILLISECOND);
                    if (pIceCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
                        pIceCandidatePair->pRtcIceCandidatePairDiagnostics->totalRoundTripTime +=
                            (DOUBLE) (pIceCandidatePair->roundTripTime) / HUNDREDS_OF_NANOS_IN_A_SECOND;
                    }
                    CHK_STATUS(hashTableRemove(pIceCandidatePair->requestSentTime, checkSum));
                } else {
                    DLOGW("Unable to fetch request Timestamp from the hash table. No update to RTT for the pair (error code: 0x%08x)", retStatus);
                }
            }

            if (pIceCandidatePair->pRtcIceCandidatePairDiagnostics != NULL) {
                pIceCandidatePair->pRtcIceCandidatePairDiagnostics->responsesReceived += connectivityCheckResponsesReceived;
                pIceCandidatePair->pRtcIceCandidatePairDiagnostics->lastResponseTimestamp = GETTIME();
            }
            break;

        case STUN_PACKET_TYPE_BINDING_INDICATION:
            DLOGD("Received STUN binding indication");
            break;

        default:
            if (!IS_STUN_PACKET(pBuffer)) {
                CHK_STATUS(hexEncode(pBuffer, bufferLen, NULL, &hexStrLen));
                hexStr = MEMCALLOC(1, hexStrLen * SIZEOF(CHAR));
                CHK(hexStr != NULL, STATUS_NOT_ENOUGH_MEMORY);
                CHK_STATUS(hexEncode(pBuffer, bufferLen, hexStr, &hexStrLen));
                DLOGW("Dropping unrecognized STUN packet. Packet type: 0x%02x. Packet content: \n\t%s", stunPacketType, hexStr);
                SAFE_MEMFREE(hexStr);
            } else if (STUN_PACKET_IS_TYPE_ERROR(pBuffer)) {
                CHK_STATUS(hexEncode(pBuffer, bufferLen, NULL, &hexStrLen));
                hexStr = MEMCALLOC(1, hexStrLen * SIZEOF(CHAR));
                CHK(hexStr != NULL, STATUS_NOT_ENOUGH_MEMORY);
                CHK_STATUS(hexEncode(pBuffer, bufferLen, hexStr, &hexStrLen));
                DLOGD("Error STUN packet. Packet type: 0x%02x. Packet content: \n\t%s", stunPacketType, hexStr);
                if (stunPacketType == STUN_PACKET_TYPE_BINDING_RESPONSE_ERROR) {
                    CHK_STATUS(
                        findIceCandidatePairWithLocalSocketConnectionAndRemoteAddr(pIceAgent, pSocketConnection, pSrcAddr, TRUE, &pIceCandidatePair));
                    if (pIceCandidatePair == NULL) {
                        CHK_STATUS(getIpAddrStr(pSrcAddr, ipAddrStr, ARRAY_SIZE(ipAddrStr)));
                        CHK_STATUS(getIpAddrStr(&pSocketConnection->hostIpAddr, ipAddrStr2, ARRAY_SIZE(ipAddrStr2)));
                        CHK_WARN(FALSE, retStatus,
                                 "ERROR cannot find candidate pair with local candidate %s and remote candidate %s. Dropping STUN binding error "
                                 "response",
                                 ipAddrStr2, ipAddrStr);
                    }
                    DLOGD("Error binding response! %s %s", pIceCandidatePair->local->id, pIceCandidatePair->remote->id);
                }
                SAFE_MEMFREE(hexStr);
            }
            break;
    }

CleanUp:

    CHK_LOG_ERR(retStatus);

    SAFE_MEMFREE(hexStr);

    if (pStunPacket != NULL) {
        freeStunPacket(&pStunPacket);
    }

    if (pStunResponse != NULL) {
        freeStunPacket(&pStunResponse);
    }

    // TODO send error packet

    return retStatus;
}

STATUS iceAgentCheckPeerReflexiveCandidate(PIceAgent pIceAgent, PKvsIpAddress pIpAddress, UINT32 priority, BOOL isRemote,
                                           PSocketConnection pSocketConnection)
{
    STATUS retStatus = STATUS_SUCCESS;
    PIceCandidate pIceCandidate = NULL, pLocalIceCandidate = NULL;
    BOOL freeIceCandidateOnError = TRUE;
    UINT32 candidateCount;

    // remote candidate dont have socketConnection
    CHK(pIceAgent != NULL && pIpAddress != NULL && (isRemote || pSocketConnection != NULL), STATUS_NULL_ARG);

    if (!isRemote) {
        // local peer reflexive candidate replaces existing local candidate because the peer sees different address
        // for this local candidate.
        CHK_STATUS(findCandidateWithIp(pIpAddress, pIceAgent->localCandidates, &pIceCandidate));
        CHK(pIceCandidate == NULL, retStatus); // return early if duplicated

        findCandidateWithSocketConnection(pSocketConnection, pIceAgent->localCandidates, &pLocalIceCandidate);
        pLocalIceCandidate->iceCandidateType = ICE_CANDIDATE_TYPE_PEER_REFLEXIVE;
        pLocalIceCandidate->ipAddress = *pIpAddress;
        iceAgentLogNewCandidate(pLocalIceCandidate);
        CHK(FALSE, retStatus);
    }

    CHK_STATUS(doubleListGetNodeCount(pIceAgent->remoteCandidates, &candidateCount));
    CHK_WARN(candidateCount < KVS_ICE_MAX_REMOTE_CANDIDATE_COUNT, retStatus,
             "max remote candidate count exceeded"); // return early if limit exceeded
    CHK_STATUS(findCandidateWithIp(pIpAddress, pIceAgent->remoteCandidates, &pIceCandidate));
    CHK(pIceCandidate == NULL, retStatus); // return early if duplicated
    DLOGD("New remote peer reflexive candidate found");

    CHK((pIceCandidate = MEMCALLOC(1, SIZEOF(IceCandidate))) != NULL, STATUS_NOT_ENOUGH_MEMORY);
    generateJSONSafeString(pIceCandidate->id, ARRAY_SIZE(pIceCandidate->id));
    pIceCandidate->isRemote = TRUE;
    pIceCandidate->ipAddress = *pIpAddress;
    pIceCandidate->iceCandidateType = ICE_CANDIDATE_TYPE_PEER_REFLEXIVE;
    pIceCandidate->priority = priority;
    pIceCandidate->state = ICE_CANDIDATE_STATE_VALID;
    pIceCandidate->pSocketConnection = NULL; // remote candidate dont have PSocketConnection

    CHK_STATUS(doubleListInsertItemHead(pIceAgent->remoteCandidates, (UINT64) pIceCandidate));
    freeIceCandidateOnError = FALSE;

    CHK_STATUS(createIceCandidatePairs(pIceAgent, pIceCandidate, isRemote));

    iceAgentLogNewCandidate(pIceCandidate);

CleanUp:

    CHK_LOG_ERR(retStatus);

    if (STATUS_FAILED(retStatus) && freeIceCandidateOnError) {
        MEMFREE(pIceCandidate);
    }

    return retStatus;
}

STATUS iceAgentFatalError(PIceAgent pIceAgent, STATUS errorStatus)
{
    STATUS retStatus = STATUS_SUCCESS;
    CHK(pIceAgent != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    pIceAgent->iceAgentStatus = errorStatus;
    MUTEX_UNLOCK(pIceAgent->lock);

CleanUp:

    return retStatus;
}

STATUS iceAgentGetStatus(PIceAgent pIceAgent, STATUS* pIceAgentStatus)
{
    STATUS retStatus = STATUS_SUCCESS;
    CHK(pIceAgent != NULL && pIceAgentStatus != NULL, STATUS_NULL_ARG);

    MUTEX_LOCK(pIceAgent->lock);
    *pIceAgentStatus = pIceAgent->iceAgentStatus;
    MUTEX_UNLOCK(pIceAgent->lock);

CleanUp:

    return retStatus;
}

VOID iceAgentLogNewCandidate(PIceCandidate pIceCandidate)
{
    CHAR ipAddr[KVS_IP_ADDRESS_STRING_BUFFER_LEN];
    PCHAR protocol = "UNKNOWN";
    KVS_SOCKET_PROTOCOL candidateProtocol = KVS_SOCKET_PROTOCOL_NONE;
    if (pIceCandidate != NULL) {
        getIpAddrStr(&pIceCandidate->ipAddress, ipAddr, ARRAY_SIZE(ipAddr));
        if (!pIceCandidate->isRemote && pIceCandidate->pSocketConnection != NULL) {
            candidateProtocol = pIceCandidate->pSocketConnection->protocol;
        } else {
            candidateProtocol = pIceCandidate->remoteProtocol;
        }
        switch (candidateProtocol) {
            case KVS_SOCKET_PROTOCOL_TCP:
                protocol = ICE_TRANSPORT_TYPE_TCP;
                break;
            case KVS_SOCKET_PROTOCOL_UDP:
                protocol = ICE_TRANSPORT_TYPE_UDP;
                break;
            default:
                break;
        }
        DLOGD("New %s ice candidate discovered. Id: %s. Ip: %s:%u. Type: %s. Protocol: %s.", pIceCandidate->isRemote ? "remote" : "local",
              pIceCandidate->id, ipAddr, (UINT16) getInt16(pIceCandidate->ipAddress.port),
              iceAgentGetCandidateTypeStr(pIceCandidate->iceCandidateType), protocol);
    }
}

STATUS updateCandidateAddress(PIceCandidate pIceCandidate, PKvsIpAddress pIpAddr)
{
    STATUS retStatus = STATUS_SUCCESS;

    CHK(pIceCandidate != NULL && pIpAddr != NULL, STATUS_NULL_ARG);
    CHK(pIceCandidate->iceCandidateType != ICE_CANDIDATE_TYPE_HOST, STATUS_INVALID_ARG);
    CHK(pIceCandidate->state == ICE_CANDIDATE_STATE_NEW, retStatus);

    pIceCandidate->ipAddress = *pIpAddr;
    pIceCandidate->state = ICE_CANDIDATE_STATE_VALID;

CleanUp:

    return retStatus;
}

UINT32 computeCandidatePriority(PIceCandidate pIceCandidate)
{
    UINT32 typePreference = 0, localPreference = 0;

    switch (pIceCandidate->iceCandidateType) {
        case ICE_CANDIDATE_TYPE_HOST:
            typePreference = ICE_PRIORITY_HOST_CANDIDATE_TYPE_PREFERENCE;
            break;
        case ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE:
            typePreference = ICE_PRIORITY_SERVER_REFLEXIVE_CANDIDATE_TYPE_PREFERENCE;
            break;
        case ICE_CANDIDATE_TYPE_PEER_REFLEXIVE:
            typePreference = ICE_PRIORITY_PEER_REFLEXIVE_CANDIDATE_TYPE_PREFERENCE;
            break;
        case ICE_CANDIDATE_TYPE_RELAYED:
            typePreference = ICE_PRIORITY_RELAYED_CANDIDATE_TYPE_PREFERENCE;
            break;
    }

    if (!pIceCandidate->ipAddress.isPointToPoint) {
        localPreference = ICE_PRIORITY_LOCAL_PREFERENCE;
    }

    // Reference: https://tools.ietf.org/html/rfc5245#section-4.1.2.1
    // priority = (2^24)*(type preference) +
    //   (2^8)*(local preference) +
    //   (2^0)*(256 - component ID)
    //
    // Since type preference <= 126 and local preference <= 65535, the maximum possible
    // priority is (2^24) * (126) + (2^8) * (65535) + 255 = 2130706431. So, it's safe
    // to use UINT32 since 2130706431 < 2 ^ 32.
    return (1 << 24) * (typePreference) + (1 << 8) * (localPreference) + 255;
}

UINT64 computeCandidatePairPriority(PIceCandidatePair pIceCandidatePair, BOOL isLocalControlling)
{
    UINT64 controllingAgentCandidatePri = pIceCandidatePair->local->priority;
    UINT64 controlledAgentCandidatePri = pIceCandidatePair->remote->priority;

    // Swap if SDK is used as master peer
    if (!isLocalControlling) {
        controllingAgentCandidatePri = controlledAgentCandidatePri;
        controlledAgentCandidatePri = pIceCandidatePair->local->priority;
    }

    // https://tools.ietf.org/html/rfc5245#appendix-B.5
    return ((UINT64) 1 << 32) * MIN(controlledAgentCandidatePri, controllingAgentCandidatePri) +
        2 * MAX(controlledAgentCandidatePri, controllingAgentCandidatePri) + (controllingAgentCandidatePri > controlledAgentCandidatePri ? 1 : 0);
}

PCHAR iceAgentGetCandidateTypeStr(ICE_CANDIDATE_TYPE candidateType)
{
    switch (candidateType) {
        case ICE_CANDIDATE_TYPE_HOST:
            return SDP_CANDIDATE_TYPE_HOST;
        case ICE_CANDIDATE_TYPE_SERVER_REFLEXIVE:
            return SDP_CANDIDATE_TYPE_SERFLX;
        case ICE_CANDIDATE_TYPE_PEER_REFLEXIVE:
            return SDP_CANDIDATE_TYPE_PRFLX;
        case ICE_CANDIDATE_TYPE_RELAYED:
            return SDP_CANDIDATE_TYPE_RELAY;
    }
    return SDP_CANDIDATE_TYPE_UNKNOWN;
}

UINT64 iceAgentGetCurrentTime(UINT64 customData)
{
    UNUSED_PARAM(customData);
    return GETTIME();
}

STATUS getIceAgentStats(PIceAgent pIceAgent, PKvsIceAgentMetrics pKvsIceAgentMetrics)
{
    STATUS retStatus = STATUS_SUCCESS;
    UINT32 i = 0;
    CHK(pIceAgent != NULL && pKvsIceAgentMetrics != NULL, STATUS_NULL_ARG);
    pKvsIceAgentMetrics->kvsIceAgentStats.localCandidateGatheringTime = pIceAgent->iceAgentProfileDiagnostics.localCandidateGatheringTime;
    pKvsIceAgentMetrics->kvsIceAgentStats.hostCandidateSetUpTime = pIceAgent->iceAgentProfileDiagnostics.hostCandidateSetUpTime;
    pKvsIceAgentMetrics->kvsIceAgentStats.srflxCandidateSetUpTime = pIceAgent->iceAgentProfileDiagnostics.srflxCandidateSetUpTime;
    pKvsIceAgentMetrics->kvsIceAgentStats.relayCandidateSetUpTime = pIceAgent->iceAgentProfileDiagnostics.relayCandidateSetUpTime;
    for (i = 0; i < pIceAgent->iceServersCount; i++) {
        pKvsIceAgentMetrics->kvsIceAgentStats.iceServerParsingTime += pIceAgent->iceAgentProfileDiagnostics.iceServerParsingTime[i];
    }
    pKvsIceAgentMetrics->kvsIceAgentStats.iceCandidatePairNominationTime = pIceAgent->iceAgentProfileDiagnostics.iceCandidatePairNominationTime;
    pKvsIceAgentMetrics->kvsIceAgentStats.candidateGatheringTime = pIceAgent->iceAgentProfileDiagnostics.candidateGatheringTime;
    pKvsIceAgentMetrics->kvsIceAgentStats.iceAgentSetUpTime = pIceAgent->iceAgentProfileDiagnostics.iceAgentSetUpTime;
    pKvsIceAgentMetrics->kvsIceAgentStats.candidateGatheringStartTime = pIceAgent->candidateGatheringStartTime;
    pKvsIceAgentMetrics->kvsIceAgentStats.candidateGatheringEndTime = pIceAgent->candidateGatheringProcessEndTime;
CleanUp:
    return retStatus;
}
