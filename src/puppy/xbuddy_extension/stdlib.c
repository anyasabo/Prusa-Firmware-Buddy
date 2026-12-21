/// @file
#include <sys/reent.h>
#include <sys/stat.h>

#include "hal.h"

// For now, let's compile with stdlib and suffer these functions.
// Buildsystem is not yet ready for -nostdlib

void abort() {
    hal_panic();
}

int _close_r(struct _reent *, int) {
    hal_panic();
}

_off_t _lseek_r(struct _reent *, int, _off_t, int) {
    hal_panic();
}

_ssize_t _read_r(struct _reent *, int, void *, size_t) {
    hal_panic();
}

_ssize_t _write_r(struct _reent *, int, const void *, size_t) {
    hal_panic();
}

int _fstat(int, struct stat *) {
    hal_panic();
}

int _isatty(int) {
    hal_panic();
}

// The firmware never returns from main(), so no exit handler ever runs. Without these
// stubs, the newlib of GCC 16 (crt0 and the destructor of each function-local static)
// links its exit handler tables: approximately 420 B of RAM, which this MCU does not have.
int atexit(void (*)(void)) {
    return 0;
}

int __cxa_atexit(void (*)(void *), void *, void *) {
    return 0;
}
