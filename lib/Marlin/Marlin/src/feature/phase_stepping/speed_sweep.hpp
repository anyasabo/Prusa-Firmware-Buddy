#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <expected>
#include <vector>

// Motion-free part of the speed sweep analysis. It is kept apart from
// calibration.cpp so that it can be compiled and tested on the host.

namespace phase_stepping {

template <typename T>
struct HarmonicT {
    int harmonic = 0;
    T value = {};
};

enum class SweepDirection {
    Up,
    Down
};

/// Capture the speed sweep in both directions and combine the analyses into
/// one signal per enabled harmonic.
///
/// - capture(SweepDirection, Measurement &) -> std::expected<void, Error>
///   Fills a default-constructed measurement in place (it may hold views
///   into itself, so it is never moved).
/// - analyse(const Measurement &, SweepDirection, int harmonic)
///   -> std::expected<std::array<Magnitudes, 2>, Error>
///   Returns the magnitudes of the up and down ramp of the measurement.
///
/// The combined signal of a harmonic is the sum of both ramps of both
/// directions. Its length is given by the forward (Up) direction. Each
/// direction is captured and analysed for all harmonics before the next
/// direction is captured, so only one measurement is in memory at a time.
template <typename Measurement, typename Magnitudes, typename Error, std::size_t N, typename Capture, typename Analyse>
std::expected<std::vector<HarmonicT<Magnitudes>>, Error> combine_speed_sweeps(
    const std::bitset<N> &enabled_harmonics, Capture &&capture, Analyse &&analyse) {
    std::vector<HarmonicT<Magnitudes>> harmonic_signals;
    for (SweepDirection dir : { SweepDirection::Up, SweepDirection::Down }) {
        // Only one measurement is alive at a time: the samples of a direction
        // are freed before the next capture. They are the largest allocation
        // of the calibration (about 15 KB per direction on the CORE One L).
        Measurement measurement;
        if (auto res = capture(dir, measurement); !res) {
            return std::unexpected(res.error());
        }

        std::size_t signal_idx = 0;
        for (int harmonic = 1; harmonic <= static_cast<int>(N); harmonic++) {
            if (!enabled_harmonics[harmonic - 1]) {
                continue;
            }

            auto analysis = analyse(measurement, dir, harmonic);
            if (!analysis) {
                return std::unexpected(analysis.error());
            }
            const auto &[up, down] = *analysis;

            if (dir == SweepDirection::Up) {
                harmonic_signals.emplace_back(harmonic, Magnitudes {});
                harmonic_signals.back().value.resize(up.size());
            }

            Magnitudes &combined = harmonic_signals[signal_idx++].value;
            const std::size_t samples = std::min(combined.size(), up.size());
            for (std::size_t i = 0; i < samples; i++) {
                combined[i] += up[i] + down[i];
            }
        }
    }
    return harmonic_signals;
}

} // namespace phase_stepping
