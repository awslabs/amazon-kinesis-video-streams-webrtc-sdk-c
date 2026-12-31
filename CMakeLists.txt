cmake_minimum_required(VERSION 3.6.3)
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake;${CMAKE_MODULE_PATH}")
include(Utilities)
include(CheckIncludeFiles)
include(CheckFunctionExists)

# The version MUST be updated before every release
project(KinesisVideoWebRTCClient VERSION 1.21.0 LANGUAGES C)

# User Flags
option(ADD_MUCLIBC "Add -muclibc c flag" OFF)
option(BUILD_DEPENDENCIES "Whether or not to build depending libraries from source" ON)
option(USE_OPENSSL "Use openssl as crypto library" ON)
option(USE_OPENSSL3 "Build/use OpenSSL 3.x (default: 1.1.1x). Auto-detected when using system OpenSSL 3.x." OFF)
option(USE_MBEDTLS "Use mbedtls as crypto library" OFF)
option(USE_AWS_LC "Use AWS-LC as crypto library. Provides post-quantum TLS 1.3 key exchange (ML-KEM) and, with USE_AWS_LC_FIPS, FIPS 140-3 validated crypto." OFF)
option(USE_AWS_LC_FIPS "Build AWS-LC in FIPS mode (-DFIPS=1). Implies USE_AWS_LC. Requires Go and Perl; Linux-only for static builds." OFF)
set(AWS_LC_GIT_TAG "" CACHE STRING "Override the AWS-LC git tag. Defaults to v5.15.0, or AWS-LC-FIPS-3.1.0 when USE_AWS_LC_FIPS=ON.")
option(AWS_LC_ALLOW_UNVERIFIED_DEPENDENCIES "With USE_AWS_LC=ON, warn instead of failing when CMake cannot read which libssl and libcrypto a prebuilt libwebsockets or libsrtp links." OFF)
option(BUILD_STATIC_LIBS "Build all libraries statically. (This includes third-party libraries.)" OFF)

# Per-dependency build control. Each defaults to BUILD_DEPENDENCIES.
# Override individually to build specific deps from source while using system packages for others.
# Example: 
# cmake .. -DBUILD_DEPENDENCIES=OFF -DBUILD_WEBSOCKETS=ON

option(BUILD_WEBSOCKETS "Build libwebsockets from source" ${BUILD_DEPENDENCIES})
option(BUILD_SRTP "Build libsrtp from source" ${BUILD_DEPENDENCIES})
option(USE_LIBSRTP3 "Build/link against libsrtp 3.x (default: 2.x). Required for mbedTLS 4." OFF)
option(USE_MBEDTLS4 "Build/link against mbedTLS 4.x (default: 3.x). Implies USE_LIBSRTP3." OFF)
option(KVS_TEST_MBEDTLS4_NO_ENTROPY "Test only: build mbedTLS 4 with an external PSA RNG and no entropy module" OFF)
option(KVS_TEST_LWS_NO_FOREIGN_THREAD_POLLFD "Test only: build libwebsockets without its foreign-thread pollfd fallback, as lws v5 does on FreeRTOS and Windows" OFF)
option(BUILD_USRSCTP "Build libusrsctp from source" ${BUILD_DEPENDENCIES})

option(BUILD_OPENSSL_PLATFORM "If buildng OpenSSL what is the target platform" OFF)
option(BUILD_LIBSRTP_HOST_PLATFORM "If buildng LibSRTP what is the current platform" OFF)
option(BUILD_LIBSRTP_DESTINATION_PLATFORM "If buildng LibSRTP what is the destination platform" OFF)
option(BUILD_SAMPLE "Build available samples" ON)
option(ENABLE_DATA_CHANNEL "Enable support for data channel" ON)
option(ENABLE_KVS_THREADPOOL "Enable support for KVS thread pool in signaling" OFF)
option(INSTRUMENTED_ALLOCATORS "Enable memory instrumentation" OFF)
option(ENABLE_AWS_SDK_IN_TESTS "Enable support for compiling AWS SDKs for tests" ON)
option(ENABLE_STATS_CALCULATION_CONTROL "Enable support for runtime control of ice agent stat calculations." OFF)
option(BUILD_OLD_MBEDTLS_VERSION "Use MbedTLS version 2.28.8." OFF)
option(INCREASE_PRECISION_TIMING_LOGS "PROFILE-level timing logs have 2 decimals of milliseconds (otherwise truncated to whole millisecond)" ON)
option(PARALLEL_BUILD "Build dependencies with parallel flag" OFF)
option(PREFER_DYNAMIC_ALLOCS "Prefer dynamic allocations for signalingpayloads and URLs" OFF)

# Tuning
set(MAX_SDP_SESSION_MEDIA_COUNT "5" CACHE STRING "Maximum number of SDP media sections (m= lines). Range: 1-6. Each slot adds ~140 KB to stack-allocated SessionDescription. See docs/SDP_LIMITS.md.")
if (NOT "${MAX_SDP_SESSION_MEDIA_COUNT}" MATCHES "^[0-9]+$")
  message(FATAL_ERROR "MAX_SDP_SESSION_MEDIA_COUNT must be a number, got '${MAX_SDP_SESSION_MEDIA_COUNT}'.")
endif()
if (NOT "${MAX_SDP_SESSION_MEDIA_COUNT}" STREQUAL "5")
  message(STATUS "MAX_SDP_SESSION_MEDIA_COUNT overridden to ${MAX_SDP_SESSION_MEDIA_COUNT} (default: 5)")
endif()
if (MAX_SDP_SESSION_MEDIA_COUNT LESS 1)
  message(FATAL_ERROR "MAX_SDP_SESSION_MEDIA_COUNT=${MAX_SDP_SESSION_MEDIA_COUNT} is below the minimum of 1.")
endif()
if (MAX_SDP_SESSION_MEDIA_COUNT GREATER 6)
  message(FATAL_ERROR "MAX_SDP_SESSION_MEDIA_COUNT=${MAX_SDP_SESSION_MEDIA_COUNT} exceeds the maximum of 6. "
    "The KVS TURN relay hard-limits bandwidth to 5 Mbps, which cannot sustain more than 6 concurrent media streams. "
    "See docs/SDP_LIMITS.md for details.")
endif()

set(MAX_SDP_ATTRIBUTES_COUNT "256" CACHE STRING "Maximum number of a= attributes per SDP section. Range: 32-2048. Each slot adds ~546 bytes to every attribute array in the (heap-allocated) SessionDescription. See docs/SDP_LIMITS.md.")
if (NOT "${MAX_SDP_ATTRIBUTES_COUNT}" MATCHES "^[0-9]+$")
  message(FATAL_ERROR "MAX_SDP_ATTRIBUTES_COUNT must be a number, got '${MAX_SDP_ATTRIBUTES_COUNT}'.")
