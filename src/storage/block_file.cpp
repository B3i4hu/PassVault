#include "block_file.h"

#include "../core/secret_wipe.h"

#include <cstring>
#include <stdexcept>

namespace passvault::storage {

using passvault::core::format::kNonceLen;
using passvault::core::format::kTagLen;

Block encrypt_block(const std::uint8_t key[32],
                    const std::uint8_t* plaintext, std::size_t plain_len,
                    const std::uint8_t* aad, std::size_t aad_len) {
    Block b;
    passvault::core::random_bytes(b.nonce, kNonceLen);
    b.ciphertext.resize(plain_len);
    passvault::core::aes_gcm_encrypt(key, b.nonce, aad, aad_len,
                                   plaintext, plain_len,
                                   b.ciphertext.data(), b.tag);
    return b;
}

bool decrypt_block(const std::uint8_t key[32],
                   const Block& block,
                   const std::uint8_t* aad, std::size_t aad_len,
                   std::vector<std::uint8_t>& plaintext_out) {
    plaintext_out.resize(block.ciphertext.size());
    bool ok = passvault::core::aes_gcm_decrypt(
        key, block.nonce, aad, aad_len,
        block.ciphertext.data(), block.ciphertext.size(),
        block.tag, plaintext_out.data());
    if (!ok) {
        // Zero out unauthenticated data to prevent accidental use.
        passvault::core::secure_wipe(plaintext_out.data(), plaintext_out.size());
        plaintext_out.clear();
    }
    return ok;
}

std::vector<std::uint8_t> serialize_block(const Block& b) {
    std::vector<std::uint8_t> out;
    out.reserve(kNonceLen + b.ciphertext.size() + kTagLen);
    out.insert(out.end(), b.nonce, b.nonce + kNonceLen);
    out.insert(out.end(), b.ciphertext.begin(), b.ciphertext.end());
    out.insert(out.end(), b.tag, b.tag + kTagLen);
    return out;
}

std::vector<Block> parse_blocks(const std::uint8_t* data, std::size_t n_bytes,
                                std::size_t block_count) {
    std::vector<Block> out;
    out.reserve(block_count);
    std::size_t off = 0;
    for (std::size_t i = 0; i < block_count; ++i) {
        if (off + kNonceLen + kTagLen > n_bytes)
            throw std::runtime_error("parse_blocks: truncated block");
        Block b;
        std::memcpy(b.nonce, data + off, kNonceLen);
        off += kNonceLen;
        // remaining bytes minus tag = ciphertext for this block; we need
        // block sizes from the caller though, so this helper assumes uniform
        // distribution: caller passes block_count and the helper computes
        // ciphertext length as (n_bytes - off - remaining_tags) / remaining.
        std::size_t remaining_blocks = block_count - i;
        std::size_t remaining_after_nonce = n_bytes - off;
        std::size_t ciphertext_len = 0;
        if (remaining_blocks == 1) {
            if (remaining_after_nonce < kTagLen)
                throw std::runtime_error("parse_blocks: truncated last block");
            ciphertext_len = remaining_after_nonce - kTagLen;
        } else {
            // uniform split: each remaining block has the same length.
            std::size_t per = remaining_after_nonce / remaining_blocks;
            if (per < kTagLen)
                throw std::runtime_error("parse_blocks: blocks too small");
            ciphertext_len = per - kTagLen;
        }
        b.ciphertext.assign(data + off, data + off + ciphertext_len);
        off += ciphertext_len;
        std::memcpy(b.tag, data + off, kTagLen);
        off += kTagLen;
        out.push_back(std::move(b));
    }
    return out;
}

} // namespace passvault::storage
