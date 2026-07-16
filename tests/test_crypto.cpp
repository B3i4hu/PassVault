#include <gtest/gtest.h>

#include "../src/core/crypto.h"
#include "../src/core/secret_wipe.h"

#include <cstring>
#include <vector>

using passvault::core::SecureBytes;
using passvault::core::SecureString;
using passvault::core::Argon2Params;
using passvault::core::DerivedKeys;
using passvault::core::derive_keys;
using passvault::core::aes_gcm_encrypt;
using passvault::core::aes_gcm_decrypt;
using passvault::core::hmac_sha256;
using passvault::core::hkdf_sha256;
using passvault::core::constant_time_equal;
using passvault::core::random_bytes;
using passvault::core::format::kKeyLen;
using passvault::core::format::kNonceLen;
using passvault::core::format::kTagLen;
using passvault::core::format::kSaltLen;
using passvault::core::format::kArgon2TimeCost;
using passvault::core::format::kArgon2MemoryKiB;
using passvault::core::format::kArgon2Parallelism;

TEST(Crypto, RandomBytesVary) {
    auto a = random_bytes(32);
    auto b = random_bytes(32);
    EXPECT_NE(a.size(), 0u);
    EXPECT_NE(std::memcmp(a.data(), b.data(), 32), 0);
}

TEST(Crypto, AesGcmRoundTrip) {
    std::uint8_t key[32], nonce[12];
    random_bytes(key, 32);
    random_bytes(nonce, 12);
    std::vector<std::uint8_t> pt(64);
    random_bytes(pt.data(), pt.size());
    std::vector<std::uint8_t> ct(pt.size());
    std::uint8_t tag[16];
    aes_gcm_encrypt(key, nonce, nullptr, 0, pt.data(), pt.size(), ct.data(), tag);
    std::vector<std::uint8_t> recovered(pt.size());
    EXPECT_TRUE(aes_gcm_decrypt(key, nonce, nullptr, 0, ct.data(), ct.size(), tag, recovered.data()));
    EXPECT_EQ(std::memcmp(pt.data(), recovered.data(), pt.size()), 0);
}

TEST(Crypto, AesGcmTamperFails) {
    std::uint8_t key[32], nonce[12];
    random_bytes(key, 32);
    random_bytes(nonce, 12);
    std::vector<std::uint8_t> pt = {'h', 'e', 'l', 'l', 'o'};
    std::vector<std::uint8_t> ct(pt.size());
    std::uint8_t tag[16];
    aes_gcm_encrypt(key, nonce, nullptr, 0, pt.data(), pt.size(), ct.data(), tag);
    ct[0] ^= 0x01;
    std::vector<std::uint8_t> recovered(pt.size());
    EXPECT_FALSE(aes_gcm_decrypt(key, nonce, nullptr, 0, ct.data(), ct.size(), tag, recovered.data()));
}

TEST(Crypto, AesGcmWrongKeyFails) {
    std::uint8_t key[32], wrong[32], nonce[12];
    random_bytes(key, 32);
    random_bytes(wrong, 32);
    random_bytes(nonce, 12);
    std::vector<std::uint8_t> pt = {'s', 'e', 'c', 'r', 'e', 't'};
    std::vector<std::uint8_t> ct(pt.size());
    std::uint8_t tag[16];
    aes_gcm_encrypt(key, nonce, nullptr, 0, pt.data(), pt.size(), ct.data(), tag);
    std::vector<std::uint8_t> recovered(pt.size());
    EXPECT_FALSE(aes_gcm_decrypt(wrong, nonce, nullptr, 0, ct.data(), ct.size(), tag, recovered.data()));
}

TEST(Crypto, HkdfDeterministic) {
    SecureBytes ikm(32);
    random_bytes(ikm.data(), 32);
    auto a = hkdf_sha256(ikm, nullptr, 0,
                        reinterpret_cast<const std::uint8_t*>("enc"), 3, 32);
    auto b = hkdf_sha256(ikm, nullptr, 0,
                        reinterpret_cast<const std::uint8_t*>("enc"), 3, 32);
    ASSERT_EQ(a.size(), 32u);
    EXPECT_TRUE(constant_time_equal(a.data(), b.data(), 32));
    auto c = hkdf_sha256(ikm, nullptr, 0,
                        reinterpret_cast<const std::uint8_t*>("mac"), 3, 32);
    EXPECT_FALSE(constant_time_equal(a.data(), c.data(), 32));
}

TEST(Crypto, Argon2DeriveStable) {
    Argon2Params p;
    p.time_cost = 1;            // speed up the test
    p.memory_kib = 1024;        // 1 MiB
    p.parallelism = 1;
    p.salt = random_bytes(kSaltLen);

    auto k1 = derive_keys(SecureString("hunter2"), p);
    auto k2 = derive_keys(SecureString("hunter2"), p);
    ASSERT_EQ(k1.enc.size(), 32u);
    ASSERT_EQ(k1.mac.size(), 32u);
    EXPECT_TRUE(constant_time_equal(k1.enc.data(), k2.enc.data(), 32));
    EXPECT_TRUE(constant_time_equal(k1.mac.data(), k2.mac.data(), 32));

    auto k3 = derive_keys(SecureString("hunter3"), p);
    EXPECT_FALSE(constant_time_equal(k1.enc.data(), k3.enc.data(), 32));
}

TEST(Crypto, HmacStable) {
    SecureBytes key(32);
    for (auto& b : key) b = 7;
    auto h = hmac_sha256(key, reinterpret_cast<const std::uint8_t*>("abc"), 3);
    ASSERT_EQ(h.size(), 32u);
    auto h2 = hmac_sha256(key, reinterpret_cast<const std::uint8_t*>("abc"), 3);
    EXPECT_TRUE(constant_time_equal(h.data(), h2.data(), 32));
}

TEST(Crypto, SecureBytesWipesOnDestruction) {
    std::uint8_t* leaked = nullptr;
    {
        SecureBytes b(16);
        for (auto& c : b) c = 0xAB;
        leaked = b.data();
        // address escapes, contents will be wiped on dtor
    }
    for (std::size_t i = 0; i < 16; ++i)
        EXPECT_EQ(leaked[i], 0);
}
