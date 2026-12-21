/// @file
#pragma once

#include "timing.h"

#include <cstdint>

/// True if the rate limit of a metric lets it record at @p now_us.
/// @p now_us and @p last_us are ticks_us() values, @p last_us is the time of the last record.
inline bool metric_interval_elapsed(uint32_t now_us, uint32_t last_us, uint16_t min_interval_ms) {
    return ticks_diff(now_us, last_us) >= 1000 * (int32_t)min_interval_ms;
}
