#pragma once
// Test stub for src/common/marlin_client.hpp.

#include "fake_printer.hpp"

namespace marlin_client {
inline bool is_printing() { return fake_printer().printing; }
} // namespace marlin_client
