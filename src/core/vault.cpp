// vault.cpp — load/save + in-memory CRUD for the .kpv2 file.
//
// Strategy: full rewrite on save. Data sets are small (hundreds of entries,
// each a few hundred bytes), so the simpler whole-file rewrite beats a
// log-structured append. We keep the on-disk block layout (each entry is a
// self-authenticated GCM block) so future incremental updates are easy to
// add without a format change.

#include "vault.h"
#include "vault_format.h"
#include "secret_wipe.h"
#include "../storage/block_file.h"
#include "../storage/index.h"
#include "../util/string_util.h"

#include <nlohmann/json.hpp>

#include <Windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace passvault::core {

using passvault::storage::Block;
using passvault::storage::IndexEntry;
using passvault::storage::encrypt_block;
using passvault::storage::decrypt_block;
using passvault::storage::serialize_block;
using passvault::storage::compute_name_hash;
using passvault::storage::serialize_index;
using passvault::storage::parse_index;
using passvault::util::utf8_to_wide;
using passvault::util::wide_to_utf8;
using passvault::util::to_hex;
using passvault::util::from_hex;
using passvault::core::format::kMagic;
using passvault::core::format::kCurrentVersion;
using passvault::core::format::kKeyLen;
using passvault::core::format::kNonceLen;
using passvault::core::format::kTagLen;
using passvault::core::format::kSaltLen;
using passvault::core::format::kHmacLen;
using passvault::core::format::kArgon2TimeCost;
using passvault::core::format::kArgon2MemoryKiB;
using passvault::core::format::kArgon2Parallelism;
using passvault::core::format::kHkdfInfoEnc;
using passvault::core::format::kHkdfInfoMac;
using passvault::core::format::kVerifyString;
using nlohmann::json;

namespace {

// ---- little-endian helpers ----
void put_u16(std::vector<std::uint8_t>& v, std::uint16_t x) {
    v.push_back(static_cast<std::uint8_t>(x & 0xFF));
    v.push_back(static_cast<std::uint8_t>((x >> 8) & 0xFF));
}
void put_u32(std::vector<std::uint8_t>& v, std::uint32_t x) {
    v.push_back(static_cast<std::uint8_t>(x & 0xFF));
    v.push_back(static_cast<std::uint8_t>((x >> 8) & 0xFF));
    v.push_back(static_cast<std::uint8_t>((x >> 16) & 0xFF));
    v.push_back(static_cast<std::uint8_t>((x >> 24) & 0xFF));
}
std::uint16_t get_u16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0]) | (static_cast<std::uint16_t>(p[1]) << 8);
}
std::uint32_t get_u32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0])
         | (static_cast<std::uint32_t>(p[1]) << 8)
         | (static_cast<std::uint32_t>(p[2]) << 16)
         | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::string new_uuid() {
    std::uint8_t raw[16];
    random_bytes(raw, 16);
    // RFC 4122 v4 markers
    raw[6] = (raw[6] & 0x0F) | 0x40;
    raw[8] = (raw[8] & 0x3F) | 0x80;
    return to_hex(raw, 16);
}

std::int64_t now_unix() {
    return static_cast<std::int64_t>(std::time(nullptr));
}

// ---- header plaintext JSON ----
json header_to_json(const Argon2Params& p, const std::uint8_t verify_hmac[kHmacLen],
                    std::int64_t created, std::int64_t modified) {
    json j;
    j["kdf"] = "Argon2id";
    j["cipher"] = "AES-256-GCM";
    j["argon2"] = {
        {"t", p.time_cost},
        {"m", p.memory_kib},
        {"p", p.parallelism},
        {"salt", to_hex(p.salt.data(), p.salt.size())},
    };
    j["verify"] = to_hex(verify_hmac, kHmacLen);
    j["created"] = created;
    j["modified"] = modified;
    return j;
}

