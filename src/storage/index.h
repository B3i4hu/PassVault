#pragma once

#include "../core/crypto.h"
#include "../core/vault_format.h"
#include "block_file.h"

#include <cstdint>
#include <string>
#include <vector>

namespace passvault::storage {

// One index entry. Maps entry id → block offset (in blocks, not bytes)
// and stores a name-hash so search can run without decrypting blocks.
struct IndexEntry {
    std::string id;
    std::uint8_t name_hash[passvault::core::format::kHmacLen];  // HMAC-SHA256(name, mac_key)
    std::uint32_t block_offset = 0;     // byte offset of this block in the file
    std::uint32_t block_length = 0;     // total bytes: nonce + ct + tag
    std::uint8_t  nonce[passvault::core::format::kNonceLen];
    std::uint8_t  tag[passvault::core::format::kTagLen];
};

// Build the index JSON (plaintext) from the list of `IndexEntry`.
std::vector<std::uint8_t> serialize_index(const std::vector<IndexEntry>& entries);

// Parse index plaintext back into IndexEntry list.
std::vector<IndexEntry> parse_index(const std::uint8_t* data, std::size_t n);

// Compute name_hash = HMAC-SHA256(name_utf8, mac_key).
void compute_name_hash(const std::string& name,
                       const passvault::core::SecureBytes& mac_key,
                       std::uint8_t out[passvault::core::format::kHmacLen]);

} // namespace passvault::storage
