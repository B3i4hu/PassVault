// crypto.cpp — OpenSSL 3.x EVP-based implementation of AES-256-GCM,
// HMAC-SHA256, HKDF-SHA256, plus libargon2 for Argon2id.
//
// We deliberately avoid the legacy AES_* / HMAC_* APIs.
//
// Notes:
//  - All functions throw `crypto_error` on OpenSSL failure.
//  - Key material flows through SecureBytes which wipes on destruction.
//  - Inputs are not wiped (callers own their buffers).
//  - We use ERR_error_string_n for human-readable errors.

#include "crypto.h"

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/kdf.h>
#include <openssl/rand.h>
#include <openssl/err.h>
#include <openssl/sha.h>
#include <argon2.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace passvault::core {

namespace {

std::string openssl_err_string() {
    std::array<char, 256> buf{};
    unsigned long e = ERR_get_error();
    if (e == 0) return "no error";
    ERR_error_string_n(e, buf.data(), buf.size());
    return std::string(buf.data());
}

[[noreturn]] void throw_openssl(const char* what) {
    std::ostringstream oss;
    oss << what << ": " << openssl_err_string();
    throw crypto_error(oss.str());
}

EVP_CIPHER_CTX* expect_ctx(EVP_CIPHER_CTX* ctx, const char* what) {
    if (!ctx) throw_openssl(what);
    return ctx;
}

} // namespace

void random_bytes(std::uint8_t* out, std::size_t n) {
    if (n == 0) return;
    if (RAND_bytes(out, static_cast<int>(n)) != 1) {
        throw_openssl("RAND_bytes");
    }
}

SecureBytes random_bytes(std::size_t n) {
    SecureBytes out(n);
    random_bytes(out.data(), n);
    return out;
}

SecureBytes hkdf_sha256(const SecureBytes& ikm,
                        const std::uint8_t* salt, std::size_t salt_len,
                        const std::uint8_t* info, std::size_t info_len,
                        std::size_t length) {
    SecureBytes out(length);
    EVP_KDF* kdf = EVP_KDF_fetch(nullptr, "HKDF", nullptr);
    if (!kdf) throw_openssl("EVP_KDF_fetch(HKDF)");
    EVP_KDF_CTX* ctx = EVP_KDF_CTX_new(kdf);
    EVP_KDF_free(kdf);
    if (!ctx) throw_openssl("EVP_KDF_CTX_new");
    OSSL_PARAM params[6];
    std::size_t n_params = 0;
    const int mode = EVP_KDF_HKDF_MODE_EXTRACT_AND_EXPAND;
    const char* digest = "SHA256";
    params[n_params++] = OSSL_PARAM_construct_int("mode", const_cast<int*>(&mode));
    params[n_params++] = OSSL_PARAM_construct_utf8_string("digest",
                          const_cast<char*>(digest), 0);
    params[n_params++] = OSSL_PARAM_construct_octet_string("key",
                          const_cast<std::uint8_t*>(ikm.data()), ikm.size());
    if (salt && salt_len)
        params[n_params++] = OSSL_PARAM_construct_octet_string("salt",
                          const_cast<std::uint8_t*>(salt), salt_len);
    if (info && info_len)
        params[n_params++] = OSSL_PARAM_construct_octet_string("info",
                          const_cast<std::uint8_t*>(info), info_len);
    params[n_params++] = OSSL_PARAM_construct_end();
    if (EVP_KDF_derive(ctx, out.data(), length, params) != 1) {
        EVP_KDF_CTX_free(ctx);
        throw_openssl("EVP_KDF_derive(HKDF)");
    }
    EVP_KDF_CTX_free(ctx);
    return out;
}

// libargon2 has two entry points: argon2id_hash_raw for raw bytes.
// We use raw output, 32 bytes, no encoded string.
DerivedKeys derive_keys(const SecureString& password, const Argon2Params& params) {
    if (params.salt.size() != format::kSaltLen)
        throw crypto_error("Argon2id: salt must be 16 bytes");

    DerivedKeys dk;
    dk.master.resize(format::kKeyLen);
    const std::string& pw = password.str();

    int rc = argon2id_hash_raw(
        params.time_cost,
        params.memory_kib,
        params.parallelism,
        pw.data(), pw.size(),
        params.salt.data(), params.salt.size(),
        dk.master.data(), dk.master.size());
    if (rc != ARGON2_OK) {
        std::ostringstream oss;
        oss << "Argon2id failed: " << argon2_error_message(rc);
        throw crypto_error(oss.str());
    }

    // Derive enc + mac sub-keys via HKDF-SHA256, using a per-purpose info.
    dk.enc = hkdf_sha256(dk.master,
                         nullptr, 0,
                         reinterpret_cast<const std::uint8_t*>(format::kHkdfInfoEnc),
                         std::strlen(format::kHkdfInfoEnc),
                         format::kKeyLen);
    dk.mac = hkdf_sha256(dk.master,
                         nullptr, 0,
                         reinterpret_cast<const std::uint8_t*>(format::kHkdfInfoMac),
                         std::strlen(format::kHkdfInfoMac),
                         format::kKeyLen);
    return dk;
}

