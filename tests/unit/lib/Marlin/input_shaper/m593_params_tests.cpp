#include <catch2/catch_test_macros.hpp>

#include <gcode/feature/input_shaper/M593_params.hpp>

using namespace input_shaper;

namespace {

// What M593_set_axis_config() does with the parameters.
std::optional<AxisConfig> apply(const AxisConfig &prev, const M593Params &params) {
    bool clamped;
    return get_axis_config(prev, clamp_frequency(params, clamped));
}

constexpr AxisConfig prev {
    .type = Type::mzv,
    .frequency = 56.f,
    .damping_ratio = 0.1f,
    .vibration_reduction = 20.f,
};

} // namespace

TEST_CASE("M593 F clamps the frequency to the safe range") {
    M593Params params {};
    params.axis.frequency = 500.f;
    bool clamped = false;
    CHECK(clamp_frequency(params, clamped).axis.frequency == frequency_safe_max);
    CHECK(clamped);

    params.axis.frequency = 3.f;
    CHECK(apply(prev, params)->frequency == frequency_safe_min);

    params.axis.frequency = 47.f;
    CHECK(apply(prev, params)->frequency == 47.f);
}

TEST_CASE("M593 F0 disables the input shaper") {
    M593Params params {};
    params.axis.frequency = 0.f;
    CHECK_FALSE(apply(prev, params).has_value());
}