// Reads the entire file into memory. Throws vault_error on I/O error or
// if the file is empty / too large.
std::vector<std::uint8_t> read_whole_file(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw vault_error("cannot open file");
    std::streamsize sz = f.tellg();
    if (sz < 128) throw vault_error("file too small / not a vault");
    if (sz > 64 * 1024 * 1024) throw vault_error("file too large");
    f.seekg(0);
    std::vector<std::uint8_t> buf(static_cast<size_t>(sz));
    f.read(reinterpret_cast<char*>(buf.data()), sz);
    if (!f) throw vault_error("read error");
    return buf;
}

// Atomic save: write to `path + ".tmp"` then rename to `path`.
void write_whole_file(const std::wstring& path, const std::vector<std::uint8_t>& data) {
    std::wstring tmp = path + L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) throw vault_error("cannot open tmp file for write");
        f.write(reinterpret_cast<const char*>(data.data()),
                static_cast<std::streamsize>(data.size()));
        if (!f) throw vault_error("write error");
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD err = GetLastError();
        std::ostringstream oss;
        oss << "rename failed: " << err;
        throw vault_error(oss.str());
    }
}

// Compute verify_hmac = HMAC-SHA256(mac_key, kVerifyString).
void compute_verify_hmac(const SecureBytes& mac_key, std::uint8_t out[kHmacLen]) {
    auto h = hmac_sha256(mac_key,
        reinterpret_cast<const std::uint8_t*>(kVerifyString),
        std::strlen(kVerifyString));
    std::memcpy(out, h.data(), kHmacLen);
}

// Encrypt a JSON-serialized entry under enc_key with per-entry nonce.
Block encrypt_entry_block(const std::uint8_t enc_key[32],
                          const json& entry_json,
                          const std::uint8_t* aad, std::size_t aad_len) {
    std::string s = entry_json.dump();
    return encrypt_block(enc_key,
        reinterpret_cast<const std::uint8_t*>(s.data()), s.size(),
        aad, aad_len);
}

json entry_to_json(const Entry& e) {
    json j;
    j["id"] = e.id;
    j["name"] = e.name;
    j["username"] = e.username;
    j["password"] = e.password.str();
    j["url"] = e.url;
    j["notes"] = e.notes;
    j["tags"] = e.tags;
    j["created"] = e.created;
    j["modified"] = e.modified;
    return j;
}

Entry entry_from_json(const json& j) {
    Entry e;
    e.id = j.value("id", "");
    e.name = j.value("name", "");
    e.username = j.value("username", "");
    e.password = SecureString(j.value("password", std::string()));
    e.url = j.value("url", "");
    e.notes = j.value("notes", "");
    if (j.contains("tags") && j["tags"].is_array()) {
        for (auto& t : j["tags"]) e.tags.push_back(t.get<std::string>());
    }
    e.created = j.value("created", static_cast<std::int64_t>(0));
    e.modified = j.value("modified", static_cast<std::int64_t>(0));
    return e;
}

} // namespace

Vault Vault::create(const std::wstring& path, const SecureString& master_password) {
    Vault v;
    v.path_ = path;
    v.argon2_.time_cost = kArgon2TimeCost;
    v.argon2_.memory_kib = kArgon2MemoryKiB;
    v.argon2_.parallelism = kArgon2Parallelism;
    v.argon2_.salt = random_bytes(kSaltLen);

    v.keys_ = derive_keys(master_password, v.argon2_);

    v.vault_created_ = now_unix();

    std::uint8_t verify_hmac[kHmacLen];
    compute_verify_hmac(v.keys_.mac, verify_hmac);
    v.entries_.clear();
    v.dirty_ = false;
    v.opened_ = true;

    // Write the empty vault.
    v.save();
    return v;
}