endif()
if (NOT "${MAX_SDP_ATTRIBUTES_COUNT}" STREQUAL "256")
  message(STATUS "MAX_SDP_ATTRIBUTES_COUNT overridden to ${MAX_SDP_ATTRIBUTES_COUNT} (default: 256)")
endif()
if (MAX_SDP_ATTRIBUTES_COUNT LESS 32)
  message(FATAL_ERROR "MAX_SDP_ATTRIBUTES_COUNT=${MAX_SDP_ATTRIBUTES_COUNT} is below the minimum of 32. See docs/SDP_LIMITS.md for details.")
endif()
if (MAX_SDP_ATTRIBUTES_COUNT GREATER 2048)
  message(FATAL_ERROR "MAX_SDP_ATTRIBUTES_COUNT=${MAX_SDP_ATTRIBUTES_COUNT} exceeds the maximum of 2048. "
    "The parser's attribute counters are 16-bit and each slot is large (~546 bytes x every section); a value this high "
    "indicates a misconfiguration. See docs/SDP_LIMITS.md for details.")
endif()

set(MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES "65536" CACHE STRING "Largest data channel message this side can send in a single message. Range: 2048-262144.")
if (NOT "${MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES}" MATCHES "^[0-9]+$")
  message(FATAL_ERROR "MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES must be a number, got '${MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES}'.")
endif()
if (NOT "${MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES}" STREQUAL "65536")
  message(STATUS "MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES overridden to ${MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES} (default: 65536)")
endif()
if (MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES LESS 2048)
  message(FATAL_ERROR "MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES=${MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES} is below the minimum of 2048.")
endif()
if (MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES GREATER 262144)
  message(FATAL_ERROR "MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES=${MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES} exceeds the maximum of 262144.")
endif()

# Developer Flags
option(BUILD_TEST "Build the testing tree." OFF)
option(BUILD_BENCHMARK "Build the benchmark tree." OFF)
option(CODE_COVERAGE "Enable coverage reporting" OFF)
option(COMPILER_WARNINGS "Enable all compiler warnings." OFF)
option(ADDRESS_SANITIZER "Build with AddressSanitizer." OFF)
option(MEMORY_SANITIZER "Build with MemorySanitizer." OFF)
option(THREAD_SANITIZER "Build with ThreadSanitizer." OFF)
option(UNDEFINED_BEHAVIOR_SANITIZER "Build with UndefinedBehaviorSanitizer." OFF)
option(LINK_PROFILER "Link gperftools profiler" OFF)

if(WIN32)
  set(EXT_PTHREAD_INCLUDE_DIR "" CACHE PATH "Path to the PThread dir")
  set(EXT_PTHREAD_LIBRARIES "" CACHE FILEPATH "Path to PThread libraries")
endif()

if(NOT CMAKE_BUILD_TYPE)
  message(STATUS "Setting CMAKE_BUILD_TYPE to Release by default")
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build." FORCE)
endif()

execute_process(
        COMMAND git rev-parse HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_COMMIT_HASH
        OUTPUT_STRIP_TRAILING_WHITESPACE)

