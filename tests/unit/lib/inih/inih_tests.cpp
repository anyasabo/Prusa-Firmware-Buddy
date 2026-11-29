// Tests of inih (lib/inih) with the firmware configuration (lib/AddInih.cmake and the Prusa changes
// in lib/inih/ini.h and ini.c). The callers need these semantics:
// - src/common/ini_handler.cpp (network and Wi-Fi settings, lib/WUI/wui_api.cpp)
// - src/connect/marlin_printer.cpp (Prusa Connect settings)
// - src/gui/screen_home.cpp (the Wi-Fi check of the home screen)
// All of them read /usb/prusa_printer_settings.ini with ini_parse() and accept the file only if
// ini_parse() returns 0. The tests read the text through a FILE and fgets(), as ini_parse() does.

#include <catch2/catch_test_macros.hpp>

#include <ini.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ostream>
#include <string>
#include <vector>

namespace {

struct Entry {
    std::string section;
    std::string name;
    std::string value;

    bool operator==(const Entry &) const = default;
};

std::ostream &operator<<(std::ostream &os, const Entry &e) {
    return os << '[' << e.section << "] " << e.name << " = \"" << e.value << '"';
}

struct Result {
    int rc;
    std::vector<Entry> entries;
};

int collect(void *user, const char *section, const char *name, const char *value) {
    static_cast<std::vector<Entry> *>(user)->push_back({ section, name, value });
    return 1;
}

Result parse(const std::string &text) {
    Result result { -100, {} };
    FILE *file = fmemopen(const_cast<char *>(text.data()), text.size(), "r");
    REQUIRE(file != nullptr);
    result.rc = ini_parse_file(file, collect, &result.entries);
    fclose(file);
    return result;
}

} // namespace

TEST_CASE("inih: quotes around a value are removed", "[inih]") {
    const auto r = parse("[wifi]\n"
                         "ssid = \" My Home \"\n"
                         "psk='pass word'\n"
                         "a = \"mixed'\n"
                         "b = \"\n"
                         "c = x\"y\"\n");
    CHECK(r.rc == 0);
    const std::vector<Entry> expected {
        { "wifi", "ssid", " My Home " },
        { "wifi", "psk", "pass word" },
        { "wifi", "a", "\"mixed'" }, // the quotes are not a pair: no change
        { "wifi", "b", "" }, // one quote character is a pair with itself
        { "wifi", "c", "x\"y\"" }, // only quotes at the two ends are removed
    };
    CHECK(r.entries == expected);
}

TEST_CASE("inih: only # starts a comment", "[inih]") {
    SECTION("a semicolon is part of the value") {
        const auto r = parse("[network]\n"
                             "dns4=1.1.1.1;8.8.8.8\n"
                             "dns6 = a ; b\n");
        CHECK(r.rc == 0);
        const std::vector<Entry> expected {
            { "network", "dns4", "1.1.1.1;8.8.8.8" },
            { "network", "dns6", "a ; b" },
        };
        CHECK(r.entries == expected);
    }

    SECTION("# after a space is an inline comment, # in a word is not") {
        const auto r = parse("# a comment line\n"
                             "[network]\n"
                             "hostname=prusa # inline comment\n"
                             "web=1#2\n");
        CHECK(r.rc == 0);
        const std::vector<Entry> expected {
            { "network", "hostname", "prusa" },
            { "network", "web", "1#2" },
        };
        CHECK(r.entries == expected);
    }

    SECTION("a line that starts with a semicolon is an error") {
        const auto r = parse("[network]\n"
                             "; not a comment\n"
                             "web=1\n");
        CHECK(r.rc == 2);
        const std::vector<Entry> expected { { "network", "web", "1" } };
        CHECK(r.entries == expected);
    }
}

TEST_CASE("inih: a UTF-8 BOM at the start is ignored", "[inih]") {
    const auto r = parse("\xEF\xBB\xBF[wifi]\nssid=Home\n");
    CHECK(r.rc == 0);
    const std::vector<Entry> expected { { "wifi", "ssid", "Home" } };
    CHECK(r.entries == expected);
}

TEST_CASE("inih: CRLF line ends", "[inih]") {
    const auto r = parse("[service::connect]\r\n"
                         "hostname = connect.example.com\r\n"
                         "port = 8080\r\n");
    CHECK(r.rc == 0);
    const std::vector<Entry> expected {
        { "service::connect", "hostname", "connect.example.com" },
        { "service::connect", "port", "8080" },
    };
    CHECK(r.entries == expected);
}

TEST_CASE("inih: a continuation line gives a second value of the name", "[inih]") {
    // INI_ALLOW_MULTILINE: the handler gets the continuation line as a second value of the name.
    // Since r56 (upstream #140), inih also removes an inline comment from a continuation line.
    const auto r = parse("[network]\n"
                         "dns4=1.1.1.1\n"
                         "  8.8.8.8 # the second server\n");
    CHECK(r.rc == 0);
    const std::vector<Entry> expected {
        { "network", "dns4", "1.1.1.1" },
        { "network", "dns4", "8.8.8.8" },
    };
    CHECK(r.entries == expected);
}

