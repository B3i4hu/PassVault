#pragma once

#include "secret_wipe.h"
#include "vault_format.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace passvault::core {

// All crypto functions throw `crypto_error` on failure.
class crypto_error : public std::runtime_error {
public:
    explicit crypto_error(const std::string& msg) : std::runtime_error(msg) {}
};

// Argon2id parameters. Persisted in the vault header so future unlocks
// can re-derive the same key. The salt is per-vault, generated at creation.
struct Argon2Params {
    std::uint32_t time_cost = format::kArgon2TimeCost;
    std::uint32_t memory_kib = format::kArgon2MemoryKiB;
    std::uint32_t parallelism = format::kArgon2Parallelism;
    SecureBytes    salt;                  // 16 bytes

    bool operator==(const Argon2Params& o) const {
        return time_cost == o.time_cost
            && memory_kib == o.memory_kib
            && parallelism == o.parallelism
            && salt.size() == o.salt.size()
            && std::equal(salt.data(), salt.data() + salt.size(), o.salt.data());
    }
};

// Derived material: master key + the two sub-keys derived via HKDF.
// All wiped on destruction.
struct DerivedKeys {
    SecureBytes master;     // Argon2id output, 32 bytes
    SecureBytes enc;        // HKDF(master, "enc") — AES-256 key
    SecureBytes mac;        // HKDF(master, "mac") — HMAC-SHA256 key
};

// Fill `out` with cryptographically secure random bytes.
void random_bytes(std::uint8_t* out, std::size_t n);
SecureBytes random_bytes(std::size_t n);

// Derive master key + sub-keys from `password` and Argon2id `params`.
// Throws crypto_error on Argon2 failure.
DerivedKeys derive_keys(const SecureString& password, const Argon2Params& params);

// HKDF-SHA256. Extract+Expand per RFC 5869.
SecureBytes hkdf_sha256(const SecureBytes& ikm,
                        const std::uint8_t* salt, std::size_t salt_len,
                        const std::uint8_t* info, std::size_t info_len,
                        std::size_t length);

// HMAC-SHA256.
SecureBytes hmac_sha256(const SecureBytes& key,
                        const std::uint8_t* data, std::size_t len);
SecureBytes hmac_sha256(const SecureBytes& key,
                        const std::uint8_t* data, std::size_t len,
                        const std::uint8_t* extra, std::size_t extra_len);

// AES-256-GCM. `key` must be 32 bytes, `nonce` 12 bytes.
// `ciphertext` is `plaintext.size()` bytes; `tag` is 16 bytes.
// On decryption, throws crypto_error if the GCM tag does not verify.
void aes_gcm_encrypt(const std::uint8_t key[32],
                     const std::uint8_t nonce[12],
                     const std::uint8_t* aad, std::size_t aad_len,
                     const std::uint8_t* plaintext, std::size_t plain_len,
                     std::uint8_t* ciphertext,
                     std::uint8_t tag[16]);

bool aes_gcm_decrypt(const std::uint8_t key[32],
                     const std::uint8_t nonce[12],
                     const std::uint8_t* aad, std::size_t aad_len,
                     const std::uint8_t* ciphertext, std::size_t cipher_len,
                     const std::uint8_t tag[16],
                     std::uint8_t* plaintext_out);

// Constant-time comparison for tags / hmacs.
bool constant_time_equal(const std::uint8_t* a, const std::uint8_t* b, std::size_t n);

} // namespace passvault::core