add_definitions(-DSDK_VERSION=\"${GIT_COMMIT_HASH}\")
add_definitions(-DVERSION_STRING=\"${PROJECT_VERSION}\")
add_definitions(-DDETECTED_GIT_HASH)

if(NOT KVS_STACK_SIZE OR KVS_STACK_SIZE STREQUAL "")
  message(STATUS "Stack size is system default stack size")
else()
  string(REGEX MATCH "^[0-9]+$" IS_KVS_STACK_SIZE_A_NUMBER "${KVS_STACK_SIZE}")
  if(IS_KVS_STACK_SIZE_A_NUMBER)
    message(STATUS "Setting default stack size to provided value: ${KVS_STACK_SIZE} bytes")
    set(KVS_DEFAULT_STACK_SIZE ${KVS_STACK_SIZE})
  else()
    message(FATAL_ERROR "KVS_STACK_SIZE must be a numeric value, but got: ${KVS_STACK_SIZE}")
  endif()
endif()

if(NOT "${SIGNALING_SERVICE_WSS_PING_PONG_INTERVAL_IN_SECONDS}" STREQUAL "")
  if(NOT "${SIGNALING_SERVICE_WSS_PING_PONG_INTERVAL_IN_SECONDS}" MATCHES "^[0-9]+$")
    message(FATAL_ERROR "SIGNALING_SERVICE_WSS_PING_PONG_INTERVAL_IN_SECONDS must be a number, got '${SIGNALING_SERVICE_WSS_PING_PONG_INTERVAL_IN_SECONDS}'.")
  endif()
  message(STATUS "Setting the signaling WSS ping interval to ${SIGNALING_SERVICE_WSS_PING_PONG_INTERVAL_IN_SECONDS} seconds")
  add_definitions(-DSIGNALING_SERVICE_WSS_PING_PONG_INTERVAL_IN_SECONDS=${SIGNALING_SERVICE_WSS_PING_PONG_INTERVAL_IN_SECONDS})
endif()

if(NOT KVS_SIGNALING_MESSAGE_LEN OR KVS_SIGNALING_MESSAGE_LEN STREQUAL "")
  message(STATUS "Signaling message buffer using default (MAX_SIGNALING_MESSAGE_LEN = 18750 bytes)")
else()
  string(REGEX MATCH "^[0-9]+$" IS_KVS_SIGNALING_MESSAGE_LEN_A_NUMBER "${KVS_SIGNALING_MESSAGE_LEN}")
  if(IS_KVS_SIGNALING_MESSAGE_LEN_A_NUMBER)
    if(KVS_SIGNALING_MESSAGE_LEN LESS 10000)
      message(FATAL_ERROR "KVS_SIGNALING_MESSAGE_LEN must be at least 10000 bytes, but got: ${KVS_SIGNALING_MESSAGE_LEN}")
    elseif(KVS_SIGNALING_MESSAGE_LEN GREATER 40000)
      message(FATAL_ERROR "KVS_SIGNALING_MESSAGE_LEN must not exceed 40000 bytes, but got: ${KVS_SIGNALING_MESSAGE_LEN}")
    else()
      math(EXPR SDP_DECODED_SIZE "(${KVS_SIGNALING_MESSAGE_LEN} - 1024) * 3 / 4")
      message(STATUS "Setting signaling message buffer to: ${KVS_SIGNALING_MESSAGE_LEN} bytes (decoded SDP limit: ${SDP_DECODED_SIZE} bytes)")
      add_definitions(-DKVS_SIGNALING_MESSAGE_LEN=${KVS_SIGNALING_MESSAGE_LEN})
    endif()
  else()
    message(FATAL_ERROR "KVS_SIGNALING_MESSAGE_LEN must be a positive numeric value, but got: ${KVS_SIGNALING_MESSAGE_LEN}")
  endif()
endif()

if(NOT OPEN_SRC_INSTALL_PREFIX OR OPEN_SRC_INSTALL_PREFIX STREQUAL "")
  set(OPEN_SRC_INSTALL_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/open-source" CACHE PATH "Libraries will be downloaded and built in this directory.")
else()
  set(OPEN_SRC_INSTALL_PREFIX ${OPEN_SRC_INSTALL_PREFIX} CACHE PATH "Libraries will be downloaded and built in this directory.")
endif()

if(NOT WIN32)
CHECK_INCLUDE_FILES(ifaddrs.h       KVSWEBRTC_HAVE_IFADDRS_H)
if(NOT KVSWEBRTC_HAVE_IFADDRS_H)
  message(FATAL_ERROR "Platform should support the ifaddrs interface.")
else()
  add_definitions(-DHAVE_IFADDRS_H=1)
endif()
CHECK_FUNCTION_EXISTS(getifaddrs    KVSWEBRTC_HAVE_GETIFADDRS)
if(NOT KVSWEBRTC_HAVE_GETIFADDRS)
  message(FATAL_ERROR "Platform should support getifaddrs API.")
endif()

# Check for poll.h
CHECK_INCLUDE_FILES(poll.h HAVE_POLL_H)
if (HAVE_POLL_H)
  add_definitions(-DHAVE_POLL_H=1)
endif()

# Check for socketpair availability
CHECK_FUNCTION_EXISTS(socketpair HAVE_SOCKETPAIR)
if (HAVE_SOCKETPAIR)
  add_definitions(-DHAVE_SOCKETPAIR=1)
endif()
endif()

set(CMAKE_MACOSX_RPATH TRUE)
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}" ABSOLUTE)

if (LINK_PROFILER)
  add_link_options("-Wl,--no-as-needed")
endif()


# static settings
if(BUILD_STATIC_LIBS OR WIN32)
  set(LINKAGE STATIC)
  # Force CMake to find static libs
  if(WIN32)
    SET(CMAKE_FIND_LIBRARY_SUFFIXES .lib .a ${CMAKE_FIND_LIBRARY_SUFFIXES})
  else()
    SET(CMAKE_FIND_LIBRARY_SUFFIXES .a ${CMAKE_FIND_LIBRARY_SUFFIXES})
  endif()
else()
  set(LINKAGE SHARED)
endif()

set(KINESIS_VIDEO_WEBRTC_CLIENT_SRC "${CMAKE_CURRENT_SOURCE_DIR}")

if(ADD_MUCLIBC)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -muclibc")
endif()


message(STATUS "Kinesis Video WebRTC Client path is ${KINESIS_VIDEO_WEBRTC_CLIENT_SRC}")
message(STATUS "dependencies install path is ${OPEN_SRC_INSTALL_PREFIX}")

# pass ca cert location to sdk

if(NOT DEFINED KVS_CA_CERT_PATH)
  add_definitions(-DKVS_CA_CERT_PATH="${CMAKE_SOURCE_DIR}/certs/cert.pem")
else()
  add_definitions(-DKVS_CA_CERT_PATH="${KVS_CA_CERT_PATH}")
endif()

add_definitions(-DCMAKE_DETECTED_CACERT_PATH)

if (ENABLE_KVS_THREADPOOL)
  add_definitions(-DENABLE_KVS_THREADPOOL)
endif()

if (ENABLE_STATS_CALCULATION_CONTROL)
  add_definitions(-DENABLE_STATS_CALCULATION_CONTROL)
endif()

if (INCREASE_PRECISION_TIMING_LOGS)
  add_definitions(-DINCREASE_PRECISION_TIMING_LOGS)
endif()

if(USE_MBEDTLS4)
  if(NOT USE_MBEDTLS)
    message(FATAL_ERROR "USE_MBEDTLS4=ON requires USE_MBEDTLS=ON.")
  endif()
  if(BUILD_OLD_MBEDTLS_VERSION)
    message(FATAL_ERROR "USE_MBEDTLS4=ON is incompatible with BUILD_OLD_MBEDTLS_VERSION=ON.")
  endif()
  if(NOT USE_LIBSRTP3)
    message(STATUS "USE_MBEDTLS4=ON implies USE_LIBSRTP3=ON; promoting.")
    set(USE_LIBSRTP3 ON CACHE BOOL "Forced by USE_MBEDTLS4" FORCE)
  endif()
  add_definitions(-DKVS_USE_MBEDTLS4)
endif()

if(KVS_TEST_MBEDTLS4_NO_ENTROPY AND NOT USE_MBEDTLS4)
  message(FATAL_ERROR "KVS_TEST_MBEDTLS4_NO_ENTROPY=ON requires USE_MBEDTLS4=ON.")
endif()

if(KVS_TEST_LWS_NO_FOREIGN_THREAD_POLLFD AND USE_MBEDTLS4)
  message(FATAL_ERROR "KVS_TEST_LWS_NO_FOREIGN_THREAD_POLLFD=ON requires libwebsockets v4.3.10 (USE_MBEDTLS4=OFF).")
endif()

if (USE_LIBSRTP3)
  add_definitions(-DUSE_LIBSRTP3)
endif()

if (PREFER_DYNAMIC_ALLOCS)
  add_definitions(-DPREFER_DYNAMIC_ALLOCS=1)
endif()

# ---------------------------------------------------------------------------
# AWS-LC backend selection
#
# AWS-LC is API-compatible with OpenSSL 1.1.1 (it reports
# OPENSSL_VERSION_NUMBER 0x1010107f and ships include/openssl/*.h), so the SDK
# reuses the existing *_openssl.c crypto implementations verbatim rather than
# forking them. Two defines are therefore emitted together:
#
#   KVS_USE_OPENSSL  - "compile against the OpenSSL API surface". Selects the
#                      *_openssl.c sources and all existing OpenSSL code paths.
#   KVS_USE_AWS_LC   - "that surface is AWS-LC". Gates the additions AWS-LC
#                      uniquely enables: ML-KEM group configuration and FIPS
#                      status reporting.
#
# This is deliberate. Defining KVS_USE_AWS_LC alone would require editing every
# existing `#ifdef KVS_USE_OPENSSL` site across src/ and tst/ and would fork the
# DTLS/TLS implementations, for no benefit: the API is the same. Mutual
# exclusion is enforced at the CMake option level, which is where it matters.
# ---------------------------------------------------------------------------
if(USE_AWS_LC_FIPS AND NOT USE_AWS_LC)
  message(STATUS "USE_AWS_LC_FIPS=ON implies USE_AWS_LC=ON; promoting.")
  set(USE_AWS_LC ON CACHE BOOL "Forced by USE_AWS_LC_FIPS" FORCE)
endif()

if(USE_AWS_LC)
  if(USE_MBEDTLS)
    message(FATAL_ERROR "USE_AWS_LC=ON is mutually exclusive with USE_MBEDTLS=ON.")
  endif()
  # USE_OPENSSL defaults to ON, so treat an AWS-LC request as superseding it
  # instead of failing out of the box. Same pattern as USE_MBEDTLS4 promoting
  # USE_LIBSRTP3 above.
  if(USE_OPENSSL)
    message(STATUS "USE_AWS_LC=ON supersedes USE_OPENSSL; disabling USE_OPENSSL.")
    set(USE_OPENSSL OFF CACHE BOOL "Superseded by USE_AWS_LC" FORCE)
  endif()
  if(USE_OPENSSL3)
    message(FATAL_ERROR "USE_OPENSSL3=ON is meaningless with USE_AWS_LC=ON. AWS-LC presents the OpenSSL 1.1.1 API, not 3.x.")
  endif()

  # FIPS platform constraints, mirrored from AWS-LC's own CMakeLists so the
  # failure surfaces here with an actionable message instead of deep inside the
  # ExternalProject build.
  if(USE_AWS_LC_FIPS)
    if(APPLE AND BUILD_STATIC_LIBS)
      message(FATAL_ERROR
        "AWS-LC static FIPS builds are supported only on Linux. On macOS use a "
        "shared FIPS build (-DBUILD_STATIC_LIBS=OFF) or drop -DUSE_AWS_LC_FIPS=ON.")
    endif()
    if(WIN32 AND BUILD_STATIC_LIBS)
      message(FATAL_ERROR
        "AWS-LC static FIPS builds are supported only on Linux. On Windows use a "
        "shared FIPS build (-DBUILD_STATIC_LIBS=OFF) or drop -DUSE_AWS_LC_FIPS=ON.")
    endif()
    if(ADDRESS_SANITIZER OR MEMORY_SANITIZER)
      message(FATAL_ERROR
        "AWS-LC disables its FIPS integrity check under ASan/MSan, so the build "
        "would not be FIPS-validated. Drop -DUSE_AWS_LC_FIPS=ON for sanitizer builds.")
    endif()
  endif()
endif()

# TRUE when the crypto backend presents the OpenSSL API (real OpenSSL or
# AWS-LC). Dependencies that only distinguish "OpenSSL vs mbedTLS" key off this.
if(USE_OPENSSL OR USE_AWS_LC)
  set(USE_OPENSSL_API ON)
else()
  set(USE_OPENSSL_API OFF)
endif()

if(USE_AWS_LC)
  add_definitions(-DKVS_USE_OPENSSL)
  add_definitions(-DKVS_USE_AWS_LC)
  if(USE_AWS_LC_FIPS)
    add_definitions(-DKVS_USE_AWS_LC_FIPS)
  endif()
elseif(USE_OPENSSL)
  add_definitions(-DKVS_USE_OPENSSL)
elseif(USE_MBEDTLS)
  add_definitions(-DKVS_USE_MBEDTLS)
  # FIXME: there's probably a better way to inject MBEDTLS_USER_CONFIG_FILE flag without mutating the global CMAKE_C_FLAGS and CMAKE_CXX_FLAGS
  if("${CMAKE_C_COMPILER_ID}" MATCHES "Clang")
    message(STATUS "Detected clang")
    set(CMAKE_C_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}/configs -DMBEDTLS_USER_CONFIG_FILE=\"<config_mbedtls.h>\" ${CMAKE_C_FLAGS}")
    set(CMAKE_CXX_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}/configs -DMBEDTLS_USER_CONFIG_FILE=\"<config_mbedtls.h>\" ${CMAKE_CXX_FLAGS}")
  elseif("${CMAKE_C_COMPILER_ID}" MATCHES "GNU")
    message(STATUS "Detected gcc")
    set(CMAKE_C_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}/configs -DMBEDTLS_USER_CONFIG_FILE=\"<config_mbedtls.h>\" ${CMAKE_C_FLAGS}")
    set(CMAKE_CXX_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}/configs -DMBEDTLS_USER_CONFIG_FILE=\"<config_mbedtls.h>\" ${CMAKE_CXX_FLAGS}")
    if(CMAKE_C_COMPILER_VERSION VERSION_GREATER "7.0")
      set(CMAKE_C_FLAGS "-Wno-error=stringop-overflow ${CMAKE_C_FLAGS}")
      set(CMAKE_CXX_FLAGS "-Wno-error=stringop-overflow ${CMAKE_CXX_FLAGS}")
    endif()
  else()
    message(FATAL_ERROR "Detected unsupported compiler: ${CMAKE_C_COMPILER_ID}")
  endif()
