// util/string_util.h — small string conversion helpers used by the storage
// layer to talk to Windows wide-char file APIs.
#pragma once

#include <string>
#include <vector>

namespace passvault::util {

std::wstring utf8_to_wide(const std::string& s);
std::string  wide_to_utf8(const std::wstring& s);

// Hex helpers for IDs / hashes.
std::string to_hex(const std::uint8_t* data, std::size_t n);
std::vector<std::uint8_t> from_hex(const std::string& hex);

} // namespace passvault::util
