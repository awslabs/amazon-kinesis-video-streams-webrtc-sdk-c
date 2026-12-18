/*******************************************
DataChannel internal include file
*******************************************/
#ifndef __KINESIS_VIDEO_WEBRTC_CLIENT_PEERCONNECTION_DATACHANNEL__
#define __KINESIS_VIDEO_WEBRTC_CLIENT_PEERCONNECTION_DATACHANNEL__

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define DATA_CHANNEL_PROTOCOL_STR (PCHAR) "SCTP"

typedef struct __KvsDataChannel {
    RtcDataChannel dataChannel;

    PRtcPeerConnection pRtcPeerConnection;
    RtcDataChannelInit rtcDataChannelInit;
    UINT32 channelId;
    UINT64 onMessageCustomData;
    RtcOnMessage onMessage;
    RtcDataChannelStats rtcDataChannelDiagnostics;

    UINT64 onOpenCustomData;
    RtcOnOpen onOpen;
    BOOL openFired; // onOpen delivered (it can be due both from allocateSctp and from dataChannelOnOpen)
    UINT64 onCloseCustomData;
    RtcOnClose onClose;
    BOOL peerClosed; // The peer reset the channel's stream
    BOOL closeFired; // onClose delivered (it can be due both from the peer's close and from dataChannelOnClose)
    // In-band channel whose DATA_CHANNEL_OPEN went out and nothing has come back on its stream yet: its messages
    // go ordered, RFC 8832 section 6
    volatile ATOMIC_BOOL awaitingDcepAck;
    // Closed by the peer: out of pDataChannels, so that its stream id can be reused, and kept until the peer
    // connection is freed, as the application may still hold it
    struct __KvsDataChannel* pNextClosed;
} KvsDataChannel, *PKvsDataChannel;

#ifdef __cplusplus
}
#endif
#endif /* __KINESIS_VIDEO_WEBRTC_CLIENT_PEERCONNECTION_DATACHANNEL__ */
