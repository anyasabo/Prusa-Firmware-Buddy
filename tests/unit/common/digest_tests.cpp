#include <buddy/digest.hpp>

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

// compute_file_digest_with_retry() needs a clock. These tests do not call it.
extern "C" uint32_t ticks_ms() {
    return 0;
}

namespace {

std::string digest_of(const std::vector<uint8_t> &content, uint32_t salt) {
    FILE *file = tmpfile();
    REQUIRE(file != nullptr);
    REQUIRE(fwrite(content.data(), 1, content.size(), file) == content.size());
    REQUIRE(fflush(file) == 0);
    // compute_file_digest() seeks to the start itself.
    std::array<std::byte, 32> digest;
    const bool ok = buddy::compute_file_digest(fileno(file), salt, digest);
    fclose(file);
    REQUIRE(ok);
    std::string hex;
    for (std::byte b : digest) {
        char part[3];
        snprintf(part, sizeof part, "%02x", static_cast<unsigned>(b));
        hex += part;
    }
    return hex;
}

} // namespace

// The digest is SHA-256 of the salt (4 bytes, little endian) and the file. The puppies compute the
// same value over their flash (self_hash.cpp). Expected values from Python:
// hashlib.sha256(struct.pack('<I', salt) + content).hexdigest()
TEST_CASE("compute_file_digest known values") {
    CHECK(digest_of({}, 0x12345678) == "1a2de690568587e6cd9adbd7d9f65ef269becd2f89fb89c224975b0c5944b973");
    CHECK(digest_of({ 'a', 'b', 'c' }, 0x12345678) == "5c4e8203b9fbf5c97af5385fb837cdeacc8933f357f04102b64ac344e430f334");

    // Longer than the read buffer (128 B).
    std::vector<uint8_t> content(1000);
    for (size_t i = 0; i < content.size(); i++) {
        content[i] = i % 251;
    }
    CHECK(digest_of(content, 0xdeadbeef) == "d4f9b259da22ea9c7320cab06c54aca811d2a90a70cf49f39667decf9c860cde");
}

TEST_CASE("compute_file_digest fails for a bad file descriptor") {
    std::array<std::byte, 32> digest;
    CHECK_FALSE(buddy::compute_file_digest(-1, 0, digest));
}