endif()


if(BUILD_DEPENDENCIES OR BUILD_WEBSOCKETS OR BUILD_SRTP OR BUILD_USRSCTP)
  if(NOT EXISTS ${OPEN_SRC_INSTALL_PREFIX})
    file(MAKE_DIRECTORY ${OPEN_SRC_INSTALL_PREFIX})
  endif()

  set(ENV{PKG_CONFIG_PATH} "$ENV{PKG_CONFIG_PATH}:${OPEN_SRC_INSTALL_PREFIX}/lib/pkgconfig")
  set(CMAKE_PREFIX_PATH ${CMAKE_PREFIX_PATH} ${OPEN_SRC_INSTALL_PREFIX})

  message(STATUS "Begin building dependencies.")

  set(SSL_OPTIONS USE_OPENSSL USE_MBEDTLS USE_AWS_LC)
  count_true(ENABLED_SSL_OPTION_COUNT ${SSL_OPTIONS})

  if(ENABLED_SSL_OPTION_COUNT GREATER "1")
    message(FATAL_ERROR "Only one of ${SSL_OPTIONS} can be enabled")
  endif()

  if(ENABLED_SSL_OPTION_COUNT EQUAL "0")
    message(FATAL_ERROR "One of ${SSL_OPTIONS} must be enabled")
  endif()

  # OpenSSL/mbedTLS is built from source only when BUILD_DEPENDENCIES is fully ON.
  # When individual deps are selected, system SSL is used.
  if(BUILD_DEPENDENCIES)
    if (USE_OPENSSL)
      set(BUILD_ARGS -DBUILD_STATIC_LIBS=${BUILD_STATIC_LIBS}
                     -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
                     -DBUILD_OPENSSL_PLATFORM=${BUILD_OPENSSL_PLATFORM}
                     -DOPENSSL_EXTRA=${OPENSSL_EXTRA}
                     -DUSE_OPENSSL3=${USE_OPENSSL3})
      build_dependency(openssl ${BUILD_ARGS})
      set(OPENSSL_ROOT_DIR ${OPEN_SRC_INSTALL_PREFIX})
    elseif(USE_AWS_LC)
      set(BUILD_ARGS -DBUILD_STATIC_LIBS=${BUILD_STATIC_LIBS}
                     -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
                     -DUSE_AWS_LC_FIPS=${USE_AWS_LC_FIPS}
                     -DAWS_LC_GIT_TAG=${AWS_LC_GIT_TAG}
                     -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}
                     -DCMAKE_OSX_SYSROOT=${CMAKE_OSX_SYSROOT}
                     -DCMAKE_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}
                     "-DCMAKE_C_FLAGS=${CMAKE_C_FLAGS}")
      build_dependency(awslc ${BUILD_ARGS})
      # AWS-LC installs at the same prefix and with the same names as OpenSSL,
      # so downstream dependency builds that only know about OPENSSL_ROOT_DIR
      # (libwebsockets, libsrtp) work unchanged.
      set(OPENSSL_ROOT_DIR ${OPEN_SRC_INSTALL_PREFIX})
      set(AWSLC_ROOT_DIR ${OPEN_SRC_INSTALL_PREFIX})
    elseif(USE_MBEDTLS)
      set(BUILD_ARGS -DBUILD_STATIC_LIBS=${BUILD_STATIC_LIBS}
                     -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
                     -DBUILD_OLD_MBEDTLS_VERSION=${BUILD_OLD_MBEDTLS_VERSION}
                     -DUSE_MBEDTLS4=${USE_MBEDTLS4}
                     -DKVS_TEST_MBEDTLS4_NO_ENTROPY=${KVS_TEST_MBEDTLS4_NO_ENTROPY}
                      "-DCMAKE_C_FLAGS=${CMAKE_C_FLAGS} -std=c99")
        build_dependency(mbedtls ${BUILD_ARGS})

        # mbedTLS 4 relocated entropy/CTR-DRBG/hash headers under mbedtls/private/
        # and gates their prototypes behind MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS.
        # External consumers (kvsCommonLws, libwebsockets) include the v3 paths
        # unconditionally — drop tiny forwarding shims at the legacy locations.
        if (USE_MBEDTLS4)
          set(MBEDTLS_V3_SHIM_HEADERS entropy ctr_drbg sha256 sha1 sha512 md5)
          set(MBEDTLS_V3_SHIM_DIR ${OPEN_SRC_INSTALL_PREFIX}/include/mbedtls)
          file(MAKE_DIRECTORY ${MBEDTLS_V3_SHIM_DIR})
          foreach(_hdr ${MBEDTLS_V3_SHIM_HEADERS})
            # The <limits.h>/<stdint.h> prelude restores transitive includes
            # that mbedTLS 3.x headers brought in via x509 / asn1 chains;
            # consumers like kvsCommonLws rely on ULONG_MAX being defined
            # after #include <mbedtls/sha256.h>.
            file(WRITE ${MBEDTLS_V3_SHIM_DIR}/${_hdr}.h
"#ifndef KVS_MBEDTLS_V3_SHIM_${_hdr}_H\n\
#define KVS_MBEDTLS_V3_SHIM_${_hdr}_H\n\
#include <limits.h>\n\
#include <stdint.h>\n\
#ifndef MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS\n\
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS\n\
#endif\n\
#include <mbedtls/private/${_hdr}.h>\n\
#endif\n")
          endforeach()
        endif()
    endif()

    if(BUILD_TEST)
      build_dependency(gtest)

      if(ENABLE_AWS_SDK_IN_TESTS)
        build_dependency(awscpp)
      endif()

    endif()

    if(BUILD_BENCHMARK)
      build_dependency(benchmark)
    endif()

    if (LINK_PROFILER)
      build_dependency(gperftools)
    endif()
  endif()

  # Find SSL libraries (needed by libwebsockets build args)
  if (USE_AWS_LC)
    find_package(AWSLC REQUIRED)
    set(OPEN_SRC_INCLUDE_DIRS ${OPEN_SRC_INCLUDE_DIRS} ${AWSLC_INCLUDE_DIR})

    # AWS-LC installs libcrypto.pc / libssl.pc, so pkg-config based dependency
    # builds (libsrtp's autotools path) resolve it exactly as they do OpenSSL.
    set(ENV{PKG_CONFIG_PATH} "${OPEN_SRC_INSTALL_PREFIX}/lib64/pkgconfig:${OPEN_SRC_INSTALL_PREFIX}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
  elseif (USE_OPENSSL)
    find_package(OpenSSL REQUIRED)
    set(OPEN_SRC_INCLUDE_DIRS ${OPEN_SRC_INCLUDE_DIRS} ${OPENSSL_INCLUDE_DIR})

    # Ensure downstream dependency builds (autotools and cmake) can find OpenSSL.
    # OpenSSL 3.x installs to lib64/ on some platforms; we add both lib/ and lib64/
    # pkgconfig paths so pkg-config based builds (e.g. libsrtp) work correctly.
    set(ENV{PKG_CONFIG_PATH} "${OPEN_SRC_INSTALL_PREFIX}/lib64/pkgconfig:${OPEN_SRC_INSTALL_PREFIX}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
  else()
    find_package(MbedTLS REQUIRED)
    set(OPEN_SRC_INCLUDE_DIRS ${OPEN_SRC_INCLUDE_DIRS} ${MBEDTLS_INCLUDE_DIRS})
    string(REPLACE ";" "|" MBEDTLS_LIBRARIES_ALT_SEP "${MBEDTLS_LIBRARIES}")
  endif()

  if(BUILD_WEBSOCKETS)
    message(STATUS "Building libwebsockets from source")
    if(WIN32)
      set(OPENSSL_INCLUDE_DIRS "${OPEN_SRC_INSTALL_PREFIX}/include/")
      if(USE_AWS_LC)
        # AWS-LC's MSVC build emits ssl.lib / crypto.lib, not the libssl.lib /
        # libcrypto.lib that OpenSSL's Perl-driven build produces. Use whatever
        # FindAWSLC actually resolved instead of hardcoding a name.
        set(OPENSSL_CRYPTO_LIBRARY "${AWSLC_CRYPTO_LIBRARY}")
        set(OPENSSL_SSL_LIBRARY "${AWSLC_SSL_LIBRARY}")
      else()
        set(OPENSSL_CRYPTO_LIBRARY "${OPEN_SRC_INSTALL_PREFIX}/lib/libcrypto.lib")
        set(OPENSSL_SSL_LIBRARY "${OPEN_SRC_INSTALL_PREFIX}/lib/libssl.lib")
      endif()
      set(OPENSSL_LIBRARIES ${OPENSSL_SSL_LIBRARY} ${OPENSSL_CRYPTO_LIBRARY})
      string(REPLACE ";" "|" OPENSSL_LIBRARIES_ALT_SEP "${OPENSSL_LIBRARIES}")
      set(BUILD_ARGS -DBUILD_STATIC_LIBS=${BUILD_STATIC_LIBS}
                    -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
                    -DUSE_OPENSSL=${USE_OPENSSL_API}
                    -DUSE_MBEDTLS=${USE_MBEDTLS}
                    -DUSE_MBEDTLS4=${USE_MBEDTLS4}
                    -DLWS_EXT_PTHREAD_INCLUDE_DIR=${EXT_PTHREAD_INCLUDE_DIR}
                    -DLWS_EXT_PTHREAD_LIBRARIES=${EXT_PTHREAD_LIBRARIES}
                    -DLWS_OPENSSL_INCLUDE_DIRS=${OPENSSL_INCLUDE_DIRS}
                    -DLWS_OPENSSL_LIBRARIES=${OPENSSL_LIBRARIES_ALT_SEP}
                    -DKVS_TEST_LWS_NO_FOREIGN_THREAD_POLLFD=${KVS_TEST_LWS_NO_FOREIGN_THREAD_POLLFD}
                    -DCMAKE_C_FLAGS=${CMAKE_C_FLAGS})
    else()
      set(BUILD_ARGS -DBUILD_STATIC_LIBS=${BUILD_STATIC_LIBS}
                    -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
                    -DOPENSSL_DIR=${OPEN_SRC_INSTALL_PREFIX}
                    -DUSE_OPENSSL=${USE_OPENSSL_API}
                    -DUSE_MBEDTLS=${USE_MBEDTLS}
                    -DUSE_MBEDTLS4=${USE_MBEDTLS4}
                    -DLWS_OPENSSL_CRYPTO_LIBRARY=${OPENSSL_CRYPTO_LIBRARY}
                    -DLWS_OPENSSL_SSL_LIBRARY=${OPENSSL_SSL_LIBRARY}
                    -DLWS_OPENSSL_INCLUDE_DIRS=${OPENSSL_INCLUDE_DIR}
                    -DLWS_MBEDTLS_INCLUDE_DIRS=${MBEDTLS_INCLUDE_DIRS}
                    -DLWS_MBEDTLS_LIBRARIES=${MBEDTLS_LIBRARIES_ALT_SEP}
                    -DKVS_TEST_LWS_NO_FOREIGN_THREAD_POLLFD=${KVS_TEST_LWS_NO_FOREIGN_THREAD_POLLFD}
                    -DCMAKE_C_FLAGS=${CMAKE_C_FLAGS})
    endif()
    build_dependency(websockets ${BUILD_ARGS})
  endif()

  if(BUILD_SRTP)
    message(STATUS "Building libsrtp from source (USE_LIBSRTP3=${USE_LIBSRTP3})")
    set(BUILD_ARGS
        -DBUILD_STATIC_LIBS=${BUILD_STATIC_LIBS}
        -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -DOPENSSL_DIR=${OPEN_SRC_INSTALL_PREFIX}
        -DBUILD_LIBSRTP_HOST_PLATFORM=${BUILD_LIBSRTP_HOST_PLATFORM}
        -DBUILD_LIBSRTP_DESTINATION_PLATFORM=${BUILD_LIBSRTP_DESTINATION_PLATFORM}
        -DUSE_OPENSSL=${USE_OPENSSL_API}
        -DUSE_MBEDTLS=${USE_MBEDTLS}
        -DUSE_LIBSRTP3=${USE_LIBSRTP3}
        -DCMAKE_C_FLAGS=${CMAKE_C_FLAGS})
    build_dependency(srtp ${BUILD_ARGS})
  endif()

  if(BUILD_USRSCTP)
    message(STATUS "Building libusrsctp from source")
    set(BUILD_ARGS
        -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -DCMAKE_C_FLAGS=${CMAKE_C_FLAGS})
    build_dependency(usrsctp ${BUILD_ARGS})
  endif()
  message(STATUS "Finished building dependencies.")
endif()

# building kvsCommonLws also builds kvspic
set(BUILD_ARGS
        -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -DBUILD_STATIC=${BUILD_STATIC_LIBS}
        # kvsCommonLws/producer-c only distinguishes OpenSSL from mbedTLS. AWS-LC
        # satisfies its OpenSSL code path unchanged: it uses HMAC()/SHA256() for
        # SigV4, and its CRYPTO_set_locking_callback() block in SslInit.c is
        # additionally gated on OPENSSL_THREADS && SET_SSL_CALLBACKS, neither of
        # which is set here.
        -DUSE_OPENSSL=${USE_OPENSSL_API}
        -DUSE_MBEDTLS=${USE_MBEDTLS}
        -DKVS_DEFAULT_STACK_SIZE=${KVS_DEFAULT_STACK_SIZE}
        -DPRODUCER_C_VERSION_OVERRIDE=${PRODUCER_C_VERSION_OVERRIDE}
        -DPIC_VERSION_OVERRIDE=${PIC_VERSION_OVERRIDE}
        -DPARALLEL_BUILD=${PARALLEL_BUILD}
        -DCMAKE_C_FLAGS=${CMAKE_C_FLAGS})
build_dependency(kvsCommonLws ${BUILD_ARGS})

############# find dependent libraries ############

find_package(Threads)
find_package(PkgConfig REQUIRED)
if (USE_AWS_LC)
  find_package(AWSLC REQUIRED)
  set(OPEN_SRC_INCLUDE_DIRS ${OPEN_SRC_INCLUDE_DIRS} ${AWSLC_INCLUDE_DIR})
elseif (USE_OPENSSL)
  find_package(OpenSSL REQUIRED)
  set(OPEN_SRC_INCLUDE_DIRS ${OPEN_SRC_INCLUDE_DIRS} ${OPENSSL_INCLUDE_DIR})

  # Auto-detect OpenSSL 3.x from system when not already set
  if(NOT USE_OPENSSL3)
    if(OPENSSL_VERSION VERSION_GREATER_EQUAL "3.0.0")
      message(STATUS "Auto-detected system OpenSSL ${OPENSSL_VERSION} (>= 3.0). Enabling USE_OPENSSL3.")
      set(USE_OPENSSL3 ON)
    endif()
  endif()
else()
  find_package(MbedTLS REQUIRED)
  set(OPEN_SRC_INCLUDE_DIRS ${OPEN_SRC_INCLUDE_DIRS} ${MBEDTLS_INCLUDE_DIRS})
endif()

if(USE_LIBSRTP3)
  set(SRTP_LIB_NAME srtp3)
  set(SRTP_PKG_NAME libsrtp3)
else()
  set(SRTP_LIB_NAME srtp2)
  set(SRTP_PKG_NAME libsrtp2)
endif()

if (BUILD_SRTP)
  find_library(SRTP_LIBRARIES ${SRTP_LIB_NAME} REQUIRED PATHS ${OPEN_SRC_INSTALL_PREFIX})

  if (LINK_PROFILER)
    find_library(GPERFTOOLS_MALLOC_LIBRARIES tcmalloc REQUIRED PATHS ${OPEN_SRC_INSTALL_PREFIX})
    find_library(GPERFTOOLS_PROFILER_LIBRARIES profiler REQUIRED PATHS ${OPEN_SRC_INSTALL_PREFIX})
  endif()
else()
  pkg_check_modules(LIBSRTP ${SRTP_PKG_NAME})
  if(NOT LIBSRTP_FOUND)
    message(FATAL_ERROR "${SRTP_PKG_NAME} not found. Install it using system package manager(e.g. 'sudo apt-get install ${SRTP_PKG_NAME}-dev') or enable -DBUILD_SRTP=ON to build from source.")
  endif()
  set(SRTP_LIBRARIES ${LIBSRTP_LIBRARIES})
  if (LINK_PROFILER)
    find_library(GPERFTOOLS_MALLOC_LIBRARIES tcmalloc REQUIRED)
    find_library(GPERFTOOLS_PROFILER_LIBRARIES profiler REQUIRED)
  endif()
endif()

if (WIN32)
  SET(LIBWEBSOCKETS_LIBRARIES "websockets.lib")
elseif(BUILD_WEBSOCKETS)
  pkg_check_modules(LIBWEBSOCKETS REQUIRED libwebsockets)
else()
  pkg_check_modules(LIBWEBSOCKETS libwebsockets)
  if(NOT LIBWEBSOCKETS_FOUND)
    message(FATAL_ERROR "libwebsockets not found. Install it using system package manager (e.g. 'sudo apt-get install libwebsockets-dev') or enable -DBUILD_WEBSOCKETS=ON to build from source.")
  endif()
endif()

# A prebuilt libwebsockets or libsrtp must be built against the same AWS-LC.
# See check_awslc_dependency() in CMake/Utilities.cmake.
if(USE_AWS_LC AND NOT WIN32)
  if(NOT BUILD_WEBSOCKETS)
    check_awslc_dependency(libwebsockets LIBWEBSOCKETS websockets BUILD_WEBSOCKETS ssl)
  endif()
  if(NOT BUILD_SRTP)
    check_awslc_dependency(${SRTP_PKG_NAME} LIBSRTP ${SRTP_LIB_NAME} BUILD_SRTP crypto)
  endif()
endif()

# usrsctp dont support pkgconfig yet
if (BUILD_USRSCTP)
  find_library(
    Usrsctp
    NAMES ${USRSCTP_LIBNAME} usrsctp REQUIRED
    PATHS ${OPEN_SRC_INSTALL_PREFIX}/lib ${OPEN_SRC_INSTALL_PREFIX}/lib64)
else()
  find_library(Usrsctp NAMES usrsctp)
  if(NOT Usrsctp)
    message(FATAL_ERROR "libusrsctp not found. Install it using system package manager(e.g. 'sudo apt-get install libusrsctp-dev') or enable -DBUILD_USRSCTP=ON to build from source.")
  endif()
  find_path(USRSCTP_INCLUDE_DIRS usrsctp.h)
  if(NOT USRSCTP_INCLUDE_DIRS)
    message(FATAL_ERROR "usrsctp.h not found. Install libusrsctp-dev or enable -DBUILD_USRSCTP=ON to build from source.")
  endif()
endif()

set(OPEN_SRC_INCLUDE_DIRS ${OPEN_SRC_INCLUDE_DIRS} ${LIBSRTP_INCLUDE_DIRS}
                          ${USRSCTP_INCLUDE_DIRS} ${CURL_INCLUDE_DIRS} ${LIBWEBSOCKETS_INCLUDE_DIRS})

link_directories(${LIBSRTP_LIBRARY_DIRS})
link_directories(${LIBWEBSOCKETS_LIBRARY_DIRS})
link_directories(${OPEN_SRC_INSTALL_PREFIX}/lib)

if(EXISTS ${OPEN_SRC_INSTALL_PREFIX}/lib64)
  link_directories(${OPEN_SRC_INSTALL_PREFIX}/lib64)
endif()
############# find dependent libraries end ############

if("${CMAKE_C_COMPILER_ID}" MATCHES "GNU|Clang")
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fPIC")

  if(CODE_COVERAGE)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O0 -g -fprofile-arcs -ftest-coverage")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} --coverage")
  endif()

  if(ADDRESS_SANITIZER)
    enableSanitizer("address")
  endif()
  if(MEMORY_SANITIZER)
    enableSanitizer("memory")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fsanitize-memory-track-origins")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize-memory-track-origins")
  endif()
  if(THREAD_SANITIZER)
    enableSanitizer("thread")
  endif()
  if(UNDEFINED_BEHAVIOR_SANITIZER)
    enableSanitizer("undefined")
  endif()
