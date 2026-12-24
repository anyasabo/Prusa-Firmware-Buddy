/// @file
/// Tests of lib/printf, the printf implementation of the firmware.
///
/// The firmware redirects snprintf() and the other functions to the library with linker symbols (see lib/AddPrintf.cmake).
/// The unit tests of the callers use the printf of the host, so they do not find a problem in the library.
/// Here, the library is called under its own names.

#include <catch2/catch_test_macros.hpp>

#include <cinttypes>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

// Last, because it defines macros with the names of the standard functions
#include <printf/printf.h>

// The library needs it for printf_(), which the firmware does not use
extern "C" void _putchar(char) {}

namespace {

/// Formats with a limited buffer. It has no format attribute, so the compiler does not reject the unusual formats.
struct Result {
    std::string text;
    int returned;
};

Result format_n(size_t buffer_size, const char *fmt, ...) {
    std::vector<char> buffer(buffer_size + 1, '#');
    va_list args;
    va_start(args, fmt);
    const int returned = vsnprintf_(buffer.data(), buffer_size, fmt, args);
    va_end(args);
    // Nothing is written after the end of the buffer
    CHECK(buffer[buffer_size] == '#');
    return { buffer_size ? std::string(buffer.data()) : std::string(), returned };
}

std::string format(const char *fmt, ...) {
    char buffer[256];
    va_list args;
    va_start(args, fmt);
    const int returned = vsnprintf_(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    const std::string result(buffer);
    CHECK(returned == static_cast<int>(result.size()));
    return result;
}

/// Characters on the heap without a terminator. The address sanitizer finds each read after the last one.
std::vector<char> unterminated(std::string_view text) {
    std::vector<char> result(text.begin(), text.end());
    result.shrink_to_fit();
    return result;
}

void append_char(char character, void *arg) {
    static_cast<std::string *>(arg)->push_back(character);
}

} // namespace

TEST_CASE("printf: The precision of a string limits the read characters") {
    SECTION("precision from an argument") {
        const auto text = unterminated("abc");
        CHECK(format("[%.*s]", 3, text.data()) == "[abc]");
    }
    SECTION("precision in the format") {
        const auto text = unterminated("Tasknam");
        CHECK(format(",n=%.7s t=%i", text.data(), 1) == ",n=Tasknam t=1");
    }
    SECTION("precision 0") {
        const auto text = unterminated("a");
        CHECK(format("[%.*s]", 0, text.data() + 1) == "[]");
    }
    SECTION("the string is shorter than the precision") {
        CHECK(format("[%.*s]", 10, "abc") == "[abc]");
        CHECK(format("[%5.2s|%-5.2s]", "abc", "abc") == "[   ab|ab   ]");
    }
}

TEST_CASE("printf: A format that ends with an incomplete specifier") {
    auto fmt = unterminated("100%");
    fmt.push_back('\0');
    fmt.shrink_to_fit();
    CHECK(format_n(32, fmt.data()).text == "100");
}

TEST_CASE("printf: A fraction that rounds up to 1") {
    // The scaled fraction is exactly between two integers, and the carry goes into the whole part
    CHECK(format("%.2f", 0.995) == "1.00");
    CHECK(format("%.2f", -0.995) == "-1.00");
    CHECK(format("%.1f", 1.95) == "2.0");
    CHECK(format("%.3f", 0.9995) == "1.000");
    // No tie
    CHECK(format("%.2f", 0.996) == "1.00");
    CHECK(format("%.2f", 0.994) == "0.99");
}

TEST_CASE("printf: Width and precision of integers") {
    // The width is equal to the number of digits
    CHECK(format("%#4x", 0x1234) == "0x1234");
    CHECK(format("%#x", 0x1234) == "0x1234");
    CHECK(format("%#06x", 0x12) == "0x0012");
    CHECK(format("[%-6.3d]", 5) == "[005   ]");
    // Wider than the number buffer of the library (32)
    CHECK(format("%040d", 1) == std::string(39, '0') + "1");
    CHECK(format("%040.1f", 1.5) == std::string(37, '0') + "1.5");
}

TEST_CASE("printf: %e and %g") {
    // Metrics of the CAN time synchronization
    CHECK(format(" v=%.3e", 0.0) == " v=0.000e+00");
    CHECK(format(" v=%.3e", 100.0) == " v=1.000e+02");
    CHECK(format(" v=%.3e", -1.2345e-5) == " v=-1.234e-05");
    CHECK(format(" v=%e", 0.00012345678) == " v=1.234568e-04");
    // G-code from Connect
    CHECK(format("M141 S%g", 0.0) == "M141 S0");
    CHECK(format("M141 S%g", 35.0) == "M141 S35");
    CHECK(format("M141 S%g", 100.0) == "M141 S100");
}

TEST_CASE("printf: Pointers") {
    CHECK(format("%p", reinterpret_cast<void *>(static_cast<uintptr_t>(0x2000ABCD)))
        == "0x" + std::string((sizeof(void *) - 4) * 2, '0') + "2000abcd");
    CHECK(format("%p", nullptr) == "(nil)");
    CHECK(format("%s", static_cast<const char *>(nullptr)) == "(null)");
    // Different from the host: an empty std::string_view without data is not an empty text.
    CHECK(format("%.*s", 0, static_cast<const char *>(nullptr)) == "(null)");
}

TEST_CASE("printf: Floats in metrics, JSON, G-code and the GUI") {
    CHECK(format("v=%f", static_cast<double>(21.5f)) == "v=21.500000");
    CHECK(format("v=%f", static_cast<double>(-0.1f)) == "v=-0.100000");
    CHECK(format("v=%f", 0.0) == "v=0.000000");
    CHECK(format("\"%s\":%.*f", "temp_bed", 1, static_cast<double>(59.96f)) == "\"temp_bed\":60.0");
    CHECK(format("\"%s\":%.*f", "axis_z", 2, static_cast<double>(-0.004f)) == "\"axis_z\":-0.00");
    CHECK(format(" x=%.3f,y=%.3f", static_cast<double>(1.0005f), -12.3456) == " x=1.000,y=-12.346");
    CHECK(format("G1 X%f Y%f", 180.25, -3.0) == "G1 X180.250000 Y-3.000000");
    CHECK(format("M702 W2 T%.0f", 4.0) == "M702 W2 T4");
    CHECK(format("M1701 G%.0f", 16777215.0) == "M1701 G16777215");
    CHECK(format("% .3f|% .3f", 0.125, -0.125) == " 0.125|-0.125");
    CHECK(format("%1.0f g/%0.2f m", 12.4, 4.128) == "12 g/4.13 m");
    CHECK(format("%2.1f|%5.1f|%-6.1f|%06.1f", 2.25, 2.25, 2.25, -2.25) == "2.2|  2.2|2.2   |-002.2");
    CHECK(format("%.10f", 0.5) == "0.5000000000");
    CHECK(format("%.0f%%", 0.5) == "0%");
    CHECK(format("%.0f %.0f", 1.5, 2.5) == "2 2");
}

TEST_CASE("printf: Special floats") {
    CHECK(format("%f", std::numeric_limits<double>::quiet_NaN()) == "nan");
    CHECK(format("%.1f", std::numeric_limits<double>::infinity()) == "inf");
    CHECK(format("%.1f", -std::numeric_limits<double>::infinity()) == "-inf");
    // The sign of a zero and of a NaN is printed, as on the host
    CHECK(format("%.2f", -0.0) == "-0.00");
    CHECK(format("%f", std::copysign(std::numeric_limits<double>::quiet_NaN(), -1.0)) == "-nan");
    // Different from the host: values above PRINTF_MAX_FLOAT have an exponent
    CHECK(format("%f", 1e9) == "1000000000.000000");
    CHECK(format("%f", 1.5e9) == "1.500000e+09");
    CHECK(format("%.2f", -4294967296.0) == "-4.29e+09");
    CHECK(format("%.1f", 9.99e20) == "1.0e+21");
}

TEST_CASE("printf: Integers") {
    CHECK(format("%" PRIi64, std::numeric_limits<int64_t>::min()) == "-9223372036854775808");
    CHECK(format("%" PRIu64, std::numeric_limits<uint64_t>::max()) == "18446744073709551615");
    CHECK(format("%016" PRIx64, UINT64_C(0xabcdef)) == "0000000000abcdef");
    CHECK(format("%i %u", std::numeric_limits<int>::min(), std::numeric_limits<unsigned>::max()) == "-2147483648 4294967295");
    CHECK(format("%08x %" PRIu32 "i", 0xbeefu, UINT32_C(4000000000)) == "0000beef 4000000000i");
    CHECK(format("%zu", static_cast<size_t>(1234)) == "1234");
    CHECK(format("%02hhx:%02hhX:%hhu", 0x0a, 0xff, 200) == "0a:FF:200");
    CHECK(format("%hud %02hu:%02hu", 3, 4, 5) == "3d 04:05");
    CHECK(format("%i.%.3u", -1, 25u) == "-1.025");
    CHECK(format("[%3d|%-3d|%03d|%+d]", -5, -5, -5, 5) == "[ -5|-5 |-05|+5]");
}

TEST_CASE("printf: Text and characters") {
    CHECK(format("%c%i|%3s|%-5s|100%%", 'T', 1, "ab", "abc") == "T1| ab|abc  |100%");
}

TEST_CASE("printf: The return value with a short buffer") {
    auto result = format_n(4, "%s", "abcdef");
    CHECK(result.text == "abc");
    CHECK(result.returned == 6);

    result = format_n(7, "%s", "abcdef");
    CHECK(result.text == "abcdef");
    CHECK(result.returned == 6);

    result = format_n(1, "%i", 123);
    CHECK(result.text == "");
    CHECK(result.returned == 3);

    result = format_n(0, "%i", 123);
    CHECK(result.returned == 3);

    CHECK(vsnprintf_(nullptr, 0, "abc", va_list {}) == 3);
}

TEST_CASE("printf: fctprintf() sends the text without a terminator") {
    std::string output;
    const int returned = fctprintf(append_char, &output, "%u.%03us [%s - %s:%i] %s", 3u, 32u, "INFO ", "GUI", 4, "message");
    CHECK(output == "3.032s [INFO  - GUI:4] message");
    CHECK(returned == static_cast<int>(output.size()));
}
