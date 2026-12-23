# build library from source
function(build_dependency lib_name)
  if (WIN32 OR NOT PARALLEL_BUILD)
    set(PARALLEL_BUILD "")
  else()
    cmake_host_system_information(RESULT PARALLEL_BUILD_JOBS QUERY NUMBER_OF_LOGICAL_CORES)
    if (PARALLEL_BUILD_JOBS GREATER 0)
      set(PARALLEL_BUILD "--parallel" "${PARALLEL_BUILD_JOBS}")
    else()
      set(PARALLEL_BUILD "--parallel")
    endif()
  endif()
  set(supported_libs
      gperftools
      gtest
      awscpp
      benchmark
      jsmn
      openssl
      awslc
      srtp
      usrsctp
      websockets
      curl
      mbedtls
      kvspic
      kvsCommonLws)
  list(FIND supported_libs ${lib_name} index)
  if(${index} EQUAL -1)
    message(WARNING "${lib_name} is not supported to build from source")
    return()
  endif()

  set(lib_file_name ${lib_name})
  if (${lib_name} STREQUAL "openssl")
    set(lib_file_name ssl)
  elseif(${lib_name} STREQUAL "awslc")
    # AWS-LC installs OpenSSL-compatible artifacts: lib/libssl.* and
    # lib/libcrypto.*. The already-built probe below therefore looks for "ssl",
    # exactly as it does for OpenSSL.
    set(lib_file_name ssl)
  elseif(${lib_name} STREQUAL "srtp")
    if(USE_LIBSRTP3)
      set(lib_file_name srtp3)
    else()
      set(lib_file_name srtp2)
    endif()
  elseif(${lib_name} STREQUAL "gperftools")
    set(lib_file_name profiler)
  elseif(${lib_name} STREQUAL "awscpp")
    set(lib_file_name aws-cpp-sdk-core)
  endif()

  # OpenSSL and AWS-LC install libraries under the SAME names (libssl,
  # libcrypto) into the same prefix, so the find_library() probe below cannot
  # distinguish them: it would report "already built" for AWS-LC when the prefix
  # actually holds OpenSSL from an earlier configure, silently skip the AWS-LC
  # build, and then fail much later in find_package(AWSLC) with an unhelpful
  # "missing AWSLC_INCLUDE_DIR".
  #
  # Resolve it by identity rather than by filename. Only AWS-LC defines
  # OPENSSL_IS_AWSLC, and <openssl/base.h> does not exist in any OpenSSL
  # release, so the header is an unambiguous discriminator.
  if((${lib_name} STREQUAL "awslc") OR (${lib_name} STREQUAL "openssl"))
    set(prefix_holds_awslc FALSE)
    if(EXISTS "${OPEN_SRC_INSTALL_PREFIX}/include/openssl/base.h")
      file(STRINGS "${OPEN_SRC_INSTALL_PREFIX}/include/openssl/base.h" awslc_marker
           REGEX "^#define[ \t]+OPENSSL_IS_AWSLC")
      if(awslc_marker)
        set(prefix_holds_awslc TRUE)
      endif()
    endif()

    # Deliberately file(GLOB) rather than find_library(): find_library caches its
    # result, so once it recorded a path it would keep reporting it even after
    # the user deleted the prefix, making the error below impossible to clear
    # without also deleting the build directory.
    file(GLOB existing_ssl_libs
         "${OPEN_SRC_INSTALL_PREFIX}/lib/libssl.*"
         "${OPEN_SRC_INSTALL_PREFIX}/lib64/libssl.*"
         "${OPEN_SRC_INSTALL_PREFIX}/lib/ssl.lib"
         "${OPEN_SRC_INSTALL_PREFIX}/lib/libssl.lib")

    if(existing_ssl_libs AND (${lib_name} STREQUAL "awslc") AND NOT prefix_holds_awslc)
      message(FATAL_ERROR
        "USE_AWS_LC=ON, but ${OPEN_SRC_INSTALL_PREFIX} already contains a non-AWS-LC "
        "libssl (${existing_ssl_libs}) left over from a previous OpenSSL build. "
        "AWS-LC and OpenSSL install the same library names, so reusing this prefix "
        "would link the wrong crypto library and produce a binary with neither "
        "post-quantum key exchange nor FIPS.\n"
        "Remove the dependency prefix and reconfigure:\n"
        "    rm -rf ${OPEN_SRC_INSTALL_PREFIX}\n"
        "Or build into a separate prefix:\n"
        "    cmake .. -DUSE_AWS_LC=ON -DOPEN_SRC_INSTALL_PREFIX=<new-dir>")
    endif()

    if(existing_ssl_libs AND (${lib_name} STREQUAL "openssl") AND prefix_holds_awslc)
      message(FATAL_ERROR
        "USE_OPENSSL=ON, but ${OPEN_SRC_INSTALL_PREFIX} already contains AWS-LC. "
        "AWS-LC presents the OpenSSL 1.1.1 API, so this would appear to work while "
        "actually linking AWS-LC.\n"
        "Remove the dependency prefix and reconfigure:\n"
        "    rm -rf ${OPEN_SRC_INSTALL_PREFIX}\n"
        "Or build into a separate prefix with -DOPEN_SRC_INSTALL_PREFIX=<new-dir>")
    endif()
  endif()

  set(library_found NOTFOUND)
  find_library(
    library_found
    NAMES ${lib_file_name}
    PATHS ${OPEN_SRC_INSTALL_PREFIX}/lib
    NO_DEFAULT_PATH)
  if(library_found)
    message(STATUS "${lib_name} already built")
    return()
  endif()

  # anything after lib_name(${ARGN}) are assumed to be arguments passed over to
  # library building cmake.
  set(build_args ${ARGN})

  # CMake 4 rejects cmake_minimum_required() below 3.5, which some dependencies still declare.
  if(DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    list(APPEND build_args -DCMAKE_POLICY_VERSION_MINIMUM=${CMAKE_POLICY_VERSION_MINIMUM})
  elseif(CMAKE_VERSION VERSION_GREATER_EQUAL "4.0")
    list(APPEND build_args -DCMAKE_POLICY_VERSION_MINIMUM=3.5)
  endif()

  file(REMOVE_RECURSE ${OPEN_SRC_INSTALL_PREFIX}/lib${lib_name})

  # build library
  configure_file(
    ./CMake/Dependencies/lib${lib_name}-CMakeLists.txt
    ${OPEN_SRC_INSTALL_PREFIX}/lib${lib_name}/CMakeLists.txt COPYONLY)

  # when OPEN_SRC_INSTALL_PREFIX has non-default value, patch files and helper scripts must be copied to temporary
  # location, otherwise build fails as it couldn't refer to the caller's CMake process directory.
  file(GLOB LIB_PATCHES "./CMake/Dependencies/lib${lib_name}-*.patch" "./CMake/Dependencies/lib${lib_name}-*.cmake")
  message(STATUS "Copying patches for dependency ${lib_name}: ${LIB_PATCHES}")
  file(COPY ${LIB_PATCHES} DESTINATION ${OPEN_SRC_INSTALL_PREFIX}/lib${lib_name}/)

  execute_process(
    COMMAND ${CMAKE_COMMAND} ${build_args}
            -DOPEN_SRC_INSTALL_PREFIX=${OPEN_SRC_INSTALL_PREFIX} -G
            ${CMAKE_GENERATOR} .
    RESULT_VARIABLE result
    WORKING_DIRECTORY ${OPEN_SRC_INSTALL_PREFIX}/lib${lib_name})
  if(result)
    message(FATAL_ERROR "CMake step for lib${lib_name} failed: ${result}")
  endif()
  if(PARALLEL_BUILD_JOBS)
    message(STATUS "Building dependency ${lib_name} with ${PARALLEL_BUILD_JOBS} parallel jobs")
  endif()
  execute_process(
    COMMAND ${CMAKE_COMMAND} --build . ${PARALLEL_BUILD}
    RESULT_VARIABLE result
    WORKING_DIRECTORY ${OPEN_SRC_INSTALL_PREFIX}/lib${lib_name})
  if(result)
    message(FATAL_ERROR "CMake step for lib${lib_name} failed: ${result}")
  endif()

  file(REMOVE_RECURSE ${OPEN_SRC_INSTALL_PREFIX}/lib${lib_name})
endfunction()

function(enableSanitizer SANITIZER)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O0 -g -fsanitize=${SANITIZER} -fno-omit-frame-pointer" PARENT_SCOPE)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O0 -g -fsanitize=${SANITIZER} -fno-omit-frame-pointer -fno-optimize-sibling-calls" PARENT_SCOPE)
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=${SANITIZER}" PARENT_SCOPE)
endfunction()