endif()

# Uncomment below line for debug heap
# add_definitions(-DHEAP_DEBUG)

# Uncomment below to add thread id in log
# add_definitions(-DENABLE_LOG_THREAD_ID)

# Uncomment below line for very verbose logging
# add_definitions(-DLOG_STREAMING)

if (NOT "${MAX_SDP_SESSION_MEDIA_COUNT}" STREQUAL "5")
  add_definitions(-DMAX_SDP_SESSION_MEDIA_COUNT=${MAX_SDP_SESSION_MEDIA_COUNT})
endif()

if (NOT "${MAX_SDP_ATTRIBUTES_COUNT}" STREQUAL "256")
  add_definitions(-DMAX_SDP_ATTRIBUTES_COUNT=${MAX_SDP_ATTRIBUTES_COUNT})
endif()

if (NOT "${MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES}" STREQUAL "65536")
  add_definitions(-DMAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES=${MAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES})
endif()

if (ENABLE_DATA_CHANNEL)
  add_definitions(-DENABLE_DATA_CHANNEL)
  set (DATACHANNEL_SRC
      src/source/PeerConnection/DataChannel.c
      src/source/Sctp/Sctp.c
      )
endif()

if (INSTRUMENTED_ALLOCATORS)
  add_definitions(-DINSTRUMENTED_ALLOCATORS)
