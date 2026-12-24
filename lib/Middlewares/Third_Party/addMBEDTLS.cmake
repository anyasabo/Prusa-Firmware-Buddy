set(MBEDTLS_ROOT ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/mbedtls)
set(TF_PSA_CRYPTO_ROOT ${MBEDTLS_ROOT}/tf-psa-crypto)

# TF-PSA-Crypto: the same source lists as the CMakeLists.txt of each tf-psa-crypto directory. The
# configuration turns off what the firmware does not use, and --gc-sections removes the rest.
# mbedtls (library/): only the TLS client and X.509 files. The firmware has no TLS server, DTLS,
# X.509 write, CSR or CRL code.
file(
  GLOB
  TF_PSA_CRYPTO_SOURCES
  ${TF_PSA_CRYPTO_ROOT}/core/*.c
  ${TF_PSA_CRYPTO_ROOT}/drivers/builtin/src/*.c
  ${TF_PSA_CRYPTO_ROOT}/extras/*.c
  ${TF_PSA_CRYPTO_ROOT}/platform/*.c
  ${TF_PSA_CRYPTO_ROOT}/utilities/*.c
  )

add_library(
  mbedTLS
  ${TF_PSA_CRYPTO_SOURCES}
  ${TF_PSA_CRYPTO_ROOT}/drivers/p256-m/p256-m_driver_entrypoints.c
  ${TF_PSA_CRYPTO_ROOT}/drivers/p256-m/p256-m/p256-m.c
  ${MBEDTLS_ROOT}/library/ssl_ciphersuites.c
  ${MBEDTLS_ROOT}/library/ssl_client.c
  ${MBEDTLS_ROOT}/library/ssl_msg.c
  ${MBEDTLS_ROOT}/library/ssl_tls.c
  ${MBEDTLS_ROOT}/library/ssl_tls12_client.c
  ${MBEDTLS_ROOT}/library/ssl_tls13_client.c
  ${MBEDTLS_ROOT}/library/ssl_tls13_generic.c
  ${MBEDTLS_ROOT}/library/ssl_tls13_keys.c
  ${MBEDTLS_ROOT}/library/x509.c
  ${MBEDTLS_ROOT}/library/x509_crt.c
  ${MBEDTLS_ROOT}/library/x509_oid.c
  )

# The MULADDC assembly in bignum_core.c clobbers r7, which is the frame pointer on Thumb-1. mbedtls
# only guards against this at -O0 (assuming any -Ox implies -fomit-frame-pointer), so opt this one
# file back out for builds that pass -fno-omit-frame-pointer.
set_source_files_properties(
  ${TF_PSA_CRYPTO_ROOT}/drivers/builtin/src/bignum_core.c PROPERTIES COMPILE_OPTIONS
                                                                     -fomit-frame-pointer
  )

if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
  set_source_files_properties(
    ${TF_PSA_CRYPTO_ROOT}/drivers/builtin/src/chacha20.c
    ${TF_PSA_CRYPTO_ROOT}/drivers/builtin/src/poly1305.c PROPERTIES COMPILE_OPTIONS -O2
    )
endif()

target_include_directories(
  mbedTLS
  PUBLIC ${MBEDTLS_ROOT}/include ${TF_PSA_CRYPTO_ROOT}/include
         ${TF_PSA_CRYPTO_ROOT}/drivers/builtin/include ${TF_PSA_CRYPTO_ROOT}/drivers/p256-m
  PRIVATE ${MBEDTLS_ROOT}/library
          ${TF_PSA_CRYPTO_ROOT}/core
          ${TF_PSA_CRYPTO_ROOT}/dispatch
          ${TF_PSA_CRYPTO_ROOT}/extras
          ${TF_PSA_CRYPTO_ROOT}/platform
          ${TF_PSA_CRYPTO_ROOT}/utilities
          ${TF_PSA_CRYPTO_ROOT}/drivers/builtin/src
  )

target_compile_definitions(
  mbedTLS
  PUBLIC MBEDTLS_CONFIG_FILE=\"${CMAKE_SOURCE_DIR}/include/mbedtls/cipher_config_ece.h\"
         TF_PSA_CRYPTO_CONFIG_FILE=\"${CMAKE_SOURCE_DIR}/include/mbedtls/crypto_config_ece.h\"
  )

# The configuration includes <option/has_e2ee_support.h>.
target_include_directories(mbedTLS PUBLIC ${CMAKE_BINARY_DIR}/include)

# MBEDTLS_THREADING_ALT (E2EE builds): threading_alt.h is in include/mbedtls and uses FreeRTOS. The
# unit tests use MBEDTLS_THREADING_PTHREAD.
if(HAS_E2EE_SUPPORT AND CMAKE_CROSSCOMPILING)
  target_include_directories(mbedTLS PUBLIC ${CMAKE_SOURCE_DIR}/include/mbedtls)
  target_link_libraries(mbedTLS PUBLIC FreeRTOS::FreeRTOS)
endif()