TEST_CASE("inih: line length limit", "[inih]") {
    // fgets() reads a maximum of INI_MAX_LINE - 1 bytes, including the line end. With the default
    // INI_MAX_LINE of 200, the longest line is 198 characters with LF, or 197 with CRLF.
    const size_t max_lf = INI_MAX_LINE - 2;

    SECTION("the longest line with LF is accepted") {
        const std::string name = "token";
        const std::string value(max_lf - name.size() - 1, 'v');
        const auto r = parse("[s]\n" + name + "=" + value + "\n");
        CHECK(r.rc == 0);
        const std::vector<Entry> expected { { "s", name, value } };
        CHECK(r.entries == expected);
    }

    SECTION("the longest line with CRLF is accepted") {
        const std::string name = "token";
        const std::string value(max_lf - 1 - name.size() - 1, 'v');
        const auto r = parse("[s]\r\n" + name + "=" + value + "\r\n");
        CHECK(r.rc == 0);
        const std::vector<Entry> expected { { "s", name, value } };
        CHECK(r.entries == expected);
    }

    // inih gives the part of a long line that is in the buffer to the handler, discards the rest of
    // the line and returns an error. The callers ignore the file, thus a cut value is not used.
    SECTION("a line with LF that is 1 character too long fails the file") {
        const std::string value(max_lf - 5, 'v');
        const auto r = parse("[s]\ntoken=" + value + "\nport=80\n");
        CHECK(r.rc == 2);
        const std::vector<Entry> expected { { "s", "token", value }, { "s", "port", "80" } };
        CHECK(r.entries == expected);
    }

    SECTION("a line with CRLF that is 1 character too long fails the file") {
        const std::string value(max_lf - 6, 'v');
        const auto r = parse("[s]\r\ntoken=" + value + "\r\nport=80\r\n");
        CHECK(r.rc == 2);
        const std::vector<Entry> expected { { "s", "token", value }, { "s", "port", "80" } };
        CHECK(r.entries == expected);
    }

    SECTION("a long value is cut and fails the file") {
        const std::string value(max_lf + 20, 'v');
        const auto r = parse("[s]\ntoken=" + value + "\nport=80\n");
        CHECK(r.rc == 2);
        const std::vector<Entry> expected { { "s", "token", value.substr(0, max_lf + 1 - 6) }, { "s", "port", "80" } };
        CHECK(r.entries == expected);
    }

    SECTION("a long comment line fails the file and its rest is not parsed") {
        // Since r59 (upstream 23acf2d). Before, inih parsed the rest of a long line as a new line.
        // A rest with "=" or ":" set a value. Here the cut is just before "token", thus r46-2 set
        // the token.
        std::string comment = "# The token is in the printer settings of Prusa Connect.";
        while (comment.size() < INI_MAX_LINE - 1) {
            comment += " Copy it from there.";
        }
        comment.resize(INI_MAX_LINE - 1);
        comment += "token=injected";
        const auto r = parse("[service::connect]\n" + comment + "\nport=80\n");
        CHECK(r.rc == 2);
        const std::vector<Entry> expected { { "service::connect", "port", "80" } };
        CHECK(r.entries == expected);
    }
}

TEST_CASE("inih: the longest values that the handlers accept fit in a line", "[inih]") {
    // The limits of the handlers: Wi-Fi PSK 64 (WIFI_PSK_MAX, lib/WUI/netif_settings.h) and
    // SSID 32 (SSID_MAX_LEN), Connect hostname 35 (max_host_len, src/connect/hostname.hpp) or more
    // with a Prusa suffix, proxy hostname 30 and token 20 (src/connect/printer.hpp). The PSK
    // line is the longest, also with quotes and spaces. The file has a BOM and CRLF.
    const std::string psk = " " + std::string(62, 'p') + " ";
    const std::string ssid(32, 's');
    const std::string host = std::string(33, 'h') + "connect.prusa3d.com";
    const std::string proxy(30, 'x');
    const std::string token(20, 't');
    const auto r = parse("\xEF\xBB\xBF[wifi]\r\n"
                         "ssid = \""
        + ssid + "\"\r\n"
                 "psk   =   \""
        + psk + "\"   # the password of the Wi-Fi network\r\n"
                "[service::connect]\r\n"
                "hostname = "
        + host + "\r\n"
                 "proxy_hostname = "
        + proxy + "\r\n"
                  "token = "
        + token + "\r\n");
    CHECK(r.rc == 0);
    const std::vector<Entry> expected {
        { "wifi", "ssid", ssid },
        { "wifi", "psk", psk },
        { "service::connect", "hostname", host },
        { "service::connect", "proxy_hostname", proxy },
        { "service::connect", "token", token },
    };
    CHECK(r.entries == expected);
}

TEST_CASE("inih: a value is cut at an inline comment, also in quotes", "[inih]") {
    // Current behavior, not a wish: inih removes the inline comment before the quotes. Thus a Wi-Fi
    // PSK with " #" in it cannot be given in the file, and the quote at the start stays.
    const auto r = parse("[wifi]\n"
                         "psk = \"pass #word\"\n");
    CHECK(r.rc == 0);
    const std::vector<Entry> expected { { "wifi", "psk", "\"pass" } };
    CHECK(r.entries == expected);
}

TEST_CASE("inih: a read error fails the file", "[inih]") {
    // Since r63 (upstream #213), ini_parse_file() returns -3 if ferror() is set. Before, a USB read
    // error in the middle of the file gave a partial parse and success.
    struct Cookie {
        std::string first_line;
        bool done = false;
    } cookie { "[s]\nport=80\n" };
    cookie_io_functions_t io {};
    io.read = [](void *c, char *buf, size_t size) -> ssize_t {
        auto &k = *static_cast<Cookie *>(c);
        if (k.done) {
            return -1;
        }
        k.done = true;
        const size_t n = std::min(size, k.first_line.size());
        std::memcpy(buf, k.first_line.data(), n);
        return static_cast<ssize_t>(n);
    };
    FILE *file = fopencookie(&cookie, "r", io);
    REQUIRE(file != nullptr);
    std::vector<Entry> entries;
    CHECK(ini_parse_file(file, collect, &entries) == -3);
    fclose(file);
    const std::vector<Entry> expected { { "s", "port", "80" } };
    CHECK(entries == expected);
}
