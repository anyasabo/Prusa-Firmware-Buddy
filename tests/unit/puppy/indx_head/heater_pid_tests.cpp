/// Host tests of the heater control in heater.cpp. The test replaces the HAL: the ADC gives a
/// ringdown of a present nozzle, so update() applies the power of the controller.
#include <heater.hpp>

#include <app.hpp>
#include <hal.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <limits>

namespace {

constexpr uint16_t dc_offset = 2000;
constexpr int period_samples = 16; // interval 16 * 14 = 224 MCU cycles, in the valid range
unsigned adc_starts = 0;

/// A triangle ringdown that decays by 40 % in each cycle. The peak values include the DC offset,
/// so the decay of the analysis is approximately 0.15: a present nozzle.
void fill_ringdown(uint16_t *samples, uint32_t length) {
    for (uint32_t i = 0; i < length; ++i) {
        samples[i] = dc_offset;
    }
    constexpr int half = period_samples / 2;
    double amplitude = 1200;
    for (uint32_t i = 5; i + period_samples <= length; i += period_samples) {
        for (int j = 0; j < period_samples; ++j) {
            const int k = j % half;
            const int tri = (k <= half / 2) ? k : half - k;
            const int v = static_cast<int>(amplitude) * tri / (half / 2);
            samples[i + j] = static_cast<uint16_t>(j < half ? dc_offset - v : dc_offset + v);
        }
        amplitude *= 0.6;
    }
}

} // namespace

HAL_StatusTypeDef HAL_ADC_Start_DMA(ADC_HandleTypeDef *, uint32_t *data, uint32_t length) {
    // measure() starts the ADC twice: first for the DC offset, then for the ringdown.
    auto *samples = reinterpret_cast<uint16_t *>(data);
    if (adc_starts++ % 2 == 0) {
        for (uint32_t i = 0; i < length; ++i) {
            samples[i] = dc_offset;
        }
    } else {
        fill_ringdown(samples, length);
    }
    return HAL_OK;
}
HAL_StatusTypeDef HAL_ADC_Stop_DMA(ADC_HandleTypeDef *) { return HAL_OK; }
uint32_t HAL_GetTick() { return 0; } // The analysis stays current, so the heater measures only once.

namespace hal {
void config_adc_default() {}
void config_adc_induction_heater() {}
namespace peripherals {
    ADC_HandleTypeDef hadc1;
    freertos::BinarySemaphore adc_semaphore;
} // namespace peripherals
} // namespace hal

namespace freertos {
BinarySemaphore::BinarySemaphore() = default;
BinarySemaphore::~BinarySemaphore() = default;
bool BinarySemaphore::try_acquire_for(uint32_t) { return true; }
} // namespace freertos

namespace app {
void set_nozzle_present(indx_head::NozzlePresence) {}
void set_ringdown_decay(int16_t) {}
} // namespace app

namespace {

constexpr int32_t target = 250 * 100;

/// A heater in PID mode at the target, with an integral of approximately 0. The target moves with
/// the temperature, so the error stays 0. Each step is below the 48.7 °C that overflows the D term.
void settle_at_target(InductionHeater &heater) {
    heater.heater_control(2600, 2500);
    for (int32_t t = 2600; t <= target; t += 100) {
        heater.heater_control(t, t);
    }
    heater.heater_control(target, target);
    REQUIRE(int { heater.current_pwm() } == 0);
}

} // namespace

TEST_CASE("indx_head heater: the ringdown stub gives a present nozzle", "[indx_head][heater]") {
    InductionHeater heater;
    heater.heater_control(target, 2500); // turbo
    CHECK(int { heater.current_pwm() } >= 254);
}

TEST_CASE("indx_head heater: the first step after off has no D term", "[indx_head][heater]") {
    // M104 S0 at 250 °C, then a target of 200 °C while the nozzle is still at 245 °C. The last
    // temperature from before the off (250 °C) gives a D term of +5 °C in one step: the limited
    // power to a nozzle 45 °C above the target.
    InductionHeater heater;
    settle_at_target(heater);
    heater.heater_control(0, target);
    heater.heater_control(0, 24800);
    heater.heater_control(20000, 24500);
    CHECK(int { heater.current_pwm() } == 0);
}

TEST_CASE("indx_head heater: a large temperature jump does not overflow the PID", "[indx_head][heater]") {
    // The fixed_16_16 products are int32_t. The raw value of the D gain is approximately 441'000,
    // so a change of more than 48.7 °C in one step overflows. The TPIS filter passes a jump below
    // 50 °C at once, and any jump after 3 readings.
    SECTION("up, in PID mode") {
        InductionHeater heater;
        settle_at_target(heater);
        const int32_t jump = GENERATE(4900, 4999, 7767);
        heater.heater_control(target, target + jump);
        CHECK(int { heater.current_pwm() } == 0);
    }
    SECTION("down, from far above the target") {
        InductionHeater heater;
        settle_at_target(heater);
        for (int32_t t = target; t <= 32700; t += 100) {
            heater.heater_control(target, t);
        }
        REQUIRE(int { heater.current_pwm() } == 0);
        // A fall from 327 °C to 278 °C: the D term of a fall is positive and saturates the output.
        // An overflow gives it the wrong sign, and the output 0.
        heater.heater_control(target, 27800);
        CHECK(int { heater.current_pwm() } > 0);
    }
    SECTION("the int16_t limits after boot") {
        InductionHeater heater;
        heater.heater_control(30000, std::numeric_limits<int16_t>::max());
        CHECK(int { heater.current_pwm() } == 0);
        heater.heater_control(30000, std::numeric_limits<int16_t>::min());
        CHECK(int { heater.current_pwm() } >= 254);
        heater.heater_control(30000, std::numeric_limits<int16_t>::max());
        CHECK(int { heater.current_pwm() } == 0);
    }
}
