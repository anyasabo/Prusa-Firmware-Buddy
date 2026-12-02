#pragma once
// Test stub for src/feature/chamber/chamber.hpp: the reading and the target come from the test.

#include "../../fake_printer.hpp"

#include <optional>

using Temperature = float;

namespace buddy {
class Chamber {
public:
    std::optional<Temperature> current_temperature() const { return fake_printer().chamber_temp; }
    std::optional<Temperature> target_temperature() const { return fake_printer().chamber_target; }
};

inline Chamber &chamber() {
    static Chamber instance;
    return instance;
}
} // namespace buddy
