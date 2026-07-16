#include <gtest/gtest.h>

#include "../src/storage/block_file.h"
#include "../src/storage/index.h"
#include "../src/core/crypto.h"

#include <cstring>
#include <vector>

using passvault::storage::Block;
using passvault::storage::encrypt_block;
using passvault::storage::decrypt_block;
using passvault::storage::serialize_block;
using passvault::storage::serialize_index;
using passvault::storage::parse_index;
using passvault::storage::IndexEntry;
using passvault::core::SecureBytes;
using passvault::core::random_bytes;
using passvault::core::hmac_sha256;
using passvault::core::format::kHmacLen;
using passvault::core::format::kNonceLen;
using passvault::core::format::kTagLen;

TEST(BlockFile, EncryptDecryptRoundTrip) {
    std::uint8_t key[32];
    random_bytes(key, 32);
    std::vector<std::uint8_t> pt = {'a', 'b', 'c', 'd'};
    Block b = encrypt_block(key, pt.data(), pt.size(), nullptr, 0);
    EXPECT_EQ(b.ciphertext.size(), pt.size());
    EXPECT_EQ(serialize_block(b).size(), kNonceLen + pt.size() + kTagLen);

    std::vector<std::uint8_t> recovered;
    EXPECT_TRUE(decrypt_block(key, b, nullptr, 0, recovered));
    EXPECT_EQ(recovered, pt);
}

TEST(BlockFile, TamperedTagFails) {
    std::uint8_t key[32];
    random_bytes(key, 32);
    std::vector<std::uint8_t> pt = {'x', 'y', 'z'};
    Block b = encrypt_block(key, pt.data(), pt.size(), nullptr, 0);
    b.tag[0] ^= 0x01;
    std::vector<std::uint8_t> recovered;
    EXPECT_FALSE(decrypt_block(key, b, nullptr, 0, recovered));
}

TEST(Index, SerializeParseRoundTrip) {
    std::vector<IndexEntry> v(3);
    for (auto& e : v) {
        e.id = "abc";
        std::memset(e.name_hash, 0xAA, kHmacLen);
        e.block_offset = 100;
        e.block_length = 200;
        std::memset(e.nonce, 0xBB, kNonceLen);
        std::memset(e.tag, 0xCC, kTagLen);
    }
    auto blob = serialize_index(v);
    ASSERT_FALSE(blob.empty());
    auto parsed = parse_index(blob.data(), blob.size());
    ASSERT_EQ(parsed.size(), v.size());
    EXPECT_EQ(parsed[0].block_offset, 100u);
    EXPECT_EQ(parsed[0].block_length, 200u);
    EXPECT_EQ(std::memcmp(parsed[0].name_hash, v[0].name_hash, kHmacLen), 0);
}

TEST(Index, EmptyRoundTrip) {
    std::vector<IndexEntry> v;
    auto blob = serialize_index(v);
    auto parsed = parse_index(blob.data(), blob.size());
    EXPECT_TRUE(parsed.empty());
}
