#pragma once

#include "../core/crypto.h"
#include "../core/vault_format.h"

#include <cstdint>
#include <string>
#include <vector>

namespace passvault::storage {

// One encrypted block: nonce + ciphertext + tag, concatenated on disk.
struct Block {
    std::uint8_t nonce[passvault::core::format::kNonceLen];
    std::vector<std::uint8_t> ciphertext;
    std::uint8_t tag[passvault::core::format::kTagLen];
};

// Encrypt `plaintext` under `key` with a fresh random nonce.
// `aad` (additional authenticated data) is bound to the tag but not encrypted.
Block encrypt_block(const std::uint8_t key[32],
                    const std::uint8_t* plaintext, std::size_t plain_len,
                    const std::uint8_t* aad, std::size_t aad_len);

// Decrypt `block` under `key`. Returns false if tag verification fails.
bool decrypt_block(const std::uint8_t key[32],
                   const Block& block,
                   const std::uint8_t* aad, std::size_t aad_len,
                   std::vector<std::uint8_t>& plaintext_out);

// Serialize a block to bytes (nonce || ciphertext || tag).
std::vector<std::uint8_t> serialize_block(const Block& b);

// Parse `n` consecutive on-disk blocks from `data`.
// `data` is consumed left-to-right; returns the parsed blocks.
// Throws std::runtime_error on malformed input.
std::vector<Block> parse_blocks(const std::uint8_t* data, std::size_t n_bytes,
                                std::size_t block_count);

} // namespace passvault::storage
