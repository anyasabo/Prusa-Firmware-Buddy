// Tests of the real lib/WUI/nhttp/status_renderer.cpp (the JSON of GET /api/v1/status). The stub
// headers in stub/ replace marlin_vars, printer_state, the transfer monitor and the chamber. The
// target status_renderer_tests uses HAS_CHAMBER_API on, status_renderer_no_chamber_tests uses it
// off.

#include <status_renderer.h>

#include "fake_printer.hpp"

#include <option/has_chamber_api.h>

#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <string>
#include <vector>

// The two targets share this file. A prefix keeps the CTest names unique.
#if HAS_CHAMBER_API()
    #define NAME(text) "status, chamber API: " text
#else
    #define NAME(text) "status, no chamber API: " text
#endif

using json::JsonResult;
using nhttp::handler::StatusRenderer;
using std::string;

FakePrinter &fake_printer() {
    static FakePrinter printer;
    return printer;
}

namespace {

struct Rendered {
    JsonResult result;
    string json;
};

// Render the whole response in chunks of chunk_size bytes, as the HTTP server does. Call
// between_chunks after each chunk that is not the last.
Rendered render(
    size_t chunk_size, const std::function<void()> &between_chunks = [] {}) {
    StatusRenderer renderer(std::nullopt);
    string out;
    std::vector<uint8_t> buffer(chunk_size);
    for (;;) {
        const auto [result, written] = renderer.render(buffer.data(), buffer.size());
        out.append(reinterpret_cast<const char *>(buffer.data()), written);
        if (result != JsonResult::Incomplete) {
            return { result, out };
        }
        between_chunks();
    }
}

Rendered render_whole() {
    return render(4096);
}

void reset_printer() {
    fake_printer() = FakePrinter {};
}

const string prefix = R"({"storage":{"path":"/usb/","name":"usb","read_only":false},)"
                      R"("printer":{"state":"IDLE","temp_bed":60.0,"target_bed":60.0,"temp_nozzle":215.0,"target_nozzle":215.0,)";
const string suffix = R"("axis_z":0.2,"axis_x":10.0,"axis_y":20.0,"flow":100,"speed":100,"fan_hotend":0,"fan_print":0}})";

// The longest single token of the response. A smaller chunk gives BufferTooSmall.
constexpr size_t min_chunk = 32;

} // namespace

#if HAS_CHAMBER_API()

TEST_CASE(NAME("chamber reading and target")) {
    reset_printer();
    fake_printer().chamber_temp = 35.44f;
    fake_printer().chamber_target = 45.0f;

    const auto r = render_whole();
    REQUIRE(r.result == JsonResult::Complete);
    CHECK(r.json == prefix + R"("temp_chamber":35.4,"target_chamber":45.0,)" + suffix);
}

TEST_CASE(NAME("no chamber target renders target_chamber 0")) {
    reset_printer();
    fake_printer().chamber_temp = 23.0f;
    fake_printer().chamber_target = std::nullopt;

    const auto r = render_whole();
    REQUIRE(r.result == JsonResult::Complete);
    CHECK(r.json == prefix + R"("temp_chamber":23.0,"target_chamber":0.0,)" + suffix);
}

TEST_CASE(NAME("no chamber reading omits temp_chamber")) {
    reset_printer();
    fake_printer().chamber_temp = std::nullopt;
    fake_printer().chamber_target = 40.0f;

    const auto r = render_whole();
    REQUIRE(r.result == JsonResult::Complete);
    CHECK(r.json == prefix + R"("target_chamber":40.0,)" + suffix);
}

TEST_CASE(NAME("each chunk size gives the same JSON")) {
    reset_printer();
    fake_printer().chamber_temp = 35.0f;
    fake_printer().chamber_target = 45.0f;
    const string whole = render_whole().json;

    for (size_t chunk = min_chunk; chunk <= whole.size() + 1; chunk++) {
        INFO("chunk size " << chunk);
        const auto r = render(chunk);
        REQUIRE(r.result == JsonResult::Complete);
        CHECK(r.json == whole);
    }
}

TEST_CASE(NAME("a chamber reading lost between chunks never gives a fake 0")) {
    size_t aborts = 0;
    for (size_t chunk = min_chunk; chunk <= 400; chunk++) {
        INFO("chunk size " << chunk);
        reset_printer();
        fake_printer().chamber_temp = 35.0f;
        fake_printer().chamber_target = 45.0f;

        const auto r = render(chunk, [] { fake_printer().chamber_temp = std::nullopt; });
        CHECK(r.json.find(R"("temp_chamber":0)") == string::npos);
        if (r.result == JsonResult::Complete) {
            CHECK(r.json.find("\"target_chamber\":45.0,\"axis_z\"") != string::npos);
        } else {
            // The renderer stops the response, the HTTP server closes the connection.
            CHECK(r.result == JsonResult::Abort);
            aborts++;
        }
    }
    // Some chunk size must stop exactly at temp_chamber, or the test does not check the guard.
    CHECK(aborts > 0);
}

#else

TEST_CASE(NAME("no chamber fields without HAS_CHAMBER_API")) {
    reset_printer();
    fake_printer().chamber_temp = 35.0f;
    fake_printer().chamber_target = 45.0f;

    const auto r = render_whole();
    REQUIRE(r.result == JsonResult::Complete);
    CHECK(r.json == prefix + suffix);
}

#endif

TEST_CASE(NAME("axis_x and axis_y only when not printing")) {
    reset_printer();
    fake_printer().printing = true;
    fake_printer().chamber_temp = std::nullopt;

    const auto r = render_whole();
    REQUIRE(r.result == JsonResult::Complete);
    CHECK(r.json.find("\"state\":\"PRINTING\"") != string::npos);
    CHECK(r.json.find("axis_x") == string::npos);
    CHECK(r.json.find("axis_y") == string::npos);
}
