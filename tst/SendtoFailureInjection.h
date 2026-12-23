#pragma once

#include "../src/source/Include_i.h"

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

// While an instance lives, chosen sendto() calls fail with the given errno, to test how the SDK handles send errors.
// On Linux, the test binary defines sendto(), and the SDK library's calls reach it too. Elsewhere no send fails, and
// isSupported() returns FALSE. Use one instance at a time.
class SendtoFailureInjection {
  public:
    // Fails the next count sends on socket fd
    SendtoFailureInjection(INT32 fd, INT32 error, UINT32 count);
    // Fails the first STUN binding request on each socket to each destination
    explicit SendtoFailureInjection(INT32 error);
    ~SendtoFailureInjection();
    SendtoFailureInjection(const SendtoFailureInjection&) = delete;
    SendtoFailureInjection& operator=(const SendtoFailureInjection&) = delete;

    // The number of sends that failed so far
    UINT32 failedSends();

    static BOOL isSupported();
};

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com
