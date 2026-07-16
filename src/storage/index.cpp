#include "index.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <sstream>
#include <stdexcept>

namespace passvault::storage {

using passvault::core::format::kHmacLen;
using passvault::core::format::kNonceLen;
using passvault::core::format::kTagLen;
using nlohmann::json;

namespace {

std::string hex_str(const std::uint8_t* p, std::size_t n) {
    static const char* h = "0123456789abcdef";
    std::string s; s.reserve(n * 2);
    for (std::size_t i = 0; i < n; ++i) {
        s.push_back(h[p[i] >> 4]);
        s.push_back(h[p[i] & 0xF]);
    }
    return s;
}

std::vector<std::uint8_t> hex_to_bytes(const std::string& s) {
    std::vector<std::uint8_t> out;
    if (s.size() % 2) return out;
    out.reserve(s.size() / 2);
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < s.size(); i += 2) {
        int hi = val(s[i]), lo = val(s[i + 1]);
        if (hi < 0 || lo < 0) return {};
        out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return out;
}

} // namespace

void compute_name_hash(const std::string& name,
                       const passvault::core::SecureBytes& mac_key,
                       std::uint8_t out[kHmacLen]) {
    auto h = passvault::core::hmac_sha256(mac_key,
        reinterpret_cast<const std::uint8_t*>(name.data()), name.size());
    std::memcpy(out, h.data(), kHmacLen);
}

std::vector<std::uint8_t> serialize_index(const std::vector<IndexEntry>& entries) {
    json arr = json::array();
    for (const auto& e : entries) {
        arr.push_back({
            {"id", e.id},
            {"name_hash", hex_str(e.name_hash, kHmacLen)},
            {"block_offset", e.block_offset},
            {"block_length", e.block_length},
            {"nonce", hex_str(e.nonce, kNonceLen)},
            {"tag", hex_str(e.tag, kTagLen)},
        });
    }
    std::string s = arr.dump();
    return {s.begin(), s.end()};
}

std::vector<IndexEntry> parse_index(const std::uint8_t* data, std::size_t n) {
    std::vector<IndexEntry> out;
    if (n == 0) return out;
    json arr = json::parse(std::string(reinterpret_cast<const char*>(data), n));
    if (!arr.is_array()) throw std::runtime_error("index: root is not array");
    for (auto& el : arr) {
        IndexEntry e;
        e.id = el.at("id").get<std::string>();
        auto nh = hex_to_bytes(el.at("name_hash").get<std::string>());
        if (nh.size() != kHmacLen) throw std::runtime_error("index: bad name_hash");
        std::memcpy(e.name_hash, nh.data(), kHmacLen);
        e.block_offset = el.at("block_offset").get<std::uint32_t>();
        e.block_length = el.at("block_length").get<std::uint32_t>();
        auto nc = hex_to_bytes(el.at("nonce").get<std::string>());
        if (nc.size() != kNonceLen) throw std::runtime_error("index: bad nonce");
        std::memcpy(e.nonce, nc.data(), kNonceLen);
        auto tg = hex_to_bytes(el.at("tag").get<std::string>());
        if (tg.size() != kTagLen) throw std::runtime_error("index: bad tag");
        std::memcpy(e.tag, tg.data(), kTagLen);
        out.push_back(std::move(e));
    }
    return out;
}

} // namespace passvault::storage
