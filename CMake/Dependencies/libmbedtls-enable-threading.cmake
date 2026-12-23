# Sets MBEDTLS_THREADING_C and MBEDTLS_THREADING_PTHREAD in mbedTLS 3's mbedtls_config.h, so that the installed header
# matches the library for every file that includes it. Runs as the PATCH_COMMAND of the bundled mbedTLS build, and can
# run again on a file it already changed.
#
# Usage: cmake -DMBEDTLS_CONFIG_H=<path to mbedtls_config.h> -P libmbedtls-enable-threading.cmake

if (NOT EXISTS "${MBEDTLS_CONFIG_H}")
  message(FATAL_ERROR "mbedtls_config.h not found: '${MBEDTLS_CONFIG_H}'")
endif()

file(READ "${MBEDTLS_CONFIG_H}" _config)
foreach (_option MBEDTLS_THREADING_C MBEDTLS_THREADING_PTHREAD)
  string(REGEX REPLACE "\n//[ \t]*#define ${_option}[ \t]*\n" "\n#define ${_option}\n" _config "${_config}")
  string(FIND "${_config}" "\n#define ${_option}\n" _position)
  if (_position EQUAL -1)
    message(FATAL_ERROR "Could not set ${_option} in ${MBEDTLS_CONFIG_H}: neither '//#define ${_option}' nor '#define ${_option}' was found")
  endif()
endforeach()
file(WRITE "${MBEDTLS_CONFIG_H}" "${_config}")
message(STATUS "Set MBEDTLS_THREADING_C and MBEDTLS_THREADING_PTHREAD in ${MBEDTLS_CONFIG_H}")