Vault Vault::open(const std::wstring& path, const SecureString& master_password) {
    auto bytes = read_whole_file(path);
    if (bytes.size() < 4 + 2 + 4 + 4 + kHmacLen)
        throw vault_error("file too small");

    if (std::memcmp(bytes.data(), kMagic, 4) != 0)
        throw vault_error("bad magic (not a .kpv2 file)");
    std::uint16_t version = get_u16(bytes.data() + 4);
    if (version != kCurrentVersion)
        throw vault_error("unsupported version");

    std::uint32_t header_len = get_u32(bytes.data() + 6);
    if (header_len > bytes.size() - 4 - 2 - 4 - 4 - kHmacLen)
        throw vault_error("header length out of range");

    // First we need to recover Argon2 params from the header. But the
    // header is encrypted! Chicken-and-egg. Solution: store Argon2 params
    // *in plaintext* as a fixed-size region at the start of the header
    // (i.e. immediately after the 10-byte file prefix: magic+version+len).
    // Plain metadata layout: t(4) m(4) p(4) salt(16) + 40 bytes reserved = 68B.
    constexpr std::size_t kFilePrefixLen = 10;       // magic(4) + version(2) + len(4)
    constexpr std::size_t kPlainMetaOff = kFilePrefixLen;
    constexpr std::size_t kPlainMetaLen = 68;
    if (header_len < kPlainMetaLen)
        throw vault_error("header too small (missing plain metadata)");

    Argon2Params params;
    const std::uint8_t* meta = bytes.data() + kPlainMetaOff;
    params.time_cost   = get_u32(meta + 0);
    params.memory_kib  = get_u32(meta + 4);
    params.parallelism = get_u32(meta + 8);
    SecureBytes salt(kSaltLen);
    std::memcpy(salt.data(), meta + 12, kSaltLen);
    params.salt = salt;

    // Now derive keys with these params.
    auto keys = derive_keys(master_password, params);

    // Decrypt the encrypted header (everything after plain metadata).
    std::size_t enc_header_off = kPlainMetaOff + kPlainMetaLen;
    std::size_t enc_header_len = header_len - kPlainMetaLen;    if (enc_header_len < kNonceLen + kTagLen)
        throw vault_error("encrypted header truncated");

    // Encrypted header layout: nonce(12) + ciphertext + tag(16).
    std::vector<std::uint8_t> header_pt;
    {
        Block b;
        std::memcpy(b.nonce, bytes.data() + enc_header_off, kNonceLen);
        std::size_t ct_len = enc_header_len - kNonceLen - kTagLen;
        b.ciphertext.assign(bytes.data() + enc_header_off + kNonceLen,
                            bytes.data() + enc_header_off + kNonceLen + ct_len);
        std::memcpy(b.tag, bytes.data() + enc_header_off + enc_header_len - kTagLen, kTagLen);
        if (!decrypt_block(keys.enc.data(), b, nullptr, 0, header_pt))
            throw vault_error("header decryption failed (wrong password or corrupt file)");
    }

    // Parse header JSON and check verify_hmac.
    json header = json::parse(std::string(reinterpret_cast<const char*>(header_pt.data()),
                                          header_pt.size()));
    std::string verify_hex = header.value("verify", "");
    auto expected = from_hex(verify_hex);
    if (expected.size() != kHmacLen) throw vault_error("bad verify field");
    std::uint8_t actual[kHmacLen];
    compute_verify_hmac(keys.mac, actual);
    if (!constant_time_equal(expected.data(), actual, kHmacLen))
        throw vault_error("wrong master password");

    // Verify footer HMAC over everything above the footer.
    std::size_t footer_off = bytes.size() - kHmacLen;
    auto computed_footer = hmac_sha256(keys.mac, bytes.data(), footer_off);
    if (!constant_time_equal(computed_footer.data(),
                             bytes.data() + footer_off, kHmacLen))
        throw vault_error("file tamper detected (footer HMAC mismatch)");

    // Parse + decrypt the index.
    // header_len covers bytes [10 .. 10+header_len); the 4-byte index_len
    // field follows immediately after, so index_size_off = 10 + header_len.
    std::size_t index_size_off = 10 + header_len;
    if (index_size_off + 4 > footer_off)
        throw vault_error("index length out of range");
    std::uint32_t index_len = get_u32(bytes.data() + index_size_off);
    std::size_t index_off = index_size_off + 4;
    if (index_off + index_len > footer_off)
        throw vault_error("index out of range");

    // Index is encrypted as one GCM block with its own nonce+tag.
    std::vector<IndexEntry> idx;
    if (index_len == 0) {
        // empty vault — fine
    } else if (index_len < kNonceLen + kTagLen) {
        throw vault_error("index truncated");
    } else {
        Block ib;
        std::memcpy(ib.nonce, bytes.data() + index_off, kNonceLen);
        std::size_t ct_len = index_len - kNonceLen - kTagLen;
        ib.ciphertext.assign(bytes.data() + index_off + kNonceLen,
                             bytes.data() + index_off + kNonceLen + ct_len);
        std::memcpy(ib.tag, bytes.data() + index_off + index_len - kTagLen, kTagLen);
        std::vector<std::uint8_t> index_pt;
        if (!decrypt_block(keys.enc.data(), ib, nullptr, 0, index_pt))
            throw vault_error("index decryption failed");
        idx = parse_index(index_pt.data(), index_pt.size());
    }

    // Decrypt each entry block into Entry objects.
    std::vector<Entry> entries;
    entries.reserve(idx.size());
    for (const auto& ie : idx) {
        if (ie.block_offset + ie.block_length > footer_off)
            throw vault_error("entry block out of range");
        Block b;
        if (ie.block_length < kNonceLen + kTagLen)
            throw vault_error("entry block too small");
        std::memcpy(b.nonce, bytes.data() + ie.block_offset, kNonceLen);
        std::size_t ct_len = ie.block_length - kNonceLen - kTagLen;
        b.ciphertext.assign(bytes.data() + ie.block_offset + kNonceLen,
                            bytes.data() + ie.block_offset + kNonceLen + ct_len);
        std::memcpy(b.tag, bytes.data() + ie.block_offset + ie.block_length - kTagLen, kTagLen);
        std::vector<std::uint8_t> pt;
        if (!decrypt_block(keys.enc.data(), b, nullptr, 0, pt))
            throw vault_error("entry block decryption failed");
        json ej = json::parse(std::string(reinterpret_cast<const char*>(pt.data()), pt.size()));
        entries.push_back(entry_from_json(ej));
    }

    Vault v;
    v.path_ = path;
    v.argon2_ = params;
    v.keys_ = std::move(keys);
    v.entries_ = std::move(entries);
    v.vault_created_ = header.value("created", now_unix());
    v.dirty_ = false;
    v.opened_ = true;
    return v;
}

