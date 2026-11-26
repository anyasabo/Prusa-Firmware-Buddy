#include "time_mock.h"

namespace {

// in milliseconds
uint32_t mock_time = 0;

} // namespace

void set_time_ms(uint32_t now) {
    mock_time = now;
}

void advance_time_ms(uint32_t by) {
    mock_time += by;
}

extern "C" {

uint32_t ticks_ms() {
    return mock_time;
}
}
