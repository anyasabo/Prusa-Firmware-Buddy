#include <stdbool.h>
#include <stdlib.h>

// A test sets it to make the allocator fail, as on a printer without free heap.
bool decrypt_tests_fail_alloc = false;

// The mbedtls allocator of the firmware (heap.cpp).
void *calloc_fallible(size_t nmemb, size_t size) {
    if (decrypt_tests_fail_alloc) {
        return NULL;
    }
    return calloc(nmemb, size);
}
