<h1 align="center">
  Amazon Kinesis Video Streams C WebRTC SDK
  <br>
</h1>

<h4 align="center">Pure C WebRTC Client for Amazon Kinesis Video Streams </h4>

<p align="center">
  <a href="https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/actions/workflows/ci.yml"> <img src="https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/actions/workflows/ci.yml/badge.svg"> </a>
  <a href="https://codecov.io/gh/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c"> <img src="https://codecov.io/gh/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/branch/main/graph/badge.svg" alt="Coverage Status"> </a>
</p>

<p align="center">
  <a href="#key-features">Key Features</a> •
  <a href="#build">Build</a> •
  <a href="#run">Run</a> •
  <a href="#documentation">Documentation</a> •
  <a href="#setup-iot">Setup IoT</a> •
  <a href="#use-pre-generated-certificates">Use Pre-generated Certificates</a> •
  <a href="#related">Related</a> •
  <a href="#license">License</a>
</p>

>[!NOTE]
>We have switched from using the 'master' branch to the 'main' branch. Please update your references accordingly.
## New feature announcements
Please refer to the release notes in [Releases](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/releases) page

## Key Features
* Audio/Video Support
  - VP8
  - H264
  - Opus
  - G.711 PCM (A-law)
  - G.711 PCM (µ-law)
