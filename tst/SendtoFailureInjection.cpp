#include <atomic>
#include <mutex>
#include <set>
#include <string>
#include <utility>

#include "SendtoFailureInjection.h"

#ifdef __linux__
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace com {
namespace amazonaws {
namespace kinesis {
namespace video {
namespace webrtcclient {

namespace {

struct InjectionState {
    // Read without the lock first, so that a send with nothing to inject adds no synchronization for ThreadSanitizer
    std::atomic<bool> active{false};
    std::mutex lock;
    BOOL firstBindingRequests = FALSE;
    INT32 fd = -1;
    INT32 error = 0;
    UINT32 sendsLeft = 0;
    UINT32 failedSends = 0;
    // The socket and destination of each binding request that failed
    std::set<std::pair<INT32, std::string>> failedDestinations;
};

// Never freed, so that a send from an SDK thread during process exit still finds it
InjectionState& injectionState()
{
    static InjectionState* pState = new InjectionState();
    return *pState;
}

VOID startInjection(BOOL firstBindingRequests, INT32 fd, INT32 error, UINT32 count)
{
    InjectionState& state = injectionState();
    std::lock_guard<std::mutex> guard(state.lock);
    state.firstBindingRequests = firstBindingRequests;
    state.fd = fd;
    state.error = error;
    state.sendsLeft = count;
    state.failedSends = 0;
    state.failedDestinations.clear();
    state.active = true;
}

// A STUN header: the Binding request type, then the length, then the magic cookie (RFC 8489 section 5)
BOOL isStunBindingRequest(const BYTE* pBuffer, SIZE_T length)
{
    return length >= STUN_HEADER_LEN && pBuffer[0] == 0x00 && pBuffer[1] == 0x01 && pBuffer[4] == 0x21 && pBuffer[5] == 0x12 && pBuffer[6] == 0xA4 &&
        pBuffer[7] == 0x42;
}

} // namespace

// The errno to fail this send with, or 0 to send it. sendto() below calls it.
INT32 sendtoInjectedError(INT32 fd, const VOID* pBuffer, SIZE_T length, const VOID* pDestination, UINT32 destinationLength)
{
    InjectionState& state = injectionState();

    if (!state.active.load(std::memory_order_relaxed)) {
        return 0;
    }

    std::lock_guard<std::mutex> guard(state.lock);
    if (!state.active) {
        return 0;
    }

    if (state.firstBindingRequests) {
        if (!isStunBindingRequest((const BYTE*) pBuffer, length)) {
            return 0;
        }
        std::string destination((const CHAR*) pDestination, pDestination == NULL ? 0 : destinationLength);
        if (!state.failedDestinations.insert(std::make_pair(fd, destination)).second) {
            return 0;
        }
    } else {
        if (fd != state.fd || state.sendsLeft == 0) {
            return 0;
        }
        state.sendsLeft--;
    }

    state.failedSends++;
    return state.error;
}

SendtoFailureInjection::SendtoFailureInjection(INT32 fd, INT32 error, UINT32 count)
{
    startInjection(FALSE, fd, error, count);
}

SendtoFailureInjection::SendtoFailureInjection(INT32 error)
{
    startInjection(TRUE, -1, error, 0);
}

SendtoFailureInjection::~SendtoFailureInjection()
{
    InjectionState& state = injectionState();
    std::lock_guard<std::mutex> guard(state.lock);
    state.active = false;
}

UINT32 SendtoFailureInjection::failedSends()
{
    InjectionState& state = injectionState();
    std::lock_guard<std::mutex> guard(state.lock);
    return state.failedSends;
}

BOOL SendtoFailureInjection::isSupported()
{
#ifdef __linux__
    return TRUE;
#else
    return FALSE;
#endif
}

} // namespace webrtcclient
} // namespace video
} // namespace kinesis
} // namespace amazonaws
} // namespace com

#ifdef __linux__
// AddressSanitizer and ThreadSanitizer define sendto() too, to check each send. This definition takes the place of theirs,
// so the send goes on through their interceptor when one is linked in, and through the system call otherwise.
extern "C" ssize_t __interceptor_sendto(int fd, const void* pBuffer, size_t length, int flags, const struct sockaddr* pDestination,
                                        socklen_t destinationLength) __attribute__((weak));

extern "C" ssize_t sendto(int fd, const void* pBuffer, size_t length, int flags, const struct sockaddr* pDestination, socklen_t destinationLength)
{
    INT32 error = com::amazonaws::kinesis::video::webrtcclient::sendtoInjectedError(fd, pBuffer, length, pDestination, destinationLength);

    if (error != 0) {
        errno = error;
        return -1;
    }

    if (__interceptor_sendto != NULL) {
        return __interceptor_sendto(fd, pBuffer, length, flags, pDestination, destinationLength);
    }

    return syscall(SYS_sendto, fd, pBuffer, length, flags, pDestination, destinationLength);
}
#endif
