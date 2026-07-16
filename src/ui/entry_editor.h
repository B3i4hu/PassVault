#pragma once

#include "../core/vault.h"

#include <string>

namespace passvault::ui::password_gen {

// Generate a password of `length` characters using the given character sets.
// All generation uses cryptographically secure RNG (rejection sampling to
// avoid modular bias).
std::string generate(int length,
                     bool use_lower,
                     bool use_upper,
                     bool use_digits,
                     bool use_symbols);

// Rough strength estimator: returns a 0..4 score similar to zxcvbn's bucket.
int strength_score(const std::string& pw);

} // namespace passvault::ui::password_gen
