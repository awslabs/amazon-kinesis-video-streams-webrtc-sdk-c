#include "WebRTCClientTestFixture.h"

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

// These tests check the USE_DUAL_STACK_ENDPOINTS_ENV_VAR environment variable itself, so they must set it. setenv() and
// unsetenv() are not thread safe, and SDK threads read the environment: with ENABLE_KVS_THREADPOOL, initKvsWebRtc() starts a
// thread pool task that calls getenv() to resolve the STUN server. So the fixture sets the variable before
// WebRtcClientTestBase::SetUp() calls initKvsWebRtc(), and removes it after WebRtcClientTestBase::TearDown() calls
// deinitKvsWebRtc(). deinitKvsWebRtc() waits for a task that is running. A task that starts later sees that the SDK is
// deinitialized and does not read the environment. Do not change the environment in a test body. Other tests pass the
// mode to the ...ForMode() functions instead.
class DualStackEndpointsTest : public WebRtcClientTestBase {
  protected:
    void SetUp() override
    {
        setDualStackEndpointsEnvVar(TRUE);
        WebRtcClientTestBase::SetUp();
    }

    void TearDown() override
    {
        WebRtcClientTestBase::TearDown();
        setDualStackEndpointsEnvVar(FALSE);
        // Later tests expect legacy mode. A cleanup that leaves the variable on would otherwise go unnoticed.
        EXPECT_EQ(FALSE, isEnvVarEnabled(USE_DUAL_STACK_ENDPOINTS_ENV_VAR));
    }

  private:
    static void setDualStackEndpointsEnvVar(BOOL enabled)
    {
#ifdef _WIN32
        // An empty value removes the variable on Windows.
        _putenv_s(USE_DUAL_STACK_ENDPOINTS_ENV_VAR, enabled ? "ON" : "");
#else
        if (enabled) {
            setenv(USE_DUAL_STACK_ENDPOINTS_ENV_VAR, "ON", 1);
        } else {
            unsetenv(USE_DUAL_STACK_ENDPOINTS_ENV_VAR);
        }
#endif
    }
};

// Tests in other files pass the mode to the ...ForMode() functions. This checks that the public functions read the
// environment variable and pass it on.
TEST_F(DualStackEndpointsTest, publicFunctionsReadTheDualStackEnvVar)
{
    ChannelInfo channelInfo;
    PChannelInfo pChannelInfo = nullptr;
    DualKvsIpAddresses ipAddresses;
    IceServer iceServer;

    EXPECT_EQ(TRUE, isEnvVarEnabled(USE_DUAL_STACK_ENDPOINTS_ENV_VAR));

    MEMSET(&channelInfo, 0, SIZEOF(channelInfo));
    channelInfo.pChannelName = (PCHAR) "TestChannelName";
    channelInfo.pRegion = (PCHAR) "us-gov-east-1";
    EXPECT_EQ(STATUS_SUCCESS, createValidateChannelInfo(&channelInfo, &pChannelInfo));
    ASSERT_NE(nullptr, pChannelInfo);
    EXPECT_STREQ((PCHAR) "https://kinesisvideo-fips.us-gov-east-1.api.aws", pChannelInfo->pControlPlaneUrl);
    freeChannelInfo(&pChannelInfo);

    MEMSET(&ipAddresses, 0, SIZEOF(ipAddresses));
    EXPECT_EQ(
        STATUS_SUCCESS,
        getIpWithHostName((PCHAR) "35-90-63-38_2001-0db8-85a3-0000-0000-8a2e-0370-7334.t-ae7dd61a.kinesisvideo.us-west-2.api.aws", &ipAddresses));
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV4, ipAddresses.ipv4Address.family);
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV6, ipAddresses.ipv6Address.family);

    MEMSET(&iceServer, 0, SIZEOF(iceServer));
    EXPECT_EQ(STATUS_SUCCESS,
              parseIceServer(&iceServer,
                             (PCHAR) "turn:35-90-63-38_2001-0db8-85a3-0000-0000-8a2e-0370-7334.t-ae7dd61a.kinesisvideo.us-west-2.api.aws:443",
                             (PCHAR) "username", (PCHAR) "password"));
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV4, iceServer.ipAddresses.ipv4Address.family);
    EXPECT_EQ(KVS_IP_FAMILY_TYPE_IPV6, iceServer.ipAddresses.ipv6Address.family);
}

TEST_F(DualStackEndpointsTest, connectTwoDualStackPeersWithForcedTurn)
{
    RtcConfiguration configuration;
    PRtcPeerConnection offerPc = NULL, answerPc = NULL;

    ASSERT_EQ(TRUE, mAccessKeyIdSet);

    EXPECT_EQ(TRUE, isEnvVarEnabled(USE_DUAL_STACK_ENDPOINTS_ENV_VAR));

    MEMSET(&configuration, 0x00, SIZEOF(RtcConfiguration));
    configuration.iceTransportPolicy = ICE_TRANSPORT_POLICY_RELAY;

    initializeSignalingClient();
    getIceServers(&configuration);

    EXPECT_EQ(createPeerConnection(&configuration, &offerPc), STATUS_SUCCESS);
    EXPECT_EQ(createPeerConnection(&configuration, &answerPc), STATUS_SUCCESS);

    EXPECT_EQ(connectTwoPeers(offerPc, answerPc), TRUE);

    closePeerConnection(offerPc);
    closePeerConnection(answerPc);

    freePeerConnection(&offerPc);
    freePeerConnection(&answerPc);

    deinitializeSignalingClient();
}



} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com