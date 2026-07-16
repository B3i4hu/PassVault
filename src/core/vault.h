#pragma once

#include "crypto.h"

#include <cstdint>
#include <string>
#include <vector>

namespace passvault::core {

// A single password entry.
struct Entry {
    std::string id;          // uuid hex string, generated at creation
    std::string name;
    std::string username;
    SecureString password;
    std::string url;
    std::string notes;
    std::vector<std::string> tags;
    std::int64_t created = 0;
    std::int64_t modified = 0;
};

// Vault load/save result.
class vault_error : public std::runtime_error {
public:
    explicit vault_error(const std::string& msg) : std::runtime_error(msg) {}
};

// In-memory view of an open vault. Holds the derived keys + decrypted entries.
// On destruction all sensitive fields are wiped.
class Vault {
public:
    // Create a brand-new vault file at `path` with the given master password.
    // Generates fresh Argon2id parameters + salt, writes an empty vault.
    static Vault create(const std::wstring& path, const SecureString& master_password);

    // Open an existing vault file. Throws vault_error if the password is
    // wrong or the file is corrupt / tampered.
    static Vault open(const std::wstring& path, const SecureString& master_password);

    // Save all entries back to the file. Re-encrypts every block.
    // Throws vault_error on I/O or crypto failure.
    void save();

    // Force-close without saving. Wipes keys + entries.
    void close();

    // CRUD
    std::string add(Entry e);            // returns id
    bool        update(Entry e);         // returns false if id not found
    bool        remove(const std::string& id);
    const Entry* find(const std::string& id) const;
    const std::vector<Entry>& entries() const { return entries_; }
    std::vector<Entry>& entries() { return entries_; }

    const std::wstring& path() const { return path_; }
    bool dirty() const { return dirty_; }
    void mark_dirty() { dirty_ = true; }

    ~Vault();
    Vault(Vault&&) noexcept;
    Vault& operator=(Vault&&) noexcept;
    Vault(const Vault&) = delete;
    Vault& operator=(const Vault&) = delete;

private:
    Vault() = default;

    std::wstring path_;
    Argon2Params argon2_;
    DerivedKeys keys_;
    std::vector<Entry> entries_;
    bool dirty_ = false;
    bool opened_ = false;
    std::int64_t vault_created_ = 0;  // unix ts, set at create() or open()
};

} // namespace passvault::core
