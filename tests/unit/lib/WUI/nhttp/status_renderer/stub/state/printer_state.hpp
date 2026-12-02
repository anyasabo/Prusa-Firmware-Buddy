#pragma once
// Test stub for src/state/printer_state.hpp.

#include "../fake_printer.hpp"

namespace printer_state {
enum class DeviceState {
    Idle,
    Printing,
};

inline DeviceState get_state(bool = false) {
    return fake_printer().printing ? DeviceState::Printing : DeviceState::Idle;
}

inline bool has_job() { return fake_printer().has_job; }

inline const char *to_str(DeviceState state) {
    return state == DeviceState::Printing ? "PRINTING" : "IDLE";
}
} // namespace printer_state
