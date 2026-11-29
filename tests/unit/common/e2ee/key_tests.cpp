#include <e2ee/key.hpp>
#include <algorithm>
#include <e2ee/e2ee.hpp>
#include "generate_key_helper.hpp"
#include <catch2/catch_test_macros.hpp>
#include <psa/crypto.h>

#include <array>
#include <cstdio>
#include <string_view>
#include <vector>

namespace {

std::vector<uint8_t> read_whole_file(const char *path) {
    FILE *file = fopen(path, "rb");
    REQUIRE(file != nullptr);
    std::vector<uint8_t> content;
    std::array<uint8_t, 256> buffer;
    size_t n;
    while ((n = fread(buffer.data(), 1, buffer.size(), file)) > 0) {
        content.insert(content.end(), buffer.begin(), buffer.begin() + n);
    }
    fclose(file);
    return content;
}

} // namespace

// The printer key: generate_key() writes a PKCS#1 RSAPrivateKey DER file. A G-code producer
// encrypts with the public key, and the printer decrypts with the file. One test case: the key
// file has a fixed path, and ctest runs test cases in parallel.
TEST_CASE("e2ee printer key round trip") {
    remove(e2ee::private_key_path);

    REQUIRE(generate_key_for_test(false));

    const std::vector<uint8_t> private_der = read_whole_file(e2ee::private_key_path);
    remove(e2ee::private_key_path);
    REQUIRE(!private_der.empty());
    // The same format as the files of the firmware with mbedtls 2.28: the generic parser reads it.
    {
        e2ee::Pk parsed;
        REQUIRE(mbedtls_pk_parse_key(&parsed.pk, private_der.data(), private_der.size(), nullptr, 0) == 0);
        REQUIRE(mbedtls_pk_get_bitlen(&parsed.pk) == 2048);
    }

    // The public key, as export_key() writes it (SubjectPublicKeyInfo DER).
    std::array<uint8_t, e2ee::PUBLIC_KEY_BUFFER_SIZE> public_der;
    int public_len;
    {
        e2ee::Pk public_key;
        REQUIRE(e2ee::public_key_from_private_der(private_der, public_key));
        REQUIRE(mbedtls_pk_get_bitlen(&public_key.pk) == 2048);
        public_len = mbedtls_pk_write_pubkey_der(&public_key.pk, public_der.data(), public_der.size());
        REQUIRE(public_len > 0);
    }

    // The producer side: RSA-OAEP with SHA-256 and the public key only.
    e2ee::Pk producer_key;
    REQUIRE(mbedtls_pk_parse_public_key(&producer_key.pk, public_der.data() + public_der.size() - public_len, public_len) == 0);
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    REQUIRE(mbedtls_pk_get_psa_attributes(&producer_key.pk, PSA_KEY_USAGE_ENCRYPT, &attributes) == 0);
    psa_set_key_algorithm(&attributes, PSA_ALG_RSA_OAEP(PSA_ALG_SHA_256));
    mbedtls_svc_key_id_t key_id;
    REQUIRE(mbedtls_pk_import_into_psa(&producer_key.pk, &attributes, &key_id) == 0);
    const std::array<uint8_t, 32> message = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32 };
    std::array<uint8_t, 256> encrypted;
    size_t encrypted_len;
    const psa_status_t status = psa_asymmetric_encrypt(key_id, PSA_ALG_RSA_OAEP(PSA_ALG_SHA_256), message.data(), message.size(), nullptr, 0, encrypted.data(), encrypted.size(), &encrypted_len);
    psa_destroy_key(key_id);
    REQUIRE(status == PSA_SUCCESS);
    REQUIRE(encrypted_len == encrypted.size());

    std::array<uint8_t, 256> decrypted;
    size_t decrypted_len = 0;
    REQUIRE(e2ee::rsa_oaep_decrypt(private_der, encrypted.data(), encrypted_len, decrypted.data(), decrypted.size(), decrypted_len));
    REQUIRE(decrypted_len == message.size());
    REQUIRE(std::equal(message.begin(), message.end(), decrypted.begin()));

    // A changed byte fails the OAEP check.
    encrypted[100] ^= 1;
    REQUIRE_FALSE(e2ee::rsa_oaep_decrypt(private_der, encrypted.data(), encrypted_len, decrypted.data(), decrypted.size(), decrypted_len));

    // A discarded job does not write the file.
    REQUIRE_FALSE(generate_key_for_test(true));
    FILE *file = fopen(e2ee::private_key_path, "rb");
    REQUIRE(file == nullptr);
}

// A printer key file from a printer with mbedtls 2.28 must work after the update to 4.x. The
// fixture printer_key_2_28.der is a 2048-bit key that the code of generate_key() with mbedtls
// 2.28.10 wrote (mbedtls_pk_write_key_der(), PKCS#1 RSAPrivateKey DER). printer_key_2_28_oaep.bin
// is the message below, encrypted with RSA-OAEP (SHA-256, MGF1 SHA-256) by openssl pkeyutl. The
// expected hash is the result of get_key_hash_string() with mbedtls 2.28.10 (SHA-256 of
// mbedtls_pk_write_pubkey_der()). The text of the commit that added the fixtures tells how to
// make them.
TEST_CASE("e2ee printer key from mbedtls 2.28") {
    const std::vector<uint8_t> private_der = read_whole_file("./printer_key_2_28.der");
    REQUIRE(private_der.size() == 1192);

    e2ee::Pk public_key;
    REQUIRE(e2ee::public_key_from_private_der(private_der, public_key));
    REQUIRE(mbedtls_pk_get_bitlen(&public_key.pk) == 2048);

    char hash[e2ee::KEY_HASH_STR_BUFFER_LEN];
    e2ee::get_key_hash_string(hash, sizeof hash, &public_key);
    REQUIRE(std::string_view(hash) == "22653d2538c5a9264dc310373702483503a58b0a946c35fbb091960fe853e403");

    const std::vector<uint8_t> encrypted = read_whole_file("./printer_key_2_28_oaep.bin");
    REQUIRE(encrypted.size() == 256);
    const std::array<uint8_t, 32> message = {
        0x03, 0x0b, 0xcb, 0x73, 0xf2, 0xcb, 0xab, 0xd1, 0xc7, 0x78, 0x94, 0x1b, 0xd0, 0x68, 0x3d, 0x57,
        0x1d, 0xd2, 0x35, 0xd0, 0xc9, 0x4c, 0x43, 0xa5, 0x1a, 0x29, 0xd2, 0xf8, 0x17, 0x41, 0x28, 0xf6
    };
    std::array<uint8_t, 256> decrypted;
    size_t decrypted_len = 0;
    REQUIRE(e2ee::rsa_oaep_decrypt(private_der, encrypted.data(), encrypted.size(), decrypted.data(), decrypted.size(), decrypted_len));
    REQUIRE(decrypted_len == message.size());
    REQUIRE(std::equal(message.begin(), message.end(), decrypted.begin()));
}
