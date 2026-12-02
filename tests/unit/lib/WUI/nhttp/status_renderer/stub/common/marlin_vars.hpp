#pragma once
// Test stub for src/common/marlin_vars.hpp: only the members that status_renderer.cpp reads.

#include "../fake_printer.hpp"

#include <cstdint>
#include <limits>
#include <optional>

namespace marlin_server {}

inline constexpr uint32_t TIME_TO_END_INVALID = std::numeric_limits<uint32_t>::max();

struct VirtualToolIndex {
    static std::optional<int> currently_selected_opt() { return 0; }
};

struct FakeHotend {
    float temp_nozzle;
    float target_nozzle;
    uint16_t heatbreak_fan_rpm = 0;
    uint16_t print_fan_rpm = 0;
};

struct FakeFlowFactor {
    int get() const { return 100; }
};

struct FakeVirtualTool {
    FakeFlowFactor flow_factor;
};

struct FakeMarlinVars {
    uint32_t time_to_end = TIME_TO_END_INVALID;
    uint32_t time_to_pause = TIME_TO_END_INVALID;
    uint16_t job_id = 0;
    float sd_percent_done = 0;
    uint32_t print_duration = 0;
    float temp_bed;
    float target_bed;
    float logical_curr_pos[3];
    int16_t print_speed = 100;
    FakeVirtualTool virtual_tools[1];
    FakeHotend hotend;

    FakeHotend &active_hotend() { return hotend; }
};

// The real function returns a reference to a shared object. A fresh copy of the fake values is
// enough here.
inline FakeMarlinVars &marlin_vars() {
    static FakeMarlinVars vars;
    const FakePrinter &p = fake_printer();
    vars.temp_bed = p.temp_bed;
    vars.target_bed = p.target_bed;
    vars.hotend.temp_nozzle = p.temp_nozzle;
    vars.hotend.target_nozzle = p.target_nozzle;
    for (int i = 0; i < 3; i++) {
        vars.logical_curr_pos[i] = p.pos[i];
    }
    return vars;
}
