# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build commands

```powershell
# Configure + build + test (requires VCPKG_ROOT env var pointing to a vcpkg checkout)
cmake --preset default
cmake --build --preset default --parallel
ctest --preset default

# Alternative: Visual Studio generator (no Ninja needed)
cmake --preset msvc-x64
cmake --build build/msvc-x64 --config Release --parallel

# Run a single test binary
.\build\default\tests\test_crypto.exe
.\build\default\tests\test_vault.exe
.\build\default\tests\test_block_file.exe

# Build without tests/GUI
cmake --preset msvc-x64 -DPASSVAULT_BUILD_TESTS=OFF -DPASSVAULT_BUILD_GUI=OFF
```

`VCPKG_ROOT` must point to a bootstrapped vcpkg checkout. Dependencies (OpenSSL, argon2, GLFW3, Dear ImGui, nlohmann-json, GTest) are resolved via `vcpkg.json` manifest mode.

## Architecture

Four static libraries linked into a single `passvault.exe`:

| Library | Responsibility |
|---------|---------------|
| `passvault_core` | Crypto (AES-256-GCM, Argon2id, HKDF, HMAC), secure memory types (`SecureString`/`SecureBytes`), `Vault` CRUD |
| `passvault_storage` | Encrypted block I/O (`encrypt_block`/`decrypt_block`), `IndexEntry` serialization, file-level HMAC |
| `passvault_ui` | Dear ImGui desktop app (GLFW + OpenGL3), state machine, Win32 dialogs |
| `passvault_util` | UTF-8 ↔ wide string conversion, hex encode/decode |

`main.cpp` provides two entry points: `WinMain` (GUI subystem, no console) and `main` (console, for test convenience). Both instantiate `passvault::ui::App` and call `run()`.

### UI state machine

```
FirstRun → Unlock → Browse ⇄ EditEntry
                  ↕        → ConfirmDelete
                Lock
```

- **FirstRun**: create a new vault (master password, save path, fresh Argon2 params + empty entry list)
- **Unlock**: open existing `.kpv2` — derive keys from password + stored salt/params, verify against header HMAC
- **Browse**: entry list (filterable via Ctrl+F), detail panel, toolbar (Save, Lock, New, Delete)
- **EditEntry** / **ConfirmDelete**: modal overlays

### Vault data flow

1. **Create**: `Vault::create(path, pw)` — generates Argon2id salt, derives keys, writes empty vault to `.kpv2`
2. **Open**: `Vault::open(path, pw)` — reads header, re-derives keys, verifies HMAC, decrypts index + all entry blocks, populates in-memory `entries_`
3. **CRUD**: entries mutated in memory; `dirty_` flag tracks unsaved changes
4. **Save**: `Vault::save()` — re-encrypts every block (fresh nonces), serializes index, computes HMAC footer, writes atomically to `path.tmp` then `MoveFileExW` rename

### File format (`.kpv2`)

```
KPV2 magic (4B) | version uint16 | header_len uint32 | header (encrypted JSON)
| index_len uint32 | index (encrypted JSON array)
| entry blocks... (nonce 12B + ciphertext + tag 16B each)
| HMAC-SHA256 footer (32B, covers all bytes above)
```

All integers little-endian. Each entry block has its own random nonce. The HMAC footer catches any tampering at load time.

### Crypto key hierarchy

```
master password
  → Argon2id (salt, t=3, m=64MiB, p=4) → 32B master key
    → HKDF-SHA256(master, "passvault/enc") → 32B enc_key (AES-256-GCM)
    → HKDF-SHA256(master, "passvault/mac") → 32B mac_key (HMAC-SHA256)
```

`mac_key` is used for: header verification HMAC, entry name_hash computation, and the file footer HMAC.

### Security properties

- `SecureString` and `SecureBytes` wipe their buffers on destruction via volatile function pointer indirection (defeats dead-store elimination)
- Auto-lock after 5 minutes of input idle wipes in-memory keys and entries
- Clipboard auto-clear schedules `EmptyClipboard` 30s after copying a password
- Atomic save: write to `.tmp`, then `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING`
- Win32 common dialogs (file open/save) are deferred via `PendingAction` enum — they must NOT be called during ImGui frame rendering (message pump corruption)
- Known weakness: `nlohmann::json` serialization uses `std::string` internally, so plaintext may linger un-wiped in heap after serialization

### Namespaces

- `passvault::core` — crypto, vault logic, secure types, format constants
- `passvault::storage` — block file, index
- `passvault::ui` — ImGui app, state machine, windows
- `passvault::util` — string conversion helpers
