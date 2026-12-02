#pragma once
// Test stub: the printer values that the stub headers give to status_renderer.cpp. Each test sets
// them, and can change them between two chunks of one response.

#include <cstdint>
#include <optional>

struct FakePrinter {
    bool printing = false;
    bool has_job = false;
    float temp_bed = 60.0f;
    float target_bed = 60.0f;
    float temp_nozzle = 215.0f;
    float target_nozzle = 215.0f;
    float pos[3] = { 10.0f, 20.0f, 0.2f };
    std::optional<float> chamber_temp;
    std::optional<float> chamber_target;
};

FakePrinter &fake_printer();
