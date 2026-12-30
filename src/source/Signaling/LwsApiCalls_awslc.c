/**
 * AWS-LC only: check that libwebsockets uses the same libssl as the SDK.
 *
 * lwsHttpCallbackRoutine() in LwsApiCalls.c passes the libwebsockets client
 * SSL_CTX to AWS-LC functions (awsLcConfigureTlsGroups). That is only safe when
 * libwebsockets created that SSL_CTX with the same libssl as the SDK. CMake
 * checks a prebuilt libwebsockets when it configures the build, but at run
 * time the loader can still pick another libwebsockets or libssl, for example
 * through LD_LIBRARY_PATH.
 */
#if defined(__linux__) && !defined(_GNU_SOURCE)
// glibc declares dladdr() and Dl_info only with _GNU_SOURCE.
#define _GNU_SOURCE
#endif

#define LOG_CLASS "LwsApiCallsAwsLc"
#include "../Include_i.h"

#include <libwebsockets.h>

#if defined(__linux__) || defined(__APPLE__)
#include <dlfcn.h>
#define KVS_LWS_TLS_LIBRARY_CHECK
#endif

STATUS awsLcCheckLwsTlsLibrary(VOID)
{
    STATUS retStatus = STATUS_SUCCESS;
#ifdef KVS_LWS_TLS_LIBRARY_CHECK
    // dladdr() takes a data pointer, and ISO C does not allow casting a function
    // pointer to one. The unions convert without a cast.
    union {
        struct lws_context* (*pFn)(const struct lws_context_creation_info*);
        PVOID pAddr;
    } lwsCreateContext;
    union {
        STATUS (*pFn)(VOID);
        PVOID pAddr;
    } thisFunction;
    union {
        SSL_CTX* (*pFn)(const SSL_METHOD*);
        PVOID pAddr;
    } sdkSslCtxNew;
    Dl_info lwsInfo, thisInfo, sslInfo;
    PVOID pLwsHandle = NULL, pLwsSslCtxNew = NULL;
    const CHAR *pLwsSslFile = "(no libssl found)", *pSdkSslFile = "(unknown)";

    MEMSET(&lwsCreateContext, 0x00, SIZEOF(lwsCreateContext));
    MEMSET(&thisFunction, 0x00, SIZEOF(thisFunction));
    MEMSET(&sdkSslCtxNew, 0x00, SIZEOF(sdkSslCtxNew));
    lwsCreateContext.pFn = lws_create_context;
    thisFunction.pFn = awsLcCheckLwsTlsLibrary;
    // The SSL_CTX_new the SDK calls. awsLcConfigureTlsGroups() uses the same libssl.
    sdkSslCtxNew.pFn = SSL_CTX_new;

    // Pass when the loader cannot say which file holds libwebsockets.
    CHK(dladdr(lwsCreateContext.pAddr, &lwsInfo) != 0 && lwsInfo.dli_fname != NULL, STATUS_SUCCESS);

    // Pass when libwebsockets is linked into the same file as this code, as in a
    // static build. Its SSL calls then resolve exactly as the SDK's do.
    CHK(dladdr(thisFunction.pAddr, &thisInfo) != 0 && thisInfo.dli_fbase != lwsInfo.dli_fbase, STATUS_SUCCESS);

    // The SSL_CTX_new that libwebsockets uses is the first one among its own
    // dependencies. RTLD_NOLOAD only returns the already loaded file.
    pLwsHandle = dlopen(lwsInfo.dli_fname, RTLD_LAZY | RTLD_NOLOAD);
    CHK(pLwsHandle != NULL, STATUS_SUCCESS);
    pLwsSslCtxNew = dlsym(pLwsHandle, "SSL_CTX_new");

    if (pLwsSslCtxNew != sdkSslCtxNew.pAddr) {
        if (pLwsSslCtxNew != NULL && dladdr(pLwsSslCtxNew, &sslInfo) != 0 && sslInfo.dli_fname != NULL) {
            pLwsSslFile = sslInfo.dli_fname;
        }
        if (dladdr(sdkSslCtxNew.pAddr, &sslInfo) != 0 && sslInfo.dli_fname != NULL) {
            pSdkSslFile = sslInfo.dli_fname;
        }
        DLOGE("AWS-LC TLS LIBRARY MISMATCH: libwebsockets (%s) uses the libssl in %s, but the SDK uses the AWS-LC libssl in %s. "
              "libwebsockets must be built against and load the same AWS-LC as the SDK, so the signaling client refuses to start.",
              lwsInfo.dli_fname, pLwsSslFile, pSdkSslFile);
        CHK(FALSE, STATUS_AWS_LC_TLS_LIBRARY_MISMATCH);
    }

CleanUp:
    if (pLwsHandle != NULL) {
        dlclose(pLwsHandle);
    }
#endif
    return retStatus;
}
