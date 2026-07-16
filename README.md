# PassVault

PassVault is a local-first password manager for Windows. It encrypts your credentials with AES-256-GCM and Argon2id into a single .kpv2 file. No cloud, no subscription, no telemetry — you own your data, full stop.

PassVault is for people who don't need cross-device sync and want radical simplicity. Your vault is just a file — back it up with a USB stick, an encrypted archive, or a private NAS. No server to trust, no account to lose, no background process phoning home.

- **Crypto**: AES-256-GCM authenticated encryption, Argon2id key derivation (t=3, m=64 MiB, p=4).
- **Storage**: Block-encrypted `.kpv2` file with separate nonce per block, HMAC-SHA256 footer for tamper detection.
- **UI**: Dear ImGui desktop application (GLFW + OpenGL3/DirectX11 backend).
- **Build**: CMake + vcpkg manifest mode.
- **Platform**: Windows (x64).

## Demo

![](./assets/screenshots/main.png)
![](./assets/screenshots/FirstRun.png)
![](./assets/screenshots/main.png)
![](./assets/screenshots/NewEntry.png)
![](./assets/screenshots/Unlock.png)

## Build (Windows)

Prerequisites:
- Visual Studio 2022 (with C++ workload)
- CMake 3.20+
- Ninja (optional but recommended; bundled VS2022 has it)
- vcpkg, with the `VCPKG_ROOT` environment variable pointing at its checkout

Quick bootstrap (PowerShell):
```powershell
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
$env:VCPKG_ROOT = "C:\vcpkg"
```

Then in the project directory:
```powershell
cmake --preset default
cmake --build --preset default
ctest --preset default
```

The executable `passvault.exe` will be in `build/default/`. To run it directly:
```powershell
.\build\default\passvault.exe
```

If you prefer the Visual Studio generator:
```powershell
cmake --preset msvc-x64
cmake --build --preset msvc-x64 --config Release
```

## Quick start

1. First launch — click "New Vault", choose a master password (twice), pick a save path.
2. Subsequent launches — open an existing `.kpv2` file and unlock with the master password.
3. Add entries from the toolbar (Ctrl+N), search via Ctrl+F, lock via Ctrl+L.
4. **Don't forget to click Save** — add/edit/delete operations live in memory until you Save.

## Shortcuts

| Key | Action |
|-----|--------|
| Ctrl+N | New entry |
| Ctrl+F | Focus search |
| Ctrl+L | Lock vault |
| Esc | Clear search |

## Security design

- **Key derivation**: Argon2id with salt=16B random, t=3, m=64 MiB, p=4. The salt and parameters are stored in plaintext in the header (this is standard and safe — they're not secrets). The Argon2id output is the 32-byte master key.
- **Subkey derivation**: HKDF-SHA256 extracts two sub-keys from the master: `enc_key` for AES-256-GCM, `mac_key` for HMAC-SHA256.
- **Per-entry encryption**: each entry is a self-contained AES-256-GCM block with a fresh 96-bit nonce from `RAND_bytes`. The tag is 128-bit.
- **Master password verification**: `HMAC-SHA256(mac_key, "passvault/verify")` stored in the encrypted header. Compared in constant time at unlock. Wrong password → failed tag verification.
- **Tamper detection**: a 32-byte HMAC-SHA256 footer covers every byte above it, so any modification (including a single bit flip in an entry block or in the index) is caught at load time.
- **Memory hygiene**: `SecureString` and `SecureBytes` types wipe their buffers on destruction using a volatile-function-pointer indirection that defeats dead-store elimination.
- **Auto-lock**: 5 minutes of input idle returns to the unlock screen, wiping in-memory entries and keys.
- **Clipboard auto-clear**: copying a password sets the OS clipboard and schedules `EmptyClipboard` 30 seconds later.
- **Atomic save**: writes go to `path.tmp`, then `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING` so a power loss during save never corrupts the previous file.

## Known limitations (first release)

- **Password in JSON**: entry plaintext is serialized via nlohmann::json, which uses `std::string` internally — that memory is *not* wiped after serialization. A pagefile or memory dump could in principle recover it. Future work: custom JSON writer that targets a `SecureString`.
- **No merge / sync**: single-file, single-user.
- **No autofill / browser extension**: clipboard only.
- **No attachments / custom fields**: only name/username/password/url/notes/tags.
- **Full-rewrite save**: each save rewrites the entire file. For typical personal vaults (<1000 entries) this is negligible; for very large vaults an incremental log-structured writer would be a natural extension.

## File format (`.kpv2`)

```
"KPV2" magic (4B)
uint16 version (= 0x0002)
uint32 header_len
header (header_len bytes):
  plain metadata (64B): t(4) m(4) p(4) salt(16) + 40 reserved
  encrypted header blob: nonce(12) + ciphertext + tag(16)
uint32 index_len
encrypted index blob:  nonce(12) + ciphertext + tag(16)
entry block 1: nonce(12) + ciphertext + tag(16)
entry block 2: ...
HMAC-SHA256 footer (32B, covers everything above)
```

All integers are little-endian. The encrypted header JSON contains:
- `kdf` = `"Argon2id"`, `cipher` = `"AES-256-GCM"`
- `argon2`: `{t, m, p, salt}` (mirror of the plain metadata, for forward-compat)
- `verify`: hex HMAC for password verification
- `created`, `modified`: unix timestamps

The index JSON is an array of `{id, name_hash, block_offset, block_length, nonce, tag}` entries. `name_hash` is `HMAC-SHA256(mac_key, name_utf8)` so the UI could in future show a list of names without decrypting blocks.

## License

MIT — see [LICENSE](LICENSE) for details.
