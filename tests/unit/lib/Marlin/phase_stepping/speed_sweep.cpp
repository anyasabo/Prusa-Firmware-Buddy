#include <catch2/catch_test_macros.hpp>
#include <speed_sweep.hpp>

#include <array>
#include <bitset>
#include <cstddef>
#include <expected>
#include <optional>
#include <vector>

using namespace phase_stepping;

namespace {

using Magnitudes = std::vector<float>;

enum class Error {
    capture_failed,
    analysis_failed,
};

// Bytes of samples held by all live FakeMeasurement objects.
std::size_t live_sample_bytes = 0;

struct FakeMeasurement {
    std::vector<float> samples;

    FakeMeasurement() = default;
    FakeMeasurement(const FakeMeasurement &) = delete;
    FakeMeasurement &operator=(const FakeMeasurement &) = delete;
    ~FakeMeasurement() {
        live_sample_bytes -= samples.size() * sizeof(float);
    }
};

constexpr std::size_t forward_len = 37;
constexpr std::size_t backward_len = 29; // Shorter: the combined length is from the forward direction

std::vector<float> make_samples(SweepDirection dir) {
    const bool forward = dir == SweepDirection::Up;
    std::vector<float> samples(forward ? forward_len : backward_len);
    for (std::size_t i = 0; i < samples.size(); i++) {
        samples[i] = forward ? 0.1f * i + 0.3f : 1.7f / (i + 1);
    }
    return samples;
}

std::array<Magnitudes, 2> make_analysis(const std::vector<float> &samples, int harmonic) {
    Magnitudes up(samples.size()), down(samples.size());
    for (std::size_t i = 0; i < samples.size(); i++) {
        up[i] = samples[i] * harmonic + 0.01f * i;
        down[i] = samples[i] / harmonic - 0.003f * i;
    }
    return { up, down };
}

// The sum that the firmware computed before the change, written out.
std::vector<HarmonicT<Magnitudes>> reference_sum(const std::bitset<4> &enabled) {
    const auto forward = make_samples(SweepDirection::Up);
    const auto backward = make_samples(SweepDirection::Down);
    std::vector<HarmonicT<Magnitudes>> result;
    for (int harmonic = 1; harmonic <= 4; harmonic++) {
        if (!enabled[harmonic - 1]) {
            continue;
        }
        const auto [fwd_up, fwd_down] = make_analysis(forward, harmonic);
        const auto [bwd_up, bwd_down] = make_analysis(backward, harmonic);
        Magnitudes combined(fwd_up.size());
        for (std::size_t i = 0; i < combined.size(); i++) {
            combined[i] += fwd_up[i] + fwd_down[i];
        }
        for (std::size_t i = 0; i < std::min(combined.size(), bwd_up.size()); i++) {
            combined[i] += bwd_up[i] + bwd_down[i];
        }
        result.push_back({ harmonic, combined });
    }
    return result;
}

} // namespace

TEST_CASE("combine_speed_sweeps") {
    const std::bitset<4> enabled = 0b1010; // Harmonics 2 and 4, as on the CORE One L
    live_sample_bytes = 0;
    std::optional<std::size_t> forward_bytes_at_backward_capture;

    auto capture = [&](SweepDirection dir, FakeMeasurement &measurement) -> std::expected<void, Error> {
        if (dir == SweepDirection::Down) {
            forward_bytes_at_backward_capture = live_sample_bytes;
        }
        measurement.samples = make_samples(dir);
        live_sample_bytes += measurement.samples.size() * sizeof(float);
        return {};
    };
    auto analyse = [&](const FakeMeasurement &measurement, SweepDirection, int harmonic) -> std::expected<std::array<Magnitudes, 2>, Error> {
        return make_analysis(measurement.samples, harmonic);
    };

    SECTION("forward samples are freed before the backward capture") {
        auto result = combine_speed_sweeps<FakeMeasurement, Magnitudes, Error>(enabled, capture, analyse);
        REQUIRE(result.has_value());
        REQUIRE(forward_bytes_at_backward_capture.has_value());
        CHECK(*forward_bytes_at_backward_capture == 0);
    }

    SECTION("result is the sum of both directions") {
        auto result = combine_speed_sweeps<FakeMeasurement, Magnitudes, Error>(enabled, capture, analyse);
        REQUIRE(result.has_value());
        const auto expected = reference_sum(enabled);
        REQUIRE(result->size() == expected.size());
        for (std::size_t h = 0; h < expected.size(); h++) {
            CHECK((*result)[h].harmonic == expected[h].harmonic);
            // Exact comparison: the order of the float additions must not change.
            CHECK((*result)[h].value == expected[h].value);
        }
    }

    SECTION("capture error is returned") {
        auto failing_capture = [&](SweepDirection dir, FakeMeasurement &measurement) -> std::expected<void, Error> {
            if (dir == SweepDirection::Down) {
                return std::unexpected(Error::capture_failed);
            }
            return capture(dir, measurement);
        };
        auto result = combine_speed_sweeps<FakeMeasurement, Magnitudes, Error>(enabled, failing_capture, analyse);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error() == Error::capture_failed);
    }

    SECTION("analysis error is returned") {
        auto failing_analyse = [&](const FakeMeasurement &, SweepDirection, int) -> std::expected<std::array<Magnitudes, 2>, Error> {
            return std::unexpected(Error::analysis_failed);
        };
        auto result = combine_speed_sweeps<FakeMeasurement, Magnitudes, Error>(enabled, capture, failing_analyse);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error() == Error::analysis_failed);
    }

    CHECK(live_sample_bytes == 0);
}
