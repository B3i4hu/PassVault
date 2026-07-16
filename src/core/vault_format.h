#pragma once

// vault_format.h — constants describing the on-disk .kpv2 layout.
//
// Layout (little-endian):
//   magic         : 4 bytes  = "KPV2"
//   version       : uint16   = 0x0002
//   header_len    : uint32
//   header        : header_len bytes (encrypted JSON)
//   index_len     : uint32
//   index         : index_len bytes  (encrypted JSON array)
//   blocks...     : nonce(12) + ciphertext + tag(16) per entry block
//   footer_hmac   : 32 bytes (HMAC-SHA256 over everything above)
//
// See plan/tender-beaming-hare.md for design rationale.

#include <cstdint>
#include <string>

namespace passvault::core::format {

constexpr char kMagic[4] = {'K', 'P', 'V', '2'};
constexpr std::uint16_t kCurrentVersion = 0x0002;

constexpr std::size_t kKeyLen = 32;        // 256-bit AES key
constexpr std::size_t kNonceLen = 12;      // 96-bit GCM nonce
constexpr std::size_t kTagLen = 16;        // 128-bit GCM tag
constexpr std::size_t kSaltLen = 16;       // Argon2id salt
constexpr std::size_t kHmacLen = 32;       // SHA-256 HMAC output

// Default Argon2id parameters. Tunable in header JSON per-vault, but
// these are the values used when creating a new vault.
constexpr std::uint32_t kArgon2TimeCost = 3;
constexpr std::uint32_t kArgon2MemoryKiB = 65536;  // 64 MiB
constexpr std::uint32_t kArgon2Parallelism = 4;

constexpr const char* kCipher = "AES-256-GCM";
constexpr const char* kKdf = "Argon2id";

constexpr const char* kHkdfInfoEnc = "passvault/enc";
constexpr const char* kHkdfInfoMac = "passvault/mac";
constexpr const char* kVerifyString = "passvault/verify";

} // namespace passvault::core::format
