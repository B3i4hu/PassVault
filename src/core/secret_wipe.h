// secure_wipe.h — RAII helpers that wipe memory on destruction.
// Keeping this header-only and dependency-light so it can be included
// anywhere without pulling OpenSSL into utility TUs.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace passvault::core {

// Pointer-based volatile memset to defeat dead-store elimination.
inline void secure_wipe(void* ptr, std::size_t n) {
    if (!ptr || !n) return;
    // OPENSSL_cleanse would be ideal but we don't want to require OpenSSL here.
    // Use a volatile-function-pointer indirection: a standard trick that
    // prevents compilers from eliding the memset.
    static void (*volatile wipe_fn)(void*, std::size_t) = [](void* p, std::size_t sz) {
        std::memset(p, 0, sz);
    };
    wipe_fn(ptr, n);
}

// std::string-ish container with guaranteed wipe on destruction.
// Not designed for high performance — passwords are short-lived.
class SecureString {
public:
    SecureString() = default;
    explicit SecureString(std::string s) : data_(std::move(s)) {}
    SecureString(const char* s) : data_(s) {}
    SecureString(const char* s, std::size_t n) : data_(s, n) {}

    SecureString(const SecureString&) = default;
    SecureString(SecureString&& other) noexcept : data_(std::move(other.data_)) {
        other.data_.clear();
    }
    SecureString& operator=(const SecureString&) = default;
    SecureString& operator=(SecureString&& other) noexcept {
        if (this != &other) {
            wipe();
            data_ = std::move(other.data_);
            other.data_.clear();
        }
        return *this;
    }
    ~SecureString() { wipe(); }

    void wipe() { secure_wipe(data_.data(), data_.size()); }

    const std::string& str() const { return data_; }
    const char* c_str() const { return data_.c_str(); }
    std::size_t size() const { return data_.size(); }
    bool empty() const { return data_.empty(); }
    void clear() { wipe(); data_.clear(); }

private:
    std::string data_;
};

// std::vector<uint8_t> with wipe on destruction. Used for keys, nonces, salts.
class SecureBytes {
public:
    using value_type = std::uint8_t;

    SecureBytes() = default;
    explicit SecureBytes(std::size_t n) : data_(n) {}
    SecureBytes(std::vector<std::uint8_t> v) : data_(std::move(v)) {}
    SecureBytes(const std::uint8_t* p, std::size_t n) : data_(p, p + n) {}

    SecureBytes(const SecureBytes&) = default;
    SecureBytes(SecureBytes&& other) noexcept : data_(std::move(other.data_)) {
        other.data_.clear();
    }
    SecureBytes& operator=(const SecureBytes&) = default;
    SecureBytes& operator=(SecureBytes&& other) noexcept {
        if (this != &other) {
            wipe();
            data_ = std::move(other.data_);
            other.data_.clear();
        }
        return *this;
    }
    ~SecureBytes() { wipe(); }

    void wipe() { secure_wipe(data_.data(), data_.size()); }

    std::uint8_t* data() { return data_.data(); }
    const std::uint8_t* data() const { return data_.data(); }
    std::size_t size() const { return data_.size(); }
    bool empty() const { return data_.empty(); }
    void clear() { wipe(); data_.clear(); }
    void resize(std::size_t n) { data_.resize(n); }
    void assign(const std::uint8_t* p, std::size_t n) {
        wipe();
        data_.assign(p, p + n);
    }

    std::uint8_t* begin() { return data_.data(); }
    const std::uint8_t* begin() const { return data_.data(); }
    std::uint8_t* end() { return data_.data() + data_.size(); }
    const std::uint8_t* end() const { return data_.data() + data_.size(); }

    std::uint8_t operator[](std::size_t i) const { return data_[i]; }
    std::uint8_t& operator[](std::size_t i) { return data_[i]; }

    std::vector<std::uint8_t> release() {
        std::vector<std::uint8_t> out = std::move(data_);
        data_.clear();
        return out;
    }

private:
    std::vector<std::uint8_t> data_;
};

} // namespace passvault::core