endif()

if(ENABLE_AWS_SDK_IN_TESTS)
  add_definitions(-DENABLE_AWS_SDK_IN_TESTS)
endif()

file(
  GLOB
  WEBRTC_CLIENT_SOURCE_FILES
  "src/source/Crypto/*.c"
  "src/source/Ice/*.c"
  "src/source/PeerConnection/JitterBuffer.c"
  "src/source/PeerConnection/jsmn.c"
  "src/source/PeerConnection/PeerConnection.c"
  "src/source/PeerConnection/Retransmitter.c"
  "src/source/PeerConnection/Rtcp.c"
  "src/source/PeerConnection/Rtp.c"
  "src/source/PeerConnection/SessionDescription.c"
  "src/source/Rtcp/*.c"
  "src/source/Rtp/*.c"
  "src/source/Rtp/Codecs/*.c"
  "src/source/Sdp/*.c"
  "src/source/Srtp/*.c"
  "src/source/Stun/*.c"
  "src/source/Metrics/*.c")

# AWS-LC reuses the *_openssl.c implementations (identical API); only the
# AWS-LC-specific additions live in *_awslc.c.
if (USE_AWS_LC)
  list(FILTER WEBRTC_CLIENT_SOURCE_FILES EXCLUDE REGEX ".*_mbedtls\\.c")