# Sets <deps_var> to the shared libraries that <file> links, and <ok_var> to
# TRUE when CMake could read them: the ELF NEEDED entries (objdump -p) on Linux,
# the dylib load commands (otool -L) on macOS.
function(kvs_read_linked_libraries file deps_var ok_var)
  set(${deps_var} "" PARENT_SCOPE)
  set(${ok_var} FALSE PARENT_SCOPE)
  set(deps "")
  if(APPLE)
    find_program(KVS_OTOOL_EXECUTABLE otool)
    if(NOT KVS_OTOOL_EXECUTABLE)
      return()
    endif()
    execute_process(COMMAND ${KVS_OTOOL_EXECUTABLE} -L "${file}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_QUIET)
    if(NOT rc EQUAL 0)
      return()
    endif()
    string(REPLACE "\n" ";" lines "${out}")
    foreach(line ${lines})
      if(line MATCHES "^[ \t]+([^ \t].*) \\(compatibility version")
        list(APPEND deps "${CMAKE_MATCH_1}")
      endif()
    endforeach()
  else()
    if(NOT CMAKE_OBJDUMP)
      return()
    endif()
    execute_process(COMMAND ${CMAKE_OBJDUMP} -p "${file}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_QUIET)
    if(NOT rc EQUAL 0 OR NOT out MATCHES "Dynamic Section")
      return()
    endif()
    string(REPLACE "\n" ";" lines "${out}")
    foreach(line ${lines})
      if(line MATCHES "^[ \t]*NEEDED[ \t]+([^ \t]+)")
        list(APPEND deps "${CMAKE_MATCH_1}")
      endif()
    endforeach()
  endif()
  set(${deps_var} "${deps}" PARENT_SCOPE)
  set(${ok_var} TRUE PARENT_SCOPE)
endfunction()

# Sets <identity_var> to the name that a library linking <file> records for it:
# the SONAME on Linux, the install name on macOS, or the file name when there
# is none. The AWS-LC that the SDK builds has the SONAME libssl.so and
# libcrypto.so.
function(kvs_library_identity file identity_var)
  get_filename_component(identity "${file}" NAME)
  if(APPLE)
    find_program(KVS_OTOOL_EXECUTABLE otool)
    # otool -D lists the members of a static library, which have no install name.
    if(KVS_OTOOL_EXECUTABLE AND NOT "${file}" MATCHES "\\.a$")
      execute_process(COMMAND ${KVS_OTOOL_EXECUTABLE} -D "${file}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_QUIET)
      # The first line names the file. The second, when present, is the install name.
      string(REPLACE "\n" ";" lines "${out}")
      list(LENGTH lines line_count)
      if(rc EQUAL 0 AND line_count GREATER 1)
        list(GET lines 1 install_name)
        string(STRIP "${install_name}" install_name)
        if(NOT install_name STREQUAL "")
          set(identity "${install_name}")
        endif()
      endif()
    endif()
  elseif(CMAKE_OBJDUMP)
    execute_process(COMMAND ${CMAKE_OBJDUMP} -p "${file}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_QUIET)
    if(rc EQUAL 0 AND out MATCHES "\n[ \t]*SONAME[ \t]+([^ \t\n]+)")
      set(identity "${CMAKE_MATCH_1}")
    endif()
  endif()
  set(${identity_var} "${identity}" PARENT_SCOPE)
endfunction()

# With USE_AWS_LC=ON, stops the configure when a prebuilt dependency does not
# link the AWS-LC libraries this build uses.
#
#   check_awslc_dependency(<name> <pkg-config prefix> <library name> <build option> <ssl|crypto>)
#
# libwebsockets hands its SSL_CTX to AWS-LC (LwsApiCalls.c), so it must use the
# same libssl. A libsrtp that links another libcrypto puts a second libcrypto
# in the process and runs its SRTP crypto there, which in a FIPS build is
# outside the validated module.
#
# Every libssl and libcrypto the dependency links must match the identity of
# AWSLC_SSL_LIBRARY or AWSLC_CRYPTO_LIBRARY (see kvs_library_identity). The last
# argument names the library the dependency must link. A libsrtp that links no
# libcrypto at all only gets a warning, except in a FIPS build.
#
# When CMake cannot read the linkage (a static library, or no objdump or otool)
# the configure stops too, unless -DAWS_LC_ALLOW_UNVERIFIED_DEPENDENCIES=ON
# turns that into a warning.
function(check_awslc_dependency dep_name pkg_prefix lib_name build_option required)
  set(file_var KVS_AWSLC_CHECKED_${pkg_prefix}_LIBRARY)
  # Search again on every configure, so the result follows pkg-config.
  unset(${file_var} CACHE)
  find_library(${file_var} NAMES ${lib_name} HINTS ${${pkg_prefix}_LIBRARY_DIRS} NO_DEFAULT_PATH)
  if(NOT ${file_var})
    find_library(${file_var} NAMES ${lib_name})
  endif()
  set(dep_file "${${file_var}}")

  string(CONCAT fix_text
         "Build it from source with -D${build_option}=ON, or put the pkgconfig folder of a ${dep_name} "
         "built against this AWS-LC on PKG_CONFIG_PATH.")

  set(unverified_reason "")
  set(deps "")
  if(NOT dep_file)
    set(unverified_reason "CMake found no library file for ${lib_name}")
  elseif("${dep_file}" MATCHES "\\.a$")
    set(unverified_reason "${dep_file} is a static library, which records no linked libraries")
  else()
    kvs_read_linked_libraries("${dep_file}" deps deps_ok)
    if(NOT deps_ok)
      if(APPLE)
        set(unverified_reason "otool could not read ${dep_file}")
      else()
        set(unverified_reason "objdump could not read ${dep_file}")
      endif()
    endif()
  endif()

  if(NOT "${unverified_reason}" STREQUAL "")
    string(CONCAT text
           "USE_AWS_LC=ON, but CMake cannot tell which libssl and libcrypto the prebuilt ${dep_name} links: "
           "${unverified_reason}. ${dep_name} must be built against the same AWS-LC as this build. "
           "Build it from source with -D${build_option}=ON.")
    if(AWS_LC_ALLOW_UNVERIFIED_DEPENDENCIES)
      message(WARNING "${text}\nContinuing because AWS_LC_ALLOW_UNVERIFIED_DEPENDENCIES=ON.")
      return()
    endif()
    set(error_text "${text}\nTo continue without this check, pass -DAWS_LC_ALLOW_UNVERIFIED_DEPENDENCIES=ON.")
  else()
    kvs_library_identity("${AWSLC_SSL_LIBRARY}" awslc_ssl_identity)
    kvs_library_identity("${AWSLC_CRYPTO_LIBRARY}" awslc_crypto_identity)
    get_filename_component(awslc_ssl_real "${AWSLC_SSL_LIBRARY}" REALPATH)
    get_filename_component(awslc_crypto_real "${AWSLC_CRYPTO_LIBRARY}" REALPATH)

    set(tls_deps "")
    set(foreign_deps "")
    set(links_required FALSE)
    foreach(dep ${deps})
      get_filename_component(dep_base "${dep}" NAME)
      # Matches libssl.so.3, libssl.so, libssl-awslc.so.1 and libssl.3.dylib.
      # Does not match NSS's libssl3.so or glibc's libcrypt.
      set(kind "")
      if("${dep_base}" MATCHES "^lib(ssl|crypto)(-[A-Za-z0-9_]+)?(\\.[0-9]+)*\\.(so|dylib)(\\.[0-9]+)*$")
        set(kind "${CMAKE_MATCH_1}")
      endif()
      if("${kind}" STREQUAL "")
        continue()
      endif()
      list(APPEND tls_deps "${dep}")
      if("${kind}" STREQUAL "ssl")
        set(identity "${awslc_ssl_identity}")
        set(real "${awslc_ssl_real}")
      else()
        set(identity "${awslc_crypto_identity}")
        set(real "${awslc_crypto_real}")
      endif()
      set(same FALSE)
      if("${dep}" STREQUAL "${identity}")
        set(same TRUE)
      elseif(IS_ABSOLUTE "${dep}" AND EXISTS "${dep}")
        # ld records the full path when it links a library with no SONAME by path.
        get_filename_component(dep_real "${dep}" REALPATH)
        if("${dep_real}" STREQUAL "${real}")
          set(same TRUE)
        endif()
      endif()
      if(same)
        if("${kind}" STREQUAL "${required}")
          set(links_required TRUE)
        endif()
      else()
        list(APPEND foreign_deps "${dep}")
      endif()
    endforeach()
    string(REPLACE ";" " " tls_deps_text "${tls_deps}")

    if("${foreign_deps}" STREQUAL "" AND links_required)
      message(STATUS "${dep_name} links the AWS-LC in use: ${tls_deps_text} (${dep_file})")
      return()
    endif()

    if("${tls_deps}" STREQUAL "" AND "${required}" STREQUAL "crypto")
      # A libsrtp built with its own crypto, or with another crypto library
      # such as NSS (Ubuntu's libsrtp2). That puts no second libcrypto in the
      # process, but SRTP does not run in AWS-LC.
      string(REPLACE ";" " " deps_text "${deps}")
      set(reason "links no libcrypto, so its SRTP encryption does not use AWS-LC.")
      string(CONCAT details
             "  ${dep_name}: ${dep_file}\n"
             "  links: ${deps_text}\n")
      if(NOT USE_AWS_LC_FIPS)
        message(WARNING "The prebuilt ${dep_name} ${reason}\n${details}${fix_text}")
        return()
      endif()
      string(CONCAT error_text
             "USE_AWS_LC_FIPS=ON, but the prebuilt ${dep_name} ${reason} "
             "That encryption runs outside the AWS-LC FIPS module.\n${details}${fix_text}")
    else()
      if("${tls_deps}" STREQUAL "")
        set(tls_deps_text "no lib${required}")
      endif()
      string(CONCAT error_text
             "USE_AWS_LC=ON, but the prebuilt ${dep_name} is not built against the AWS-LC this build uses.\n"
             "  ${dep_name}: ${dep_file}\n"
             "  links: ${tls_deps_text}\n"
             "  AWS-LC in use: ${awslc_ssl_identity} ${awslc_crypto_identity} (${AWSLC_SSL_LIBRARY})\n"
             "${fix_text}")
    endif()
  endif()

  # Forget the cached results so the next configure searches again, for example
  # with a corrected PKG_CONFIG_PATH. pkg_check_modules() skips the search on a
  # re-run while its results are cached.
  unset(${file_var} CACHE)
  unset(__pkg_config_checked_${pkg_prefix} CACHE)
  unset(${pkg_prefix}_FOUND CACHE)
  unset(${pkg_prefix}_LIBRARY_DIRS CACHE)
  unset(pkgcfg_lib_${pkg_prefix}_${lib_name} CACHE)
  message(FATAL_ERROR "${error_text}")
endfunction()

# Returns a list of arguments that evaluate to true
function(count_true output_count_var)
  set(lst_len 0)
  foreach(option_var IN LISTS ARGN)
    if(${option_var})
      math(EXPR lst_len "${lst_len} + 1")
    endif()
  endforeach()
  set(${output_count_var} ${lst_len} PARENT_SCOPE)
endfunction()
