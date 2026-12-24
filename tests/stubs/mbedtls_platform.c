// The platform callbacks of mbedtls for host unit tests. The firmware has them in
// src/common/mbedtls_platform.cpp.
#include <stdlib.h>
#include <time.h>
#include <mbedtls/platform.h>
#include <mbedtls/platform_util.h>
#include <psa/crypto.h>

// Not secure: the unit tests need random numbers only for RSA blinding and ECC keys.
int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags, size_t *estimate_bits, unsigned char *output, size_t output_size) {
    if (flags != 0) {
        return PSA_ERROR_NOT_SUPPORTED;
    }
    for (size_t i = 0; i < output_size; i++) {
        output[i] = (unsigned char)rand();
    }
    *estimate_bits = 8 * output_size;
    return 0;
}

struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *tt, struct tm *tm_buf) {
    return gmtime_r(tt, tm_buf);
}

mbedtls_ms_time_t mbedtls_ms_time(void) {
    return (mbedtls_ms_time_t)time(NULL) * 1000;
}

// The mbedtls allocator of the firmware (heap.cpp). Weak: some tests give their own.
__attribute__((weak)) void *calloc_fallible(size_t nmemb, size_t size) {
    return calloc(nmemb, size);
}

// The firmware calls psa_crypto_init() once at boot (crypto_init() in src/common/mbedtls_platform.cpp),
// and the code that uses PSA does not call it. The unit tests call it before main(). The linker
// takes this file into each test that links the PSA core, because the core needs the entropy
// callback above.
__attribute__((constructor)) static void init_psa_crypto(void) {
    if (psa_crypto_init() != PSA_SUCCESS) {
        abort();
    }
}
