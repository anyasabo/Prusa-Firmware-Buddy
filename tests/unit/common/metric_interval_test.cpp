/// @file
#include <catch2/catch_test_macros.hpp>
#include "metric_interval.hpp"

#include <cstdint>

TEST_CASE("metric is due after its interval", "[metric]") {
    CHECK_FALSE(metric_interval_elapsed(999'999, 0, 1000));
    CHECK(metric_interval_elapsed(1'000'000, 0, 1000));
}

TEST_CASE("metric is due across the wrap of ticks_us", "[metric]") {
    const uint32_t last_us = UINT32_MAX - 500'000;
    CHECK_FALSE(metric_interval_elapsed(last_us + 999'999, last_us, 1000));
    CHECK(metric_interval_elapsed(last_us + 1'000'000, last_us, 1000));
}

TEST_CASE("metric is not due just before its last record", "[metric]") {
    // Another task can take its timestamp before the last record and enqueue it after.
    CHECK_FALSE(metric_interval_elapsed(4'500'000, 5'000'000, 1000));
}

TEST_CASE("metric is due after a gap of more than 35.8 minutes", "[metric]") {
    // ticks_us() wraps each 71.6 minutes. 2^31 us is 35.8 minutes.
    CHECK(metric_interval_elapsed(2'200'000'000, 0, 1000));
    CHECK(metric_interval_elapsed(5'000'000 + 3'000'000'000u, 5'000'000, 1000));
}

TEST_CASE("metric is due again 1 s before the wrap of its last record", "[metric]") {
    CHECK(metric_interval_elapsed(5'000'000 + (UINT32_MAX - 1'000'000u), 5'000'000, 1000));
    CHECK_FALSE(metric_interval_elapsed(5'000'000 + (UINT32_MAX - 999'999u), 5'000'000, 1000));
}

TEST_CASE("metric is due for a timestamp more than 1 s before its last record", "[metric]") {
    // A task that was pre-empted for more than 1 s records one more point.
    CHECK(metric_interval_elapsed(3'000'000, 5'000'000, 1000));
}

TEST_CASE("metric with the longest interval", "[metric]") {
    CHECK_FALSE(metric_interval_elapsed(65'534'999, 0, UINT16_MAX));
    CHECK(metric_interval_elapsed(65'535'000, 0, UINT16_MAX));
}