elseif (USE_OPENSSL)
  list(FILTER WEBRTC_CLIENT_SOURCE_FILES EXCLUDE REGEX ".*_mbedtls\\.c")
  list(FILTER WEBRTC_CLIENT_SOURCE_FILES EXCLUDE REGEX ".*_awslc\\.c")
elseif (USE_MBEDTLS)
  list(FILTER WEBRTC_CLIENT_SOURCE_FILES EXCLUDE REGEX ".*_openssl\\.c")
  list(FILTER WEBRTC_CLIENT_SOURCE_FILES EXCLUDE REGEX ".*_awslc\\.c")
endif()

file(GLOB WEBRTC_SIGNALING_CLIENT_SOURCE_FILES "src/source/Signaling/*.c")
if (NOT USE_AWS_LC)
  list(FILTER WEBRTC_SIGNALING_CLIENT_SOURCE_FILES EXCLUDE REGEX ".*_awslc\\.c")
endif()


message(STATUS "OPEN_SRC_INSTALL_PREFIX: ${OPEN_SRC_INSTALL_PREFIX}")
include_directories(${OPEN_SRC_INCLUDE_DIRS})
include_directories(${OPEN_SRC_INSTALL_PREFIX}/include)
include_directories(${KINESIS_VIDEO_WEBRTC_CLIENT_SRC}/src/include)

