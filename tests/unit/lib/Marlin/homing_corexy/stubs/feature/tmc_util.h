#pragma once
#include <cstdint>
// The fake world does not model the stall timing of the TMC driver.
inline uint32_t get_homing_stall_threshold_xy(float) { return 0; }