* Developer Controlled Media Pipeline
  - Raw Media for Input/Output
  - Callbacks for [Congestion Control](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/pull/201), FIR and PLI (set on [RtcRtpTransceiver](https://awslabs.github.io/amazon-kinesis-video-streams-webrtc-sdk-c/structRtcInboundRtpStreamStats.html))
* DataChannels
* NACKs
* STUN/TURN Support
* IPv4/IPv6
* Signaling Client Included
  - KVS Provides STUN/TURN and Signaling Backend
  - Connect with [Android](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-android)/[iOS](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-ios)/[Web](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-js) using pre-made samples
* Storage for WebRTC [NEW]
  * Ingest media into a Kinesis Video Stream.
* Portable
  - Tested on Linux/MacOS
  - Tested on x64, ARMv5
  - Build system designed for pleasant cross-compilation
* Small Install Size
  - Sub 200k library size
  - OpenSSL, libsrtp, libjsmn, libusrsctp and libwebsockets dependencies.

## Build
### Download
To download run the following command:

```shell
git clone https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c.git --single-branch -b main kvs-webrtc-sdk
```

You will also need to install `pkg-config` and `CMake` and a build environment

### Configuring on Ubuntu / Unix

Create a build directory in the newly checked out repository, and execute CMake from it.

```shell
mkdir -p kvs-webrtc-sdk/build; cd kvs-webrtc-sdk/build; cmake ..
```

We have provided an example of using GStreamer to capture/encode video, and then send via this library. This is only built if `pkg-config` finds
GStreamer is installed on your system.

On Ubuntu and Raspberry Pi OS you can get the libraries by running
```shell
sudo apt-get install cmake m4 pkg-config libssl-dev libcurl4-openssl-dev liblog4cplus-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev gstreamer1.0-plugins-base-apps gstreamer1.0-plugins-bad gstreamer1.0-plugins-good gstreamer1.0-plugins-ugly gstreamer1.0-tools 
```

By default we download all the libraries from GitHub and build them locally, so should require nothing to be installed ahead of time. If you do wish to link to existing libraries you can use the following flags to customize your build.

### Configuring on Windows

Install [MS Visual Studio Community / Enterprise](https://visualstudio.microsoft.com/vs/community/), [Strawberry perl](https://strawberryperl.com/), and [Chocolatey](https://chocolatey.org/install) if not installed already

Get the libraries by running the following in powershell
```shell
choco install gstreamer
choco install gstreamer-devel
curl.exe -o C:\tools\pthreads-w32-2-9-1-release.zip ftp://sourceware.org/pub/pthreads-win32/pthreads-w32-2-9-1-release.zip
mkdir C:\tools\pthreads-w32-2-9-1-release\
Expand-Archive -Path C:\tools\pthreads-w32-2-9-1-release.zip -DestinationPath C:\tools\pthreads-w32-2-9-1-release
```

Modify the path to the downloaded and unzipped PThreads in cmake in `build_windows_openssl.bat` if needed / unzipped at a path other than the one mentioned above
```shell
cmake -G "NMake Makefiles" -DBUILD_TEST=TRUE -DEXT_PTHREAD_INCLUDE_DIR="C:/tools/pthreads-w32-2-9-1-release/Pre-built.2/include/" -DEXT_PTHREAD_LIBRARIES="C:/tools/pthreads-w32-2-9-1-release/Pre-built.2/lib/x64/libpthreadGC2.a" ..
```
Modify the path to MSVC as well in the `build_windows_openssl.bat` if needed / installed a different version / location

```shell
call "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat" x86_amd64
```

Allow long paths before we start the build
```shell
git config --system core.longpaths true
```

Note that if the paths are still too long (which can cause the build to fail unfortunately), we recommend renaming the folders to use shorter names and moving them to `C:/`

Build the SDK

```shell
.github\build_windows_openssl.bat
```

To run the sample application, make sure that you've exported the following paths and appended them to env:Path for powershell
```shell
$env:Path += ';C:\webrtc\open-source\bin;C:\tools\pthreads-w32-2-9-1-release\Pre-built.2\dll\x64;C:\webrtc\build'
```

### Dependency requirements

These would be applicable if the SDK is being linked with system dependencies instead of building from source by the SDK.
`libmbedtls`: `>= 2.25.0` (default: 3.6.x — see mbedTLS build matrix below)
`libopenssl`: `= 1.1.1x` or `>= 3.0.0`
`aws-lc`: `>= 1.36.0` (only when `-DUSE_AWS_LC=ON`; default built from source is `v5.15.0`)
`libsrtp2` : `<= 2.5.0`
`libusrsctp` : `<= 0.9.5.0`
`libwebsockets` : `>= 4.2.0`

#### mbedTLS build matrix

| mbedTLS line | Default | Opt-in flag | Notes |
|---|---|---|---|
| 2.28.x | — | `-DBUILD_OLD_MBEDTLS_VERSION=ON` | Legacy |
| **3.6.x** | **Yes** | (default) | |
| 4.x | — | `-DUSE_MBEDTLS4=ON` | Implies `-DUSE_LIBSRTP3=ON` |

> **mbedTLS 3.x and 4.x note — threading:** the bundled mbedTLS 3.6 and 4.x are built with
> `MBEDTLS_THREADING_C` and `MBEDTLS_THREADING_PTHREAD` (except on Windows). If you build mbedTLS
> 3.6 or 4.x yourself, enable both.

> **mbedTLS 4 note — build prerequisites:** the mbedTLS 4 line builds
> TF-PSA-Crypto from source, whose code generation needs Python 3 (3.8+)
> with the `jinja2` and `jsonschema` modules available at configure time:
>
> ```
> pip install jinja2 jsonschema
> ```
>
> Without them the mbedTLS 4 dependency build fails with
> `ModuleNotFoundError: No module named 'jinja2'` (or `'jsonschema'`).

> **mbedTLS 4 note — DTLS certificates:** the SDK clones the configured DTLS
> certificate key into each peer connection via PSA (`mbedtls_pk_import_into_psa`).
> Keys generated by the SDK (`createRtcCertificate`) set `PSA_KEY_USAGE_EXPORT`
> for this. If you supply your own `RtcCertificate`, its PSA key must also permit
> export, or `copyCertificateAndKey()` fails with `STATUS_CERTIFICATE_GENERATION_FAILED`.

> **mbedTLS 4 note — builds without the entropy module:** on mbedTLS 4 the SDK takes its
> randomness only from PSA, so it also builds when TF-PSA-Crypto supplies the RNG through a
> driver (`MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG`, which compiles `MBEDTLS_ENTROPY_C` out; the
> default on ESP-IDF v6). The application then provides `mbedtls_psa_external_get_random()`.
> mbedTLS 2.x and 3.x need `MBEDTLS_ENTROPY_C` and `MBEDTLS_CTR_DRBG_C`; building them without
> either stops with an `#error`.

> [!NOTE]
> OpenSSL 3.x support was added in v1.20.0. The SDK still builds against 1.1.1t by default (OpenSSL 1.1.1 reached End-of-Life in September 2023). Enable 3.x by passing `-DUSE_OPENSSL3=ON`; when linking against a system OpenSSL that is already >= 3.0, the flag is auto-enabled. See [Building against OpenSSL 3.x](#building-against-openssl-3x) for details.

#### Crypto backends

| Backend | Flag | Post-quantum TLS 1.3 | FIPS 140-3 |
|---|---|---|---|
| OpenSSL 1.1.1t | (default) | no | no |
| OpenSSL 3.x | `-DUSE_OPENSSL3=ON` | 3.5 and later, by default | no |
| mbedTLS | `-DUSE_MBEDTLS=ON` | no | no |
| **AWS-LC** | `-DUSE_AWS_LC=ON` | **yes** (`X25519MLKEM768`) | `-DUSE_AWS_LC_FIPS=ON` |

> [!NOTE]
> AWS-LC is the only backend the SDK can build with FIPS 140-3 validated crypto. A FIPS build uses `AWS-LC-FIPS-3.1.0`, which has FIPS 140-3 certificates #5298 (shared) and #5314 (static). The certificates cover Amazon Linux 2023 on Graviton4 and Intel Xeon. AWS-LC and OpenSSL 3.5 or later both offer post-quantum key exchange. The SDK offers it on the TLS 1.3 connections to AWS: the control plane HTTPS calls, the signaling channel over WSS, and TURN over TLS. A connection is post-quantum only when the endpoint also selects ML-KEM. The peer-to-peer DTLS-SRTP media path is DTLS 1.2 and has no ML-KEM. AWS-LC is not tested on Windows yet. See [docs/AWS_LC.md](docs/AWS_LC.md) for build instructions, which connections offer ML-KEM, and how to confirm a build.

#### Cross-Compilation

If you wish to cross-compile `CC` and `CXX` are respected when building the library and all its dependencies. You will also need to set `BUILD_OPENSSL_PLATFORM`, `BUILD_LIBSRTP_HOST_PLATFORM` and `BUILD_LIBSRTP_DESTINATION_PLATFORM`. See our codecov.io for an example of this. Every commit is cross compiled to ensure that it continues to work.

#### Static Builds

If `-DBUILD_STATIC_LIBS=TRUE` then all dependencies and KVS WebRTC libraries will be built as static libraries.

#### CMake Arguments
You can pass the following options to `cmake ..`:

* `-DBUILD_SAMPLE` -- Build the sample executables. ON by default.
* `-DIOT_CORE_ENABLE_CREDENTIALS` -- Build the sample applications using IoT credentials. OFF by default.
* `-DENABLE_DATA_CHANNEL` -- Build SDK & samples with data channel. ON by default.
* `-DMAX_SDP_SESSION_MEDIA_COUNT=N` -- Maximum number of SDP media sections (m= lines). Default: 5. Each slot adds ~140 KB to the stack-allocated `SessionDescription` struct. See [docs/SDP_LIMITS.md](docs/SDP_LIMITS.md) for details on what counts toward this limit and stack sizing guidance.
* `-DMAX_SDP_ATTRIBUTES_COUNT=N` -- Maximum number of `a=` attributes per SDP section (session-level and each media section). Default: 256. Raise it (e.g. 320) to interoperate with browsers that send large recvonly offers. See [docs/SDP_LIMITS.md](docs/SDP_LIMITS.md) for sizing guidance and memory implications.
* `-DMAX_OUTBOUND_DATA_CHANNEL_MESSAGE_SIZE_BYTES=N` -- Largest data channel message this side can send in a single message. Default: 65536. Range: 2048-262144. Test that the other side can receive that size.
* `-DBUILD_STATIC_LIBS` -- Build all KVS WebRTC and third-party libraries as static libraries. Default: OFF (shared build).
* `-DADD_MUCLIBC`  -- Add -muclibc c flag
* `-DBUILD_DEPENDENCIES` -- Whether or not to build depending libraries from source. ON by default.
* `-DBUILD_WEBSOCKETS` -- Build libwebsockets from source. Defaults to value of BUILD_DEPENDENCIES.
* `-DBUILD_SRTP` -- Build libsrtp from source. Defaults to value of BUILD_DEPENDENCIES.
* `-DUSE_LIBSRTP3` -- Build and link against libsrtp 3.x (cisco/libsrtp `main`, renamed to `libsrtp3`) instead of the long-standing 2.x default. OFF by default. The 3.x line adds PSA Crypto / mbedTLS 4 support but introduces public API breaks (opaque `srtp_policy_t`, separate src/dst buffers on `srtp_protect`/`srtp_unprotect`, separate master key + salt) — these are handled internally by the SDK. Use this if your platform requires mbedTLS 4 (e.g. ESP-IDF v6).
* `-DUSE_OPENSSL3` -- Build and link against OpenSSL 3.x (git tag `openssl-3.5.7`) instead of the default 1.1.1t (`OpenSSL_1_1_1t`). OFF by default. When linking against a system OpenSSL that is already >= 3.0, this flag is auto-enabled. The mbedTLS path is unaffected. See [Building against OpenSSL 3.x](#building-against-openssl-3x) for usage.
* `-DUSE_AWS_LC` -- Build and link against [AWS-LC](https://github.com/aws/aws-lc) instead of OpenSSL or mbedTLS. OFF by default. Supersedes `-DUSE_OPENSSL` (you do not need to pass `-DUSE_OPENSSL=OFF`). Adds post-quantum TLS 1.3 key exchange via the `X25519MLKEM768` hybrid group. See [docs/AWS_LC.md](docs/AWS_LC.md).
* `-DUSE_AWS_LC_FIPS` -- Build AWS-LC in FIPS 140-3 mode. OFF by default. Implies `-DUSE_AWS_LC=ON`. Requires Go >= 1.20 and Perl; static builds are Linux-only. See [docs/AWS_LC.md](docs/AWS_LC.md).
* `-DAWS_LC_GIT_TAG` -- Override the AWS-LC git tag. Defaults to `v5.15.0`, or `AWS-LC-FIPS-3.1.0` when `-DUSE_AWS_LC_FIPS=ON`.
* `-DAWS_LC_ALLOW_UNVERIFIED_DEPENDENCIES` -- With `-DUSE_AWS_LC=ON`, warn instead of failing when CMake cannot read which libssl and libcrypto a prebuilt libwebsockets or libsrtp links, for example a static library. OFF by default. See [docs/AWS_LC.md](docs/AWS_LC.md).
* `-DBUILD_USRSCTP` -- Build libusrsctp from source. Defaults to value of BUILD_DEPENDENCIES.
* `-DBUILD_OPENSSL_PLATFORM` -- If building OpenSSL what is the target platform
* `-DBUILD_LIBSRTP_HOST_PLATFORM` -- If building LibSRTP what is the current platform
* `-DBUILD_LIBSRTP_DESTINATION_PLATFORM` -- If building LibSRTP what is the destination platform
* `-DBUILD_TEST=TRUE` -- Build unit/integration tests, may be useful for confirm support for your device. `./tst/webrtc_client_test`
* `-DCODE_COVERAGE` --  Enable coverage reporting
* `-DCOMPILER_WARNINGS` -- Enable all compiler warnings
* `-DADDRESS_SANITIZER` -- Build with AddressSanitizer
* `-DMEMORY_SANITIZER` --  Build with MemorySanitizer
* `-DTHREAD_SANITIZER` -- Build with ThreadSanitizer
* `-DUNDEFINED_BEHAVIOR_SANITIZER` -- Build with UndefinedBehaviorSanitizer
* `-DCMAKE_BUILD_TYPE` -- Build Release/Debug libraries. By default, the SDK generates Release build. The standard options are listed [here](https://cmake.org/cmake/help/latest/manual/cmake-buildsystem.7.html#default-and-custom-configurations)
* `-DLINK_PROFILER` -- Link with gperftools (available profiler options are listed [here](https://github.com/gperftools/gperftools))
* `-DPKG_CONFIG_EXECUTABLE` -- Set pkg config path. This might be required to find gstreamer's pkg config specifically on Windows.
* `-DENABLE_KVS_THREADPOOL` -- Enable the KVS threadpool which is off by default.
* `-DENABLE_STATS_CALCULATION_CONTROL` -- Enable the runtime control of ICE agent stats calculations.
* `-DINCREASE_PRECISION_TIMING_LOGS` -- Default ON. ON=Use 2 decimals in PROFILE-logs timing. OFF=Truncates down to whole ms.
* `-DPRODUCER_C_VERSION_OVERRIDE` -- Override KVS Producer-C version (git tag).
* `-DPIC_VERSION_OVERRIDE` -- Override KVS PIC version (git tag).
* `-DPARALLEL_BUILD` -- Build dependencies with multiple cores. OFF by default. Disabled on Windows.

These options get propagated to [PIC](https://github.com/awslabs/amazon-kinesis-video-streams-pic):
* `-DKVS_STACK_SIZE` -- Default stack size for threads created using THREAD_CREATE(), in bytes.

Buffer configuration:
* `-DKVS_SIGNALING_MESSAGE_LEN` -- Maximum signaling message size in bytes (on-wire, including base64-encoded payload). Range: 10000-40000. Default: 18750. The decoded SDP buffer is automatically derived. See [docs/SDP_LIMITS.md](docs/SDP_LIMITS.md) for details.

To clean up the `open-source` and `build` folders from previous build, use `cmake --build . --target clean` from the `build` folder

For windows builds, you will have to include additional flags for libwebsockets CMake. Add the following flags to your cmake command, or edit the CMake file in ./CMake/Dependencies/libwebsockets-CMakeLists.txt with the following:

```shell
cmake .. -DLWS_HAVE_PTHREAD_H=1 -DLWS_EXT_PTHREAD_INCLUDE_DIR="C:\Program Files (x86)\pthreads\include" -DLWS_EXT_PTHREAD_LIBRARIES="C:\Program Files (x86)\pthreads\lib\x64\libpthreadGC2.a" -DLWS_WITH_MINIMAL_EXAMPLES=1
```

Be sure to edit the path to whatever pthread library you are using, and the proper path for your environment.

### Build
To build the library and the provided samples run make in the build directory you executed CMake.

`make`

### Building with dependencies off

In addition to the dependencies already installed, install the dependencies using the appropriate package manager. 

On Ubuntu:
`sudo apt-get install libsrtp2-dev libusrsctp-dev libwebsockets-dev`

On MacOS:
`brew install srtp libusrsctp libwebsockets `

To use OpenSSL:
```shell
cmake .. -DBUILD_DEPENDENCIES=OFF -DUSE_OPENSSL=ON
```

To use MBedTLS:
```shell
cmake .. -DBUILD_DEPENDENCIES=OFF -DUSE_OPENSSL=OFF -DUSE_MBEDTLS=ON
```

> **Note:** Please follow the dependency requirements to confirm the version requirements are satisfied to use the SDK with system installed dependencies.
If the versions are not satisfied, this option would not work and enabling the SDK to build dependencies for you would be the best option to go ahead with.


> [!CAUTION]
> System-installed libwebsockets and libsrtp packages (from apt, brew, etc.) are typically built against OpenSSL. If you are building the SDK with `-DUSE_MBEDTLS=ON` and relying on system packages, you might encounter linker or runtime erros. You must also build these dependencies from source (`-DBUILD_DEPENDENCIES=ON`) to ensure they are compiled against mbedTLS. This does not apply if you have manually built and installed mbedTLS-linked versions of these libraries.

> [!TIP]
> If you are unsure, recommendation is to enable SDK to build dependencies using `-DBUILD_DEPENDENCIES=ON`

### Building selective dependencies from source

If your system has some compatible dependencies but not others, you can selectively build individual libraries from source using the per-dependency flags. Each flag defaults to the value of `BUILD_DEPENDENCIES`.

To just build libwebsockets from source and use system package for others
```shell
cmake .. -DBUILD_DEPENDENCIES=OFF -DBUILD_WEBSOCKETS=ON -DUSE_OPENSSL=ON
```

To build everything from source except libusrsctp (use system package):
```shell
cmake .. -DBUILD_DEPENDENCIES=ON -DBUILD_USRSCTP=OFF
```

Available per-dependency flags:
* `-DBUILD_WEBSOCKETS=ON/OFF` -- Build libwebsockets from source (default: same as BUILD_DEPENDENCIES)
* `-DBUILD_SRTP=ON/OFF` -- Build libsrtp from source (default: same as BUILD_DEPENDENCIES)
* `-DBUILD_USRSCTP=ON/OFF` -- Build libusrsctp from source (default: same as BUILD_DEPENDENCIES)

### Building against OpenSSL 3.x

Starting with v1.20.0, the SDK builds and runs against OpenSSL 3.x in addition to the existing 1.1.1t path. OpenSSL 1.1.1 reached End-of-Life in September 2023 and no longer receives security patches, so we recommend moving to 3.x on new deployments. All 3.x code paths sit behind `#if OPENSSL_VERSION_NUMBER >= 0x30000000L` guards and the existing 1.1.1t and mbedTLS code paths are unaffected.

Build OpenSSL 3.x from source alongside the SDK:

```shell
cmake .. -DBUILD_DEPENDENCIES=ON -DUSE_OPENSSL=ON -DUSE_OPENSSL3=ON
```

This builds openssl version 3.5.7 using git tag `openssl-3.5.7` for the OpenSSL ExternalProject and defines `-DKVS_USE_OPENSSL3` so the crypto layer compiles against the 3.x APIs.

Link against a system-installed OpenSSL 3.x (skip building deps):

```shell
cmake .. -DBUILD_DEPENDENCIES=OFF -DUSE_OPENSSL=ON
```

When the system OpenSSL is >= 3.0, `USE_OPENSSL3` is auto-enabled and `-DKVS_USE_OPENSSL3` is defined, you do not need to pass `-DUSE_OPENSSL3=ON` explicitly. Look for this in the CMake output:

```
-- Auto-detected system OpenSSL 3.x.x (>= 3.0). Enabling USE_OPENSSL3.
```

> [!CAUTION]
> System-installed `libwebsockets` and `libsrtp` packages are typically linked against whichever OpenSSL major version shipped with the distro. Mixing an OpenSSL 3.x SDK build with system libwebsockets/libsrtp linked against OpenSSL 1.1.x (or vice versa) can produce linker errors or subtle runtime failures. If you hit this, rebuild libwebsockets and libsrtp from source with `-DBUILD_DEPENDENCIES=ON` (or `-DBUILD_WEBSOCKETS=ON -DBUILD_SRTP=ON`) so they are compiled against the same OpenSSL you selected.

> [!TIP]
> If you are unsure, recommendation is to enable SDK to build dependencies using `-DBUILD_DEPENDENCIES=ON`

> [!NOTE]
> `-DUSE_OPENSSL3` has no effect when `-DUSE_MBEDTLS=ON`, the mbedTLS crypto path does not depend on OpenSSL.

## Run
### Setup your environment with your AWS account credentials and AWS region:
* First set the appropriate environment variables so you can connect to KVS. If you want to use IoT certificate instead, check <a href="#setup-iot">Setup IoT</a>.

```shell
export AWS_ACCESS_KEY_ID=<AWS account access key>
export AWS_SECRET_ACCESS_KEY=<AWS account secret key>
```

* Optionally, set AWS_SESSION_TOKEN if integrating with temporary token

```shell
export AWS_SESSION_TOKEN=<session token>
```

* Region is optional, if not being set, then us-west-2 will be used as default region.

```shell
export AWS_DEFAULT_REGION=<AWS region>
```

### Setup logging:
Set up the desired log level. The log levels and corresponding values currently available are:
1. `LOG_LEVEL_VERBOSE` ---- 1
2. `LOG_LEVEL_DEBUG`   ---- 2
3. `LOG_LEVEL_INFO`    ---- 3
4. `LOG_LEVEL_WARN`    ---- 4
5. `LOG_LEVEL_ERROR`   ---- 5
6. `LOG_LEVEL_FATAL`   ---- 6
7. `LOG_LEVEL_SILENT`  ---- 7
8. `LOG_LEVEL_PROFILE` ---- 8

To set a log level, run the following command:
```shell
export AWS_KVS_LOG_LEVEL=<LOG_LEVEL>
```

For example, the following command switches on `DEBUG` level logs while runnning the samples.
```shell
export AWS_KVS_LOG_LEVEL=2 
```

Note: The default log level is `LOG_LEVEL_WARN`.

Starting v1.8.0, by default, the SDK creates a log file that would have execution timing details of certain steps in connection establishment. It would be stored in the `build` directory as `kvsFileLogFilter.x`. In case you do not want to use defaults, you can modify certain parameters such as log file directory, log file size and file rotation index in the `createFileLoggerWithLevelFiltering` function in the samples.
In addition to these logs, if you would like to have other level logs in a file as well, run:

```shell
export AWS_ENABLE_FILE_LOGGING=TRUE
```

The SDK also tracks entry and exit of functions which increases the verbosity of the logs. This will be useful when you want to track the transitions within the codebase. To do so, you need to set log level to `LOG_LEVEL_VERBOSE` and add the following to the CMakeLists.txt file:
`add_definitions(-DLOG_STREAMING)`
Note: This log level is extremely VERBOSE and could flood the files if using file based logging strategy.

<details>
  <summary>Time-to-first-frame breakdown metrics</summary>
  
There is a flag in the sample application which (pSampleConfiguration->enableSendingMetricsToViewerViaDc) can be set to TRUE to send metrics from the master to the [JS viewer](https://awslabs.github.io/amazon-kinesis-video-streams-webrtc-sdk-js/examples/index.html). This helps get a detailed breakdown of time-to-first-frame and all the processes and API calls on master and the viewer both. This is intended to be used with the KVS WebRTC C SDK running as the master and the JS SDK as the viewer. The master sends peer, ice-agent, signaling and data-channel metrics to the viewer which are plotted ~ 20 seconds after the viewer is started. Since the timeline plot is intended to understand the time-to-first-frame, the sample web page needs to be refreshed and the master needs to be restarted if a new / updated plot is needed. While using the SDK in this mode, it is expected that all datachannel messages are JSON messages. This feature is only meant to be used for a single viewer at a time.
</details>

### Set path to SSL CA certificate (**Optional**)

If you have a custom CA certificate path to set, you can set it using:

```shell
export AWS_KVS_CACERT_PATH=../certs/cert.pem
```

Or, you can pass it in through the CMake flag:

```shell
cmake .. -DKVS_CA_CERT_PATH=/path/to/cert.pem
```

By default, the SSL CA certificate is set to [`../certs/cert.pem`](./certs/cert.pem) which points to the file in this repository.

### Running the Samples
After executing `make` you will have sample applications in your `build/samples` directory. From the `build/` directory, run any of the sample applications by passing to it the name of your signaling channel. If a signaling channel does not exist with the name you provide, the application creates one.

#### Peer-to-peer samples

##### Sample: kvsWebrtcClientMaster
This application sends sample H264/Opus frames (path: `/samples/h264SampleFrames` and `/samples/opusSampleFrames`) via WebRTC. It also accepts incoming audio, if enabled in the browser. When checked in the browser, it prints the metadata of the received audio packets in your terminal. To run:
```shell
./samples/kvsWebrtcClientMaster <channelName> <mediaType> <audio-codec> <video-codec>
```

Allowed mediaType: audio-video (default if nothing is specified), video-only
Allowed audio-codec: opus (default codec if nothing is specified)
Allowed video-codec: h264 (default codec if nothing is specified), h265

##### Sample: kvsWebrtcClientMasterGstSample
This application can send media from a GStreamer pipeline using test H264/Opus frames, device `autovideosrc` and `autoaudiosrc` input, or a received RTSP stream. It also will playback incoming audio via an `autoaudiosink`. To run:
```shell
./samples/kvsWebrtcClientMasterGstSample <channelName> <mediaType> <sourceType>
```
Pass the desired media and source type when running the sample. The mediaType parameter supports three values: `audio-video`, `video-only`. The source type can be `testsrc`, `devicesrc`, or `rtspsrc`. Specify the RTSP URI if using `rtspsrc`:

```shell
./samples/kvsWebrtcClientMasterGstSample <channelName> <mediaType> rtspsrc rtsp://<rtspUri>
```

Using the testsrc with audio and video-codec
```shell
./samples/kvsWebrtcClientMasterGstSample <channelName> <mediaType> <sourceType> <audio-codec> <video-codec>
```

Example:
```shell
./samples/kvsWebrtcClientMasterGstSample <channelName> audio-video testsrc opus h264
```

Allowed audio-codec: opus (default codec if nothing is specified)
Allowed video-codec: h264 (default codec if nothing is specified), h265

#### Sample: kvsWebrtcClientViewer
This application accepts sample H264/Opus frames by default. You can use other supported codecs by changing the value for `videoTrack.codec` and `audioTrack.codec` in _Common.c_. By default, this sample only logs the size of the audio and video buffer it receives. To write these frames to a file using GStreamer, use the _kvsWebrtcClientViewerGstSample_ instead.

To run:
```shell
./samples/kvsWebrtcClientViewer <channelName> <audio-codec> <video-codec>
```

Allowed audio-codec: opus (default codec if nothing is specified)
Allowed video-codec: h264 (default codec if nothing is specified), h265

#### Sample: kvsWebrtcClientViewerGstSample
This application is similar to the kvsWebrtcClientViewer. However, instead of just logging the media it receives, it generates a file using filesink. Make sure that your device has enough space to write the media to a file. You can also customize the receiving logic by modifying the functions in _GstAudioVideoReceiver.c_

To run:
```shell
./samples/kvsWebrtcClientViewerGstSample <channelName> <mediaType> <audio-codec> <video-codec>
```

Allowed audio-codec: opus (default codec if nothing is specified)
Allowed video-codec: h264 (default codec if nothing is specified), h265

##### Sample: kvsWebrtcClientMaster_4Video_1Audio
This application sends 4 video tracks and 1 Opus audio track over a single PeerConnection using static sample frames. Each video track is a separate RTP transceiver, allowing the viewer to receive 4 independent video streams simultaneously over a single KVS Signaling Channel.

> [!Note]
> The SDP must accommodate 6 media sections (4 video + 1 audio + 1 data channel when built with `-DENABLE_DATA_CHANNEL=ON`). Configure the build accordingly for larger SDP sizes:
> ```shell
> cmake .. -DMAX_SDP_SESSION_MEDIA_COUNT=6 -DKVS_SIGNALING_MESSAGE_LEN=40000
> ```
> Without the proper configuration, the SDP offer will be rejected and the connection will not be established.

By default, all 4 tracks send the same frames from `h264SampleFrames/` (or `h265SampleFrames/` when h265 is selected). To send **unique** frames per track (recommended for testing), generate per-track frame sets using the provided script. It requires GStreamer to be installed. Pass the codec to match the one you run the sample with (defaults to `h264`):
```shell
cd build
../scripts/generate_multi_track_frames.sh          # h264 (default)
../scripts/generate_multi_track_frames.sh h265     # h265
```
The sample auto-detects the `<codec>SampleFrames_track0/` through `<codec>SampleFrames_track3/` directories at runtime and prints a warning with instructions if they are not found.

> [!Tip]
> If H.265 video freezes after the first frame in the viewer (while audio keeps playing), or you need to inspect the generated frames, see [docs/TROUBLESHOOTING_H265_FRAMES.md](docs/TROUBLESHOOTING_H265_FRAMES.md).

To run:
```shell
./samples/kvsWebrtcClientMaster_4Video_1Audio <channelName> <video-codec>
```

Allowed video-codec: h264 (default codec if nothing is specified), h265

##### Sample: kvsWebrtcClientMaster_4Video_0Audio
This is the video-only variant of `kvsWebrtcClientMaster_4Video_1Audio`. It sends 4 video tracks (no audio track) over a single PeerConnection using static sample frames. Each video track is a separate RTP transceiver, allowing the viewer to receive 4 independent video streams simultaneously over a single KVS Signaling Channel.

> [!Note]
> The SDP must accommodate 5 media sections (4 video + 1 data channel when built with `-DENABLE_DATA_CHANNEL=ON`), which fits the default `-DMAX_SDP_SESSION_MEDIA_COUNT=5`. If the offer is rejected, configure the build for a larger SDP:
> ```shell
> cmake .. -DMAX_SDP_SESSION_MEDIA_COUNT=5 -DKVS_SIGNALING_MESSAGE_LEN=40000
> ```

Per-track frames are generated the same way as the audio+video sample above (see `generate_multi_track_frames.sh`); the same `<codec>SampleFrames_track0/` through `<codec>SampleFrames_track3/` directories are used.

To run:
```shell
./samples/kvsWebrtcClientMaster_4Video_0Audio <channelName> <video-codec>
```

Allowed video-codec: h264 (default codec if nothing is specified), h265

#### WebRTC Storage (ingest) samples

##### Sample: kvsWebrtcStorageAudioVideoMaster and kvsWebrtcStorageVideoOnlyMaster

These samples stream to the specified signaling channel that is already configured for WebRTC ingestion and storage.
```shell
./samples/kvsWebrtcStorageAudioVideoMaster <channelName>
./samples/kvsWebrtcStorageVideoOnlyMaster <channelName>
```

##### Sample: kvsWebrtcStorageAudioVideoMasterGstSample and kvsWebrtcStorageVideoOnlyMasterGstSample

Similar to kvsWebrtcClientMasterGstSample, there are a few modes for this sample:
```shell
./samples/kvsWebrtcStorageAudioVideoMasterGstSample <channelName> <srcType>
./samples/kvsWebrtcStorageVideoOnlyMasterGstSample <channelName> <srcType>
```

srcType can be `testsrc`, `devicesrc`, or `rtspsrc`

For `rtspsrc`, include the RTSP URL as the next parameter.

```shell
./samples/kvsWebrtcStorageVideoOnlyMasterGstSample <channelName> rtspsrc "rtsp://YourRtspUrl"
```

##### Known issues:
Our GStreamer samples leverage [MatroskaMux](https://gstreamer.freedesktop.org/documentation/matroska/matroskamux.html?gi-language=c) to receive media from its peer and save it to a file. However, MatroskaMux is designed for scenarios where the media's format remains constant throughout streaming. When the media's format changes mid-streaming (referred to as "caps changes"), MatroskaMux encounters limitations, its behavior cannot be predicted and it may be unable to handle these changes, resulting in an error message like:

```shell
matroskamux matroska-mux.c:1134:gst_matroska_mux_video_pad_setcaps:<mux> error: Caps changes are not supported by Matroska
```
To address this issue, users need to adapt the pipeline to utilize components capable of managing dynamic changes in media formats. This might involve integrating different muxers or customizing the pipeline to handle caps changes effectively.

#### Sample: Generating sample frames

The `h264parse`/`h265parse` element with `config-interval=-1` re-inserts the
parameter sets (SPS/PPS, plus VPS for H.265) before every keyframe so each keyframe
is a self-contained access unit the WebRTC decoder can recover from. This is
required for H.265: `x265enc` does not repeat parameter sets on keyframes, so
without it the stream plays one keyframe and then freezes in the viewer. See
[docs/TROUBLESHOOTING_H265_FRAMES.md](docs/TROUBLESHOOTING_H265_FRAMES.md) for
details.

##### H264
```shell
gst-launch-1.0 videotestsrc pattern=ball num-buffers=1500 ! timeoverlay ! videoconvert ! video/x-raw,format=I420,width=1280,height=720,framerate=25/1 ! queue ! x264enc bframes=0 speed-preset=veryfast bitrate=512 byte-stream=TRUE tune=zerolatency key-int-max=25 ! h264parse config-interval=-1 ! video/x-h264,stream-format=byte-stream,alignment=au,profile=baseline ! multifilesink location="frame-%04d.h264" index=1
```

##### H265
```shell
gst-launch-1.0 videotestsrc pattern=ball num-buffers=1500 ! timeoverlay ! videoconvert ! video/x-raw,format=I420,width=1280,height=720,framerate=25/1 ! queue ! x265enc speed-preset=veryfast bitrate=512 tune=zerolatency key-int-max=25 option-string=bframes=0 ! h265parse config-interval=-1 ! video/x-h265,stream-format=byte-stream,alignment=au,profile=main ! multifilesink location="frame-%04d.h265" index=1
```

##### Opus
```shell
gst-launch-1.0 audiotestsrc num-buffers=618 wave=sine volume=0.4 ! audioconvert ! audioresample ! opusenc ! audio/x-opus,rate=48000,channels=2 ! multifilesink location="sample-%03d.opus" index=1
```


### Viewing Master Samples

After running one of the master samples, when the command line application prints "Signaling client connection to socket established", indicating that your signaling channel is created and the connected master is streaming media to it, you can view the stream. To do so, check the media playback viewer on the KVS Signaling Channels console or open the [WebRTC SDK Test Page](https://awslabs.github.io/amazon-kinesis-video-streams-webrtc-sdk-js/examples/index.html).

If using the WebRTC SDK Test Page, set the following values using the same AWS credentials and the same signaling channel that you specified for the master above:
* Access key ID
* Secret access key
* Signaling channel name
* Client ID (optional)
  
Then choose Start Viewer to start live video streaming of the sample H264/Opus frames.

## Supported architecture

The SDK is built for peer-to-peer WebRTC sessions where **both peers use an Amazon Kinesis Video Streams WebRTC SDK** and **all signaling is brokered by the Amazon Kinesis Video Streams Signaling Service**.

![Intended deployment architecture: two peers running KVS WebRTC SDK, both authenticated to the KVS Signaling Service, exchanging encrypted media over P2P](docs/images/kvs-deployment-model.svg)

A typical deployment pairs the **C SDK on the master side** (IoT camera, embedded Linux device, or other C/C++ application) with the **[JS SDK](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-js/) on the viewer side** (browser or web application). The [Android SDK](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-android/) and [iOS SDK](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-ios/) are equally supported as viewers, and all combinations interoperate over the same signaling channel. For an end-to-end walkthrough of the service-side flow, see [How Amazon Kinesis Video Streams with WebRTC Works](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/kvswebrtc-how-it-works.html).

You can validate a C SDK master against the JS SDK using the hosted [WebRTC SDK Test Page](https://awslabs.github.io/amazon-kinesis-video-streams-webrtc-sdk-js/examples/index.html) — see [Viewing Master Samples](#viewing-master-samples).

### Both peers are AWS-authenticated

No message is relayed between peers unless both have authenticated to the KVS Signaling Service. The service is a WebSocket API whose connection is authorized exclusively with AWS SigV4 credentials:

* A peer must hold IAM credentials authorized for [`kinesisvideo:ConnectAsMaster`](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/ConnectAsMaster.html) or [`kinesisvideo:ConnectAsViewer`](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/ConnectAsViewer.html) on the **specific channel ARN** before any SDP or ICE message is forwarded to the other peer.
* Endpoint discovery ([`GetSignalingChannelEndpoint`](https://docs.aws.amazon.com/kinesisvideostreams/latest/dg/API_GetSignalingChannelEndpoint.html), [`DescribeSignalingChannel`](https://docs.aws.amazon.com/kinesisvideostreams/latest/dg/API_DescribeSignalingChannel.html)) and TURN credential issuance ([`GetIceServerConfig`](https://docs.aws.amazon.com/kinesisvideostreams/latest/dg/API_signaling_GetIceServerConfig.html)) are separately IAM-authorized.
* All signaling traffic is carried over TLS (WSS). Media is encrypted with DTLS and SRTP. See [WebRTC encryption](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/kvswebrtc-encryption.html) and [Infrastructure security in Kinesis Video Streams with WebRTC](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/kvswebrtc-infrastructure-security.html).

See [Control access to Amazon Kinesis Video Streams with WebRTC resources with IAM](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/kvswebrtc-how-iam.html) for policy examples, and [Security in Kinesis Video Streams with WebRTC](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/kvswebrtc-security.html) for the broader security model.

Because `Master` and `Viewer` are connection-initiation roles rather than privilege tiers, both peers in a session are equally privileged and mutually trusted by design. In the intended deployment, the signaling channel and both peers are resources owned by the same AWS account.

### Configurations outside the supported model

The following are not supported deployments. In each case the SDK's authentication and payload-integrity assumptions no longer hold, and responsibility shifts to the application or operator:

1. **Non-KVS signaling.** The SDK is designed to be used with the KVS Signaling Service, which provides TLS and SigV4 authentication on every signaling message. If you substitute your own signaling implementation, authentication and authorization of peers becomes your application's responsibility, not the SDK's.
2. **Non-KVS STUN or TURN servers.** The SDK is designed to be used with the KVS STUN and TURN servers. TURN credentials come from [`GetIceServerConfig`](https://docs.aws.amazon.com/kinesisvideostreams/latest/dg/API_signaling_GetIceServerConfig.html), which is IAM-authorized. If you use your own STUN or TURN servers, securing them and controlling access to them becomes your responsibility, not the SDK's.
3. **A modified or non-standard sender in place of the SDK.** The SDK constructs protocol payloads (SDP, ICE/STUN, RTP, RTCP, SCTP/DCEP) in conformance with the negotiated WebRTC configuration and the relevant RFCs. A peer that replaces the SDK's send path, hand-crafts protocol messages at the application layer or emits payloads that lie outside those specifications, is outside the supported model.

### Operational recommendations

* Scope IAM policies to specific channel ARNs rather than `Resource: "*"`. Grant `ConnectAsMaster` and `ConnectAsViewer` only to the principals that need them. See [Security best practices for Amazon Kinesis Video Streams with WebRTC](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/kvswebrtc-security-best-practices.html).
* `ConnectAsMaster` or `ConnectAsViewer` on a channel lets that principal send SDP, ICE, and media to the other peer. Grant it only to principals you trust with a session on that device.
* Network topology and perimeter controls (NAT, firewall, or equivalent) are a customer responsibility under the [AWS Shared Responsibility Model](https://aws.amazon.com/compliance/shared-responsibility-model/). ICE binds media sockets to each of the host's network interfaces, so deployments should not expose the media stack on a publicly routable interface unless the surrounding controls explicitly permit it.
* Use [IoT credentials](#setup-iot) rather than long-lived static keys on edge devices.
* Rotate DTLS certificates per peer connection — see [Use Pre-generated Certificates](#use-pre-generated-certificates).
* Track releases and upgrade promptly; security fixes are called out in the [release notes](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/releases).


## Memory optimization switches

Starting with v1.11.0, the SDK provides some knobs to optimize memory usage to tailor to platform needs and resources

### Controlling RTP rolling buffer capacity

The SDK maintains an RTP rolling buffer to hold the RTP packets. This is useful to respond to NACKs and even in case of JitterBuffer. The rolling buffer size is controlled by 3 parameters:
1. MTU: This is set to a default of 1200 bytes
2. Buffer duration: This is the amount of time of media that you would like the rolling buffer to accommodate before it is overwritten due to buffer overflow. By default, the SDK sets this to 3 seconds
3. Highest expected bitrate: This is the expected bitrate of the media in question. The typical bitrates could vary based on resolution and codec. By default, the SDK sets this to 5 mibps for video and 1 mibps for audio

The rolling buffer capacity is calculated as follows:
```
Capacity = Buffer duration * highest expected bitrate (in bips) / 8 / MTU

With buffer duration = 1 second,  Highest expected bitrate = 5 mibps and MTU 1200 bytes, capacity = 546 RTP packets
```

The rolling buffer size can be configured per transceiver using the `configureTransceiverRollingBuffer` API. Make sure to use the API after the addTransceiver call to ensure the `RtcMediaStreamTrack` and `KvsRtpTransceiver` objects are created. By default, the rolling buffer duration is set to 3 sec and bitrate is set to 5mibps for video and 1mibps for audio.

The rolling buffer config parameters are as follows:
```
rollingBufferDurationSec = <duration in seconds>, must be more than 100ms and less than 10 seconds
rollingBufferBitratebps = <bitrate in bits/sec>, must be more than 100kibits/sec and less than 240 mibps
```

For example, if we want to set duration to 200ms and bitrate to 150kibps:
```c
PRtcRtpTransceiver pVideoRtcRtpTransceiver;
RtcMediaStreamTrack videoTrack;
videoTrack.kind = MEDIA_STREAM_TRACK_KIND_VIDEO;
videoTrack.codec = RTC_CODEC_H264_PROFILE_42E01F_LEVEL_ASYMMETRY_ALLOWED_PACKETIZATION_MODE;
CHK_STATUS(configureTransceiverRollingBuffer(pVideoRtcRtpTransceiver, &videoTrack, 0.2, 150 * 1024));
```
By setting these up, applications can have better control over the amount of memory that the application consumes. However, note, if the allocation is too small and the network bad leading to multiple nacks, it can lead to choppy media / dropped frames. Hence, care must be taken while deciding on the values to ensure the parameters satisfy necessary performance requirements.
For more information, check the sample to see how these values are set up.

### Preferring dynamic allocations over large static arrays

The signaling API calls always build their URL and request body in heap
buffers sized to fit, instead of fixed stack arrays. This needs no
application change.

Build with `-DPREFER_DYNAMIC_ALLOCS=ON` to move two more large buffers off
the stack, which helps on platforms with small thread stacks (e.g. ESP32):

* `SignalingMessage.payload` becomes a `PCHAR` allocated for each message
  (`DYNAMIC_SIGNALING_PAYLOAD`) instead of
  `CHAR[MAX_SIGNALING_MESSAGE_LEN + 1]`. This changes the layout of
  `SignalingMessage`, so the application must be built with the same
  setting as the SDK.
* The TURN channel-data buffer used for each received TURN packet (about
  16 KB) is allocated on the heap instead of the stack.

A message passed to the `messageReceivedFn` callback is valid only until
the callback returns, when the SDK frees its payload. To keep it, copy the
payload too: a struct copy shares the pointer. Release the copy's payload
with `freeSignalingMessagePayload()`. It is declared in every build and does
nothing without the flag, so callers need no `#ifdef`. See
`samples/common/Common.c` for usage.

## Setup IoT
* To use IoT certificate to authenticate with KVS signaling, please refer to [Controlling Access to Kinesis Video Streams Resources Using AWS IoT](https://docs.aws.amazon.com/kinesisvideostreams/latest/dg/how-iot.html) for provisioning details.
* A sample IAM policy for the IoT role looks like below, policy can be modified based on your permission requirement.

```json
{
   "Version":"2012-10-17",
   "Statement":[
      {
          "Effect":"Allow",
          "Action":[
            "kinesisvideo:DescribeSignalingChannel",
            "kinesisvideo:CreateSignalingChannel",
            "kinesisvideo:GetSignalingChannelEndpoint",
            "kinesisvideo:GetIceServerConfig",
            "kinesisvideo:ConnectAsMaster"
          ],
          "Resource":"arn:aws:kinesisvideo:*:*:channel/${credentials-iot:ThingName}/*"
      }
   ]
}
```

We recommend following [best practices](https://docs.aws.amazon.com/IAM/latest/UserGuide/best-practices.html) while setting up the IAM policy and not allow access to all channels in the account, but allow access to only the REQUIRED channel names if the use case demands it. KVS recommendation is to use iot thing name as channel name as per public docs.
https://docs.aws.amazon.com/kinesisvideostreams/latest/dg/how-iot.html

Note: "kinesisvideo:CreateSignalingChannel" can be removed if you are running with existing KVS signaling channels. Viewer sample requires "kinesisvideo:ConnectAsViewer" permission. Integration test requires both "kinesisvideo:ConnectAsViewer" and "kinesisvideo:DeleteSignalingChannel" permission.

* With the IoT certificate, IoT credentials provider endpoint (Note: it is not the endpoint on IoT AWS Console!), public key and private key ready, you can replace the static credentials provider createStaticCredentialProvider() and freeStaticCredentialProvider() with IoT credentials provider like below, the credentials provider for [samples](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/blob/main/samples/Common.c) is in createSampleConfiguration():

```c
createLwsIotCredentialProvider(
            "coxxxxxxxx168.credentials.iot.us-west-2.amazonaws.com",  // IoT credentials endpoint
            "/Users/username/Downloads/iot-signaling/certificate.pem",  // path to iot certificate
            "/Users/username/Downloads/iot-signaling/private.pem.key", // path to iot private key
            "/Users/username/Downloads/iot-signaling/cacert.pem", // path to CA cert
            "KinesisVideoSignalingCameraIoTRoleAlias", // IoT role alias
            "IoTThingName", // iot thing name, recommended to be same as your channel name
            &pSampleConfiguration->pCredentialProvider));

freeIotCredentialProvider(&pSampleConfiguration->pCredentialProvider);
```

### Running samples with IoT Core credentials

Build the samples using IoT Core credentials mode:

```shell
cmake .. -DIOT_CORE_ENABLE_CREDENTIALS=ON -DPARALLEL_BUILD=ON
make -j
```

Set the environment variables for IoT Core credentials:

```shell
export AWS_IOT_CORE_CREDENTIAL_ENDPOINT=xxxxx.credentials.iot.xxxxx.amazonaws.com
export AWS_IOT_CORE_PRIVATE_KEY=xxxxxxxx-private.pem.key 
export AWS_IOT_CORE_ROLE_ALIAS=xxxxxx
export AWS_IOT_CORE_THING_NAME=xxxxxx
export AWS_IOT_CORE_CERT=xxxxx-certificate.pem.crt
```

AWS access keys are ignored from environment variables if the sample was built in IoT Core credentials mode.

### Other sample environment variables

| Variable                          | Description                                                                   | Type                 | Default               | Notes                                                                                |
|-----------------------------------|-------------------------------------------------------------------------------|----------------------|-----------------------|--------------------------------------------------------------------------------------|
| `AWS_KVS_LOG_LEVEL`               | Log level                                                                     | Int (1-8)            | WARN (4)              | See [Setup Logging](#setup-logging)                                                  |
| `ENABLE_FILE_LOGGING`             | Save all logs to file                                                         | Bool                 | `0`/`OFF`/`FALSE`     | `1`, `ON`, `TRUE` to enable. Case insensitive.                                       |
| `AWS_KVS_CACERT_PATH`             | Root certificate path                                                         | String               | `repo/certs/cert.pem` | Must end with `.pem` extension                                                       |
| `CONTROL_PLANE_URI`               | Endpoint override                                                             | String               | Based on the region   | Example: "https://kinesisvideo.us-west-2.api.aws"                                    |
| `KVS_ICE_TRANSPORT_POLICY`        | Types of ICE candidates to consider                                           | Enum (`relay`/`all`) | `all`                 | Case insensitive                                                                     |
| `KVS_PRE_GENERATE_CERT_ENABLED`   | Toggle to enable (TRUE) or disable (FALSE) cert pre-generation                | Bool                 | `TRUE`                | See [use pre-generated certs](#use-pre-generated-certificates) for more information. |
| `KVS_PRE_GENERATE_CERT_PERIOD_MS` | Interval in milliseconds to check and generate certificates to fill the queue | Int (100-60000)      | `3000` (3 seconds)    | See [use pre-generated certs](#use-pre-generated-certificates) for more information. |
| `KVS_PRE_GENERATE_CERT_MAX`       | Maximum certificates to keep in the queue (ready-to-go)                       | Int (0-10)           | 2                     | See [use pre-generated certs](#use-pre-generated-certificates) for more information. |

For sample applications, GovCloud (`us-gov-*`), ADC (`us-iso-*`), and ADC-2 (`us-isob-*`) regions use the managed `stuns:` endpoint automatically. Commercial regions continue to use the managed `stun:` endpoint by default.

## Signaling API call caching

The SDK caches signaling API responses (DescribeSignalingChannel, GetSignalingChannelEndpoint) to reduce latency and avoid redundant service calls. The caching behavior is controlled by the `cachingPolicy` field on `ChannelInfo`.

| Policy | Description |
|--------|-------------|
| `SIGNALING_API_CALL_CACHE_TYPE_NONE` | No caching. Every signaling API call goes to the backend. |
| `SIGNALING_API_CALL_CACHE_TYPE_DESCRIBE_GETENDPOINT` | Cache DescribeSignalingChannel, GetSignalingChannelEndpoint, and DescribeMediaStorageConfiguration in memory. Cache is lost when the signaling client is freed. |
| `SIGNALING_API_CALL_CACHE_TYPE_FILE` | Cache DescribeSignalingChannel, GetSignalingChannelEndpoint, and DescribeMediaStorageConfiguration to a file. Cache persists across signaling client restarts. |
| `SIGNALING_API_CALL_CACHE_TYPE_FILE_EXCEPT_DESCRIBE_MEDIA` | Same file-based caching as above, but always calls DescribeMediaStorageConfiguration to get real-time storage status. When the storage status changes between ENABLED and DISABLED, the endpoint cache is automatically invalidated to force fresh endpoint retrieval. |

The sample applications use `SIGNALING_API_CALL_CACHE_TYPE_FILE_EXCEPT_DESCRIBE_MEDIA`.

To set the caching policy programmatically:

```c
channelInfo.cachingPolicy = CACHE_POLICY;
```

## TWCC support

TWCC (Transport-Wide Congestion Control) enables adaptive bitrate control by monitoring packet delivery timing across the network. It is enabled by default in the SDK samples via `pSampleConfiguration->enableTwcc = TRUE`.

For full details, including how to configure it, override the estimator or bitrate logic, and troubleshoot, see [docs/TWCC.md](docs/TWCC.md).

## Use Pre-generated Certificates
The certificate generating function ([createCertificateAndKey](https://awslabs.github.io/amazon-kinesis-video-streams-webrtc-sdk-c/Dtls__openssl_8c.html#a451c48525b0c0a8919a880d6834c1f7f)) in createDtlsSession() can take between 5 - 15 seconds in low performance embedded devices, it is called for every peer connection creation when KVS WebRTC receives an offer. To avoid this extra start-up latency, certificate can be pre-generated and passed into the PeerConnectionConfiguration when offer comes.

**Important Note: It is recommended to rotate the certificates often - preferably for every peer connection to avoid a compromised client weakening the security of the new connections.**

### How It Works

The samples automatically pre-generate certificates in the background using a timer callback. When a peer connection is created, a certificate is dequeued from the pre-generated pool and used:

```c
retStatus = stackQueueDequeue(pSampleConfiguration->pregeneratedCertificates, &data);
if (retStatus == STATUS_SUCCESS) {
    pRtcCertificate = (PRtcCertificate) data;
    configuration.certificates[0] = *pRtcCertificate;
}
```

See the [sample environment variables](#other-sample-environment-variables) section on how to configure the pre-generation behavior.

## Provide Hardware Entropy Source

In the mbedTLS version, the SDK uses /dev/urandom on Unix and CryptGenRandom API on Windows to get a strong entropy source. On some systems, these APIs might not be available. So, it's **strongly suggested** that you bring your own hardware entropy source. To do this, you need to follow these steps:

1. Uncomment `MBEDTLS_ENTROPY_HARDWARE_ALT` in configs/config_mbedtls.h
2. Write your own entropy source implementation by following this function signature: https://github.com/ARMmbed/mbedtls/blob/v2.25.0/include/mbedtls/entropy_poll.h#L81-L92
3. Include your implementation source code in the linking process

## DEBUG
### Getting the SDPs
If you would like to print out the SDPs, run this command:
`export DEBUG_LOG_SDP=TRUE`

### Adjust MTU
If ICE connection can be established successfully but media can not be transferred, make sure the actual MTU is higher than the MTU setting here: https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/blob/main/src/source/PeerConnection/Rtp.h#L12.

You can also change settings such as buffer size, number of log files for rotation and log file path in the samples

## Clang Checks
This SDK has clang format checks enforced in builds. In order to avoid re-iterating and make sure your code
complies, use the `scripts/check-clang.sh` to check for compliance and `scripts/clang-format.sh` to ensure compliance.

## Tracing high memory and/or cpu usage
If you would like to specifically find the code path that causes high memory and/or cpu usage, you need to recompile the SDK with this command:
`cmake .. -DLINK_PROFILER=ON`

The flag will link the SDK with [gperftools](https://github.com/gperftools/gperftools) profiler.

### Heap Profile

You can run your program as you normally would. You only need to specify the following environment variable to get the heap profile:

`HEAPPROFILE=/tmp/heap.prof /path/to/your/binary`

More information about what environment variables you can configure can be found [here](https://gperftools.github.io/gperftools/heapprofile.html)

### CPU Profile

Similar to the heap profile, you only need to specify the following environment variable to get the CPU profile:

`CPUPROFILE=/tmp/cpu.prof /path/to/your/binary`

More information about what environment variables you can configure can be found [here](https://gperftools.github.io/gperftools/cpuprofile.html)

## Additional Features

### Filtering network interfaces

This is useful to reduce candidate gathering time when it is known for certain network interfaces to not work well. A sample callback is available in `Common.c`. The `iceSetInterfaceFilterFunc` in `KvsRtcConfiguration` must be set to the required callback. In the sample, it can be done this way in `initializePeerConnection()`: 
`configuration.kvsRtcConfiguration.iceSetInterfaceFilterFunc = sampleFilterNetworkInterfaces`

### Building on MacOS M1
When building on MacOS M1, if the build fails while trying to build OpenSSL or Websockets, run the following command:
`cmake .. -DBUILD_OPENSSL_PLATFORM=darwin64-arm64-cc`

### Building on 32 bit Raspbian GNU/Linux 11

To build on a 32-bit Raspbian GNU/Linux 11 on 64-bit hardware, the OpenSSL library must be manually configured. This is due to the OpenSSL autoconfiguration script detecting 64-bit hardware and emitting 64-bit ARM assembly instructions which are not allowed in 32-bit executables. A 32-bit ARM version of OpenSSL can be configured by setting 32-bit ARM platform:
`cmake .. -DBUILD_OPENSSL_PLATFORM=linux-armv4`

### KVS Threadpool
Starting version 1.10.0, threadpool usage provides latency improvements in connection establishment. Note that increasing the number of minimum threads can increase stack memory usage. So, ensure to increase with caution.

The threadpool is disabled by default. To enable it, set the following CMake argument when building the SDK:
`cmake .. -DENABLE_KVS_THREADPOOL=ON`

By default, the threadpool starts with 3 threads that it will increase up to the maximum of 10 and decrease back down to the minimum of 3 as needed. To change these values to better match the resources of your use-case, you can set the following environment variables:
1. `export AWS_KVS_WEBRTC_THREADPOOL_MIN_THREADS=<value>`
2. `export AWS_KVS_WEBRTC_THREADPOOL_MAX_THREADS=<value>`

### Thread stack sizes
The default thread stack size in the KVS WebRTC SDK is determined by the system's default configuration. Developers can modify the stack size for all threads created using the `THREAD_CREATE()` macro by specifying the desired value through the `-DKVS_STACK_SIZE` CMake flag. Additionally, stack sizes for individual threads can be customized using the `THREAD_CREATE_WITH_PARAMS()` macro. Notable stack sizes that may need to be changed for your specific application will be the ConnectionListener Receiver thread and the media sender threads.

### Setting ICE related timeouts

There are some default timeout values set for different steps in ICE in the [KvsRtcConfiguration](https://awslabs.github.io/amazon-kinesis-video-streams-webrtc-sdk-c/structKvsRtcConfiguration.html). These are configurable in the application. While the defaults are generous, there could be applications that might need more flexibility to improve chances of connection establishment because of poor network. 

You can find the default setting in the logs:
```
2024-01-08 19:43:44.433 INFO    iceAgentValidateKvsRtcConfig():
	iceLocalCandidateGatheringTimeout: 10000 ms
	iceConnectionCheckTimeout: 12000 ms
	iceCandidateNominationTimeout: 12000 ms
	iceConnectionCheckPollingInterval: 50 ms
```
Let us look into when each of these could be changed:
1. `iceCandidateNominationTimeout`: Say the connection with host/srflx could not be established and TURN seems to be the only resort. Let us assume it takes about 15 seconds to gather the first local relay candidate, the application could set the timeout to a value more than 15 seconds to ensure candidate pairs with the local relay candidate are tried for success. If the value is set to less than 15 seconds in this case, the SDK would lose out on trying a potential candidate pair leading to connection establishment failure
2. `iceLocalCandidateGatheringTimeout`: Say the host candidates would not work and srflx/relay candidates need to be tried. Due to poor network, it is anticipated the candidates are gathered slowly and the application does not want to spend more than 20 seconds on this step. The goal is to try all possible candidate pairs. Increasing the timeout helps in giving some more time to gather more potential candidates to try for connection. Also note, this parameter increase would not make a difference in the situation unless `iceCandidateNominationTimeout` > `iceLocalCandidateGatheringTimeout` since nomination step should also be given time to work with the new candidates
3. `iceConnectionCheckTimeout`: It is useful to increase this timeout in unstable/slow network where the packet exchange takes time and hence the binding request/response. Essentially, increasing it will allow atleast one candidate pair to be tried for nomination by the other peer. 
4. `iceConnectionCheckPollingInterval`: This value is set to a default of 50 ms per [spec](https://datatracker.ietf.org/doc/html/rfc8445#section-14.2). Changing this would change the frequency of connectivity checks and essentially, the ICE state machine transitions. Decreasing the value could help in faster connection establishment in a reliable high performant network setting with good system resources. Increasing the value could help in reducing the network load, however, the connection establishment could slow down. Unless there is a strong reasoning, it is **NOT** recommended to deviate from spec/default.

Set `iceServersFinal` when every STUN/TURN server is passed at creation and `peerConnectionUpdateIceServers` is never called. Gathering then ends as soon as every candidate resolves instead of waiting for `iceLocalCandidateGatheringTimeout`, which helps non-trickle offers and answers. With the flag set, `peerConnectionUpdateIceServers` returns `STATUS_ICE_SERVERS_FINAL`.

ICE consent freshness checks ([RFC 7675](https://www.rfc-editor.org/rfc/rfc7675)) are on by default. Once ICE connects, a binding request goes out on the selected candidate pair every few seconds. If the remote peer stops answering them for the consent timeout, the peer connection logs that consent freshness expired and reports `DISCONNECTED`, then `FAILED`. To turn the checks off, set `disableIceConsentChecks` to `TRUE`.

### Data channels

`createDataChannel()` takes an optional `RtcDataChannelInit`. Zero the whole structure (`MEMSET`) before setting its fields: `negotiated` is honoured, so a structure left uninitialised can select a negotiated channel, which sends no DCEP `DATA_CHANNEL_OPEN` and so never appears on the remote side.

* **In-band channels** (`negotiated = FALSE`, the default) are announced to the peer with a DCEP `DATA_CHANNEL_OPEN` and get their stream id from the DTLS role ([RFC 8832](https://datatracker.ietf.org/doc/html/rfc8832)). They must be created before the SCTP association is established.
* **Negotiated channels** (`negotiated = TRUE` and an `id` from 0 to 299) are agreed outside the SDK, for example by an SFU. Both peers create the channel with the same `id`, before or after the association. One created after the association is open straight away.

Each channel sends with its own `ordered`, `maxRetransmits` and `maxPacketLifeTime`; a remote in-band channel uses the values its `DATA_CHANNEL_OPEN` announced. `maxRetransmits` takes precedence over `maxPacketLifeTime`. An unordered in-band channel sends ordered until the peer's `DATA_CHANNEL_ACK` (or any message from the peer on it) arrives, as RFC 8832 requires.

Messages that arrive on a channel with no `onMessage` callback are dropped. A negotiated channel created on a live association can receive as soon as it exists, so create it with `createDataChannelWithCallbacks()`, which sets `onMessage` and `onOpen` before the channel can receive; its `onOpen` runs before the call returns.

A peer closes a channel by resetting its outgoing stream ([RFC 8831 section 6.7](https://datatracker.ietf.org/doc/html/rfc8831#section-6.7)). The SDK then:

* resets its own side of the stream, and the stream id is free again for a new channel;
* sets the channel's state to `RTC_DATA_CHANNEL_STATE_CLOSED`, and `dataChannelSend()` on it fails with `STATUS_INVALID_OPERATION`;
* runs the channel's `onClose` callback, set with `dataChannelOnClose()`;
* keeps the channel allocated until `freePeerConnection()`, as the application may still hold it.

A peer's in-band channel on a stream id that a local negotiated channel already uses is not acknowledged. The SDK cannot reset the stream to close it, so pick negotiated ids that the peer's in-band channels will not use: those get even ids when the peer is the DTLS client, and odd ids when it is the DTLS server.

### Enable ICE agent stats

The SDK calculates 4 different stats:
1. ICE server stats - stats for ICE servers the SDK is using
2. [Local candidate stats](https://www.w3.org/TR/webrtc-stats/#dom-rtcstatstype-local-candidate) - stats for the selected local candidate
3. [Remote candidate stats](https://www.w3.org/TR/webrtc-stats/#dom-rtcstatstype-remote-candidate) - stats for the selected remote candidate 
4. [Candidate pair stats](https://www.w3.org/TR/webrtc-stats/#dom-rtcstatstype-candidate-pair) - stats for the selected candidate pair

For more information on these stats, refer to [AWS Docs](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/kvswebrtc-reference.html)

The SDK enables generating these stats by default. To control whether the SDK calculates these stats, the ENABLE_STATS_CALCULATION_CONTROL CMake option must be set, enabling the use of the following field:
`configuration.kvsRtcConfiguration.enableIceStats = FALSE`.
Disabling these stats may lead to reductions in memory use.

### Enabling dual-stack mode
To use dual-stack AWS KVS endpoints and attempt to gather IPv6 ICE candidates, set the following environment variable:
```
export KVS_DUALSTACK_ENDPOINTS=ON
```

In dual-stack mode, ICE gathering will attempt to include IPv6 candidates, but compatibility ultimately depends on the local network configuration and the capabilities of the receiving peers. Note that enabling dual-stack endpoints may result in longer connection establishment times because there will be additional ICE server hosts to resolve and ICE candidates to check.


To disable dual-stack mode, unset the environment variable:
```
unset KVS_DUALSTACK_ENDPOINTS
```

### Disabling IP-Family-Specific TURN Candidates
The following environment variables can be used to disable certain TURN relay candidates from being generated for the local peer:
```
export KVS_DISABLE_IPV4_TURN=ON
export KVS_DISABLE_IPV6_TURN=ON
```

**Note:** `KVS_DISABLE_IPV6_TURN` is only applicable when running in dual-stack mode.


## Troubleshooting WebRTC Storage

See [AWS documentation](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/troubleshoot-establish-storage.html) for troubleshooting.

#### Successfully connected to the storage session and sending media, but the media didn't make it to streams, or facing playback issues

Note that you can use `https://github.com/aws-samples/amazon-kinesis-video-streams-media-viewer` to play back streams content.

To help support this issue, please share the following details to `kinesis-video-support [at] amazon.com`.

- Channel ARN
- Stream ARN
- Time ranges when this was tested
- Additional supporting information:
  - Use case 
  - SDK version
  - Observations or patterns
  - Whether the stock sample worked (is it specific to a certain platform)
  - Changes made to the SDK or samples
  - Media source, media formats
  - VERBOSE SDK logs

## Documentation
All Public APIs are documented in our [Include.h](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/blob/main/src/include/com/amazonaws/kinesis/video/webrtcclient/Include.h), we also generate a [Doxygen](https://awslabs.github.io/amazon-kinesis-video-streams-webrtc-sdk-c/) each commit for easier navigation.

See the [Status code reference](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-c/wiki/WebRTC-Status-Code-Reference) wiki page.

Additional guides:
- [TWCC (Transport-Wide Congestion Control)](docs/TWCC.md) — bandwidth estimation, bitrate adaptation, and troubleshooting
- [Troubleshooting H.265 sample frames](docs/TROUBLESHOOTING_H265_FRAMES.md) — inspecting NAL units, diagnosing freeze-after-first-frame, regenerating frames
- [Frame size limits](docs/FRAME_SIZE_LIMITS.md) — maximum sent and received frame sizes, their status codes, and what to send over a data channel instead
- [Sending media](docs/SENDING_MEDIA.md) — calling `writeFrame()`, timestamps, packetization, receiver feedback, and troubleshooting

Refer to [related](#related) for more about WebRTC and KVS.

## Development

If you would like to contribute to the development of this project, please base your pull requests off of the `origin/develop` branch, and to the `origin/develop` branch. Commits from `develop` will be merged into main periodically as a part of each release cycle.

## Outbound hostname and port requirements
* KVS endpoint : TCP 443 (ex: kinesisvideo.us-west-2.amazonaws.com)
* HTTPS channel endpoint : TCP 443 (ex: r-2c136a55.kinesisvideo.us-west-2.amazonaws.com)
* WSS channel endpoint : TCP 443 (ex: m-26d02974.kinesisvideo.us-west-2.amazonaws.com)
* STUN endpoint : UDP 443 (ex: stun.kinesisvideo.us-west-2.amazonaws.com)
* TURN endpoint : UDP/TCP 443 (ex: 34-219-91-62.t-1cd92f6b.kinesisvideo.us-west-2.amazonaws.com:443)

The least common denominator for hostname is `*.kinesisvideo.<region>.amazonaws.com` and port is 443.

## Related
* [What Is Amazon Kinesis Video Streams with WebRTC](https://docs.aws.amazon.com/kinesisvideostreams-webrtc-dg/latest/devguide/what-is-kvswebrtc.html)
* [JS SDK](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-js/)
* [iOS SDK](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-ios/)
* [Android SDK](https://github.com/awslabs/amazon-kinesis-video-streams-webrtc-sdk-android/)

## License

This library is licensed under the Apache 2.0 License.
