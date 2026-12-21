/// @file
#pragma once

#include <cstdint>

/// True if the rate limit of a metric lets it record at @p now_us.
/// @p now_us and @p last_us are ticks_us() values, @p last_us is the time when the last point was queued.
inline bool metric_interval_elapsed(uint32_t now_us, uint32_t last_us, uint16_t min_interval_ms) {
    // Unsigned, so a gap of more than half the wrap of ticks_us() (35.8 minutes) is correct too.
    const uint32_t elapsed_us = now_us - last_us;
    // Another task can take its timestamp up to 1 s before the last record.
    if (elapsed_us > UINT32_MAX - 1'000'000u) {
        return false;
    }
    return elapsed_us >= 1000u * min_interval_ms;
}