add_library(kvsWebrtcClient ${LINKAGE} ${WEBRTC_CLIENT_SOURCE_FILES} ${DATACHANNEL_SRC})

if(USE_MBEDTLS)
  target_compile_definitions(kvsWebrtcClient PRIVATE LWS_WITH_MBEDTLS)
endif()

if(ENABLE_KVS_THREADPOOL)
  file(GLOB THREADPOOL_SOURCE_FILES "src/source/Threadpool/*.c")
  add_library(kvsWebRtcThreadpool ${LINKAGE} ${THREADPOOL_SOURCE_FILES})
  target_link_libraries(kvsWebRtcThreadpool PUBLIC kvspicUtils)
  set(EXTRA_DEPS ${EXTRA_DEPS} kvsWebRtcThreadpool)
endif()

target_link_libraries(
  kvsWebrtcClient
  PRIVATE kvspicUtils
          kvspicState
          ${CMAKE_THREAD_LIBS_INIT}
          ${OPENSSL_SSL_LIBRARY}
          ${OPENSSL_CRYPTO_LIBRARY}
          ${SRTP_LIBRARIES}
          ${Usrsctp}
          ${MBEDTLS_LIBRARIES}
          ${GPERFTOOLS_MALLOC_LIBRARIES}
          ${GPERFTOOLS_PROFILER_LIBRARIES}
          ${EXTRA_DEPS})

add_library(kvsWebrtcSignalingClient ${LINKAGE} ${WEBRTC_SIGNALING_CLIENT_SOURCE_FILES})

if(USE_MBEDTLS)
  target_compile_definitions(kvsWebrtcSignalingClient PRIVATE LWS_WITH_MBEDTLS)
endif()

if(USE_AWS_LC AND CMAKE_DL_LIBS)
  # dladdr() and dlopen() for awsLcCheckLwsTlsLibrary()
  target_link_libraries(kvsWebrtcSignalingClient PRIVATE ${CMAKE_DL_LIBS})
endif()

target_link_libraries(
  kvsWebrtcSignalingClient
  PUBLIC
        kvsCommonLws
        ${LIBWEBSOCKETS_LIBRARIES}
  PRIVATE kvspicUtils
         kvspicState
         ${CMAKE_THREAD_LIBS_INIT}
         ${EXTRA_DEPS}
         ${OPENSSL_SSL_LIBRARY}
         ${OPENSSL_CRYPTO_LIBRARY}
         ${GPERFTOOLS_MALLOC_LIBRARIES}
         ${GPERFTOOLS_PROFILER_LIBRARIES}
         ${MBEDTLS_LIBRARIES})

if (WIN32)
  target_link_libraries(kvsWebrtcClient PRIVATE "Ws2_32" "iphlpapi")
endif()

if(COMPILER_WARNINGS)
  target_compile_options(kvsWebrtcClient PUBLIC -Wall -Werror -pedantic -Wextra -Wno-unknown-warning-option)
  target_compile_options(kvsWebrtcSignalingClient PUBLIC -Wall -Werror -pedantic -Wextra -Wno-unknown-warning-option)
endif()

if(ENABLE_KVS_THREADPOOL)
  install(TARGETS kvsWebRtcThreadpool
          LIBRARY DESTINATION lib
          ARCHIVE DESTINATION lib
  )
endif()

install(TARGETS kvsWebrtcClient kvsWebrtcSignalingClient
  LIBRARY DESTINATION lib
  ARCHIVE DESTINATION lib
)

install(DIRECTORY ${KINESIS_VIDEO_WEBRTC_CLIENT_SRC}/src/include/
  DESTINATION include
)

if (BUILD_SAMPLE)
  # copy sample frames to build folder, in case developer runs sample program with command `samples/kvsWebrtcClientMaster` from `build` dir.
  file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/samples/opusSampleFrames" DESTINATION .)
  file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/samples/h264SampleFrames" DESTINATION .)
  file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/samples/h265SampleFrames" DESTINATION .)

  add_subdirectory(samples)
endif()

if(BUILD_TEST)
  # adding ZLIB because aws sdk static link seems to be broken when zlib is needed
  if(NOT WIN32 AND ENABLE_AWS_SDK_IN_TESTS)
    find_package(ZLIB REQUIRED)
  endif()
  add_subdirectory(tst)

endif()

if(BUILD_BENCHMARK)
  add_subdirectory(bench)
endif()

get_directory_property(clean_files ADDITIONAL_CLEAN_FILES)
list(APPEND clean_files "${OPEN_SRC_INSTALL_PREFIX}")
list(APPEND clean_files "${CMAKE_CURRENT_SOURCE_DIR}/build")
set_directory_properties(PROPERTIES ADDITIONAL_CLEAN_FILES "${clean_files}")
