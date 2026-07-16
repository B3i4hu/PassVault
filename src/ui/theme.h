#pragma once

#include <string>

namespace passvault::ui::theme {

// Apply a dark theme tuned for the password manager. Call after ImGui::NewFrame
// once per session (style colors are idempotent).
void apply();

// Try to load a CJK-capable TTF from a few well-known Windows paths. Falls back
// to ImGui's default font if none found. Must be called *before* NewFrame and
// after the ImGui context is created, but before any rendering occurs.
// Returns true if a CJK font was actually loaded.
bool load_default_font();

} // namespace passvault::ui::theme