SecureBytes hmac_sha256(const SecureBytes& key,
                        const std::uint8_t* data, std::size_t len) {
    return hmac_sha256(key, data, len, nullptr, 0);
}

SecureBytes hmac_sha256(const SecureBytes& key,
                        const std::uint8_t* data, std::size_t len,
                        const std::uint8_t* extra, std::size_t extra_len) {
    SecureBytes out(EVP_MAX_MD_SIZE);
    unsigned int out_len = 0;
    HMAC_CTX* ctx = HMAC_CTX_new();
    if (!ctx) throw_openssl("HMAC_CTX_new");
    if (HMAC_Init_ex(ctx, key.data(), static_cast<int>(key.size()), EVP_sha256(), nullptr) != 1) {
        HMAC_CTX_free(ctx);
        throw_openssl("HMAC_Init_ex");
    }
    if (len && HMAC_Update(ctx, data, len) != 1) {
        HMAC_CTX_free(ctx);
        throw_openssl("HMAC_Update");
    }
    if (extra_len && HMAC_Update(ctx, extra, extra_len) != 1) {
        HMAC_CTX_free(ctx);
        throw_openssl("HMAC_Update");
    }
    if (HMAC_Final(ctx, out.data(), &out_len) != 1) {
        HMAC_CTX_free(ctx);
        throw_openssl("HMAC_Final");
    }
    HMAC_CTX_free(ctx);
    out.resize(out_len);
    return out;
}

void aes_gcm_encrypt(const std::uint8_t key[32],
                     const std::uint8_t nonce[12],
                     const std::uint8_t* aad, std::size_t aad_len,
                     const std::uint8_t* plaintext, std::size_t plain_len,
                     std::uint8_t* ciphertext,
                     std::uint8_t tag[16]) {
    EVP_CIPHER_CTX* ctx = expect_ctx(EVP_CIPHER_CTX_new(), "EVP_CIPHER_CTX_new");
    int ok = 1;
    ok = ok && (EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1);
    ok = ok && (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1);
    ok = ok && (EVP_EncryptInit_ex(ctx, nullptr, nullptr, key, nonce) == 1);
    int outlen = 0;
    if (aad_len)
        ok = ok && (EVP_EncryptUpdate(ctx, nullptr, &outlen, aad, static_cast<int>(aad_len)) == 1);
    if (plain_len) {
        ok = ok && (EVP_EncryptUpdate(ctx, ciphertext, &outlen, plaintext,
                       static_cast<int>(plain_len)) == 1);
    }
    int finlen = 0;
    ok = ok && (EVP_EncryptFinal_ex(ctx, ciphertext + outlen, &finlen) == 1);
    ok = ok && (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag) == 1);
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) throw_openssl("AES-256-GCM encrypt");
}

bool aes_gcm_decrypt(const std::uint8_t key[32],
                     const std::uint8_t nonce[12],
                     const std::uint8_t* aad, std::size_t aad_len,
                     const std::uint8_t* ciphertext, std::size_t cipher_len,
                     const std::uint8_t tag[16],
                     std::uint8_t* plaintext_out) {
    EVP_CIPHER_CTX* ctx = expect_ctx(EVP_CIPHER_CTX_new(), "EVP_CIPHER_CTX_new");
    bool ok = true;
    ok = ok && (EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1);
    ok = ok && (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1);
    ok = ok && (EVP_DecryptInit_ex(ctx, nullptr, nullptr, key, nonce) == 1);
    int outlen = 0;
    if (aad_len)
        ok = ok && (EVP_DecryptUpdate(ctx, nullptr, &outlen, aad, static_cast<int>(aad_len)) == 1);
    if (cipher_len) {
        ok = ok && (EVP_DecryptUpdate(ctx, plaintext_out, &outlen, ciphertext,
                       static_cast<int>(cipher_len)) == 1);
    }
    ok = ok && (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16,
                                    const_cast<std::uint8_t*>(tag)) == 1);
    int finlen = 0;
    bool tag_ok = (EVP_DecryptFinal_ex(ctx, plaintext_out + outlen, &finlen) == 1);
    EVP_CIPHER_CTX_free(ctx);
    return ok && tag_ok;
}

bool constant_time_equal(const std::uint8_t* a, const std::uint8_t* b, std::size_t n) {
    if (!a || !b) return a == b;
    unsigned char diff = 0;
    for (std::size_t i = 0; i < n; ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

} // namespace passvault::core
