// entry_editor.cpp — password generator + Edit Entry dialog helpers.
//
// The EditEntry modal is rendered directly from app.cpp via ImGui; this file
// only contains the helper functions (password generation, strength scoring).
#include "entry_editor.h"

#include "../core/crypto.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace passvault::ui::password_gen {

namespace {

std::uint32_t unbiased_random(std::uint32_t modulus) {
    if (modulus == 0) return 0;
    // Rejection sampling: pick uniform 32-bit, reject values that would
    // introduce modular bias.
    const std::uint32_t limit = (0x100000000u / modulus) * modulus;
    std::uint32_t v;
    do {
        std::uint8_t raw[4];
        passvault::core::random_bytes(raw, 4);
        v = static_cast<std::uint32_t>(raw[0])
          | (static_cast<std::uint32_t>(raw[1]) << 8)
          | (static_cast<std::uint32_t>(raw[2]) << 16)
          | (static_cast<std::uint32_t>(raw[3]) << 24);
    } while (v >= limit);
    return v % modulus;
}

} // namespace

std::string generate(int length,
                     bool use_lower,
                     bool use_upper,
                     bool use_digits,
                     bool use_symbols) {
    static const char* lower = "abcdefghijklmnopqrstuvwxyz";
    static const char* upper = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static const char* digits = "0123456789";
    static const char* symbols = "!@#$%^&*()-_=+[]{};:,.?/";
    std::string alphabet;
    if (use_lower)  alphabet += lower;
    if (use_upper)  alphabet += upper;
    if (use_digits) alphabet += digits;
    if (use_symbols) alphabet += symbols;
    if (alphabet.empty()) alphabet = lower;

    std::string out;
    out.reserve(length);
    for (int i = 0; i < length; ++i) {
        out.push_back(alphabet[unbiased_random(static_cast<std::uint32_t>(alphabet.size()))]);
    }
    return out;
}

int strength_score(const std::string& pw) {
    if (pw.empty()) return 0;
    int classes = 0;
    bool lower = false, upper = false, digit = false, sym = false;
    for (char c : pw) {
        if (c >= 'a' && c <= 'z') lower = true;
        else if (c >= 'A' && c <= 'Z') upper = true;
        else if (c >= '0' && c <= '9') digit = true;
        else sym = true;
    }
    if (lower) ++classes;
    if (upper) ++classes;
    if (digit) ++classes;
    if (sym) ++classes;
    if (pw.size() < 8) return 1;
    if (pw.size() < 12) return std::min(2, 1 + classes / 2);
    if (pw.size() < 16) return std::min(3, 2 + classes / 2);
    return std::min(4, 3 + classes / 3);
}

} // namespace passvault::ui::password_gen
