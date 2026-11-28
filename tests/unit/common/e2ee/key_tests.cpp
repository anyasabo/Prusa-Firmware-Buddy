#include <e2ee/key.hpp>
#include <algorithm>
#include <e2ee/e2ee.hpp>
#include "generate_key_helper.hpp"
#include <catch2/catch_test_macros.hpp>
#include <psa/crypto.h>

#include <array>
#include <cstdio>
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