void Vault::save() {
    if (!opened_) throw vault_error("vault not open");

    // 1) Build encrypted header.
    std::vector<std::uint8_t> file;
    file.insert(file.end(), kMagic, kMagic + 4);
    put_u16(file, kCurrentVersion);

    std::size_t header_len_off = file.size();
    put_u32(file, 0);

    put_u32(file, argon2_.time_cost);
    put_u32(file, argon2_.memory_kib);
    put_u32(file, argon2_.parallelism);
    file.insert(file.end(), argon2_.salt.data(),
                argon2_.salt.data() + argon2_.salt.size());
    file.insert(file.end(), 40, 0);

    std::uint8_t verify_hmac[kHmacLen];
    compute_verify_hmac(keys_.mac, verify_hmac);
    json header = header_to_json(argon2_, verify_hmac,
                                 vault_created_, now_unix());
    std::string header_str = header.dump();
    Block header_block = encrypt_block(keys_.enc.data(),
        reinterpret_cast<const std::uint8_t*>(header_str.data()), header_str.size(),
        nullptr, 0);
    auto header_blob = serialize_block(header_block);
    file.insert(file.end(), header_blob.begin(), header_blob.end());

    std::uint32_t header_len = static_cast<std::uint32_t>(file.size() - header_len_off - 4);
    file[header_len_off + 0] = static_cast<std::uint8_t>(header_len & 0xFF);
    file[header_len_off + 1] = static_cast<std::uint8_t>((header_len >> 8) & 0xFF);
    file[header_len_off + 2] = static_cast<std::uint8_t>((header_len >> 16) & 0xFF);
    file[header_len_off + 3] = static_cast<std::uint8_t>((header_len >> 24) & 0xFF);

    std::size_t header_end = file.size(); // index goes here

    // 2) Encrypt entries so we know each block's serialized size.
    std::vector<IndexEntry> idx;
    std::vector<std::vector<std::uint8_t>> entry_blobs;
    idx.reserve(entries_.size());
    entry_blobs.reserve(entries_.size());

    for (auto& e : entries_) {
        if (e.id.empty()) e.id = new_uuid();
        if (e.created == 0) e.created = now_unix();
        if (e.modified == 0) e.modified = now_unix();

        json ej = entry_to_json(e);
        std::string s = ej.dump();
        Block b = encrypt_block(keys_.enc.data(),
            reinterpret_cast<const std::uint8_t*>(s.data()), s.size(),
            nullptr, 0);

        IndexEntry ie;
        ie.id = e.id;
        compute_name_hash(e.name, keys_.mac, ie.name_hash);
        ie.block_offset = 0;
        ie.block_length = static_cast<std::uint32_t>(kNonceLen + b.ciphertext.size() + kTagLen);
        std::memcpy(ie.nonce, b.nonce, kNonceLen);
        std::memcpy(ie.tag, b.tag, kTagLen);

        idx.push_back(std::move(ie));
        entry_blobs.push_back(serialize_block(b));
    }

    // 3) Build the encrypted index.  The entry offsets depend on the
    //    index blob size, which in turn depends on the JSON-serialized
    //    offset values.  Since AES-GCM preserves plaintext length, the
    //    blob size is stable once the plaintext length stabilizes.
    //    Iterate a few times to converge on the exact blob size.
    std::size_t idx_blob_size = 28; // minimum: nonce(12) + empty_ct(0) + tag(16)
    Block idx_block;
    std::vector<std::uint8_t> idx_blob;
    for (int iter = 0; iter < 8; ++iter) {
        std::size_t off = header_end + 4 + idx_blob_size;
        for (std::size_t i = 0; i < entry_blobs.size(); ++i) {
            idx[i].block_offset = static_cast<std::uint32_t>(off);
            off += entry_blobs[i].size();
        }
        auto plain = serialize_index(idx);
        if (plain.empty()) {
            idx_block = encrypt_block(keys_.enc.data(), nullptr, 0, nullptr, 0);
        } else {
            idx_block = encrypt_block(keys_.enc.data(),
                plain.data(), plain.size(), nullptr, 0);
        }
        idx_blob = serialize_block(idx_block);
        if (idx_blob.size() == idx_blob_size) break;
        idx_blob_size = idx_blob.size();
    }

    // 4) Write index, entry blocks, footer.
    put_u32(file, static_cast<std::uint32_t>(idx_blob.size()));
    file.insert(file.end(), idx_blob.begin(), idx_blob.end());

    for (auto& blob : entry_blobs) {
        file.insert(file.end(), blob.begin(), blob.end());
    }

    auto footer = hmac_sha256(keys_.mac, file.data(), file.size());
    file.insert(file.end(), footer.data(), footer.data() + kHmacLen);

    write_whole_file(path_, file);
    dirty_ = false;
}

void Vault::close() {
    entries_.clear();
    keys_.enc.wipe();
    keys_.mac.wipe();
    keys_.master.wipe();
    opened_ = false;
}

Vault::~Vault() { close(); }
Vault::Vault(Vault&&) noexcept = default;
Vault& Vault::operator=(Vault&&) noexcept = default;

std::string Vault::add(Entry e) {
    if (e.id.empty()) e.id = new_uuid();
    if (e.created == 0) e.created = now_unix();
    if (e.modified == 0) e.modified = now_unix();
    std::string id = e.id;
    entries_.push_back(std::move(e));
    dirty_ = true;
    return id;
}

bool Vault::update(Entry e) {
    for (auto& existing : entries_) {
        if (existing.id == e.id) {
            e.modified = now_unix();
            existing = std::move(e);
            dirty_ = true;
            return true;
        }
    }
    return false;
}

bool Vault::remove(const std::string& id) {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->id == id) {
            it->password.wipe();
            entries_.erase(it);
            dirty_ = true;
            return true;
        }
    }
    return false;
}

const Entry* Vault::find(const std::string& id) const {
    for (auto& e : entries_) if (e.id == id) return &e;
    return nullptr;
}

} // namespace passvault::core
