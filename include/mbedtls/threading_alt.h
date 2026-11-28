#pragma once
// The platform types of MBEDTLS_THREADING_ALT (crypto_config_ece.h). The functions are in
// src/common/mbedtls_platform.cpp. Only the sources of the mbedTLS library and that file include
// this header (through mbedtls/threading.h).

// FreeRTOS.h must be included before semphr.h
#include <FreeRTOS.h>
#include <semphr.h>

// A static FreeRTOS mutex: no heap.
typedef struct {
    SemaphoreHandle_t handle;
    StaticSemaphore_t storage;
} mbedtls_platform_mutex_t;

// TF-PSA-Crypto 1.1.2 uses no condition variable: only platform/threading.c names them. The
// firmware gives no implementation, so mbedtls_condition_variable_init() returns
// PSA_ERROR_BAD_STATE. If a later version uses them, that call fails and does not hang.
typedef struct {
    char unused;
} mbedtls_platform_condition_variable_t;
