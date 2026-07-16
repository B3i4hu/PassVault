# Build Guide

## Prerequisites

| Tool | Version | Purpose |
|------|---------|---------|
| Visual Studio 2022 | 17.x (with **Desktop development with C++** workload) | MSVC compiler & Windows SDK |
| CMake | 3.20+ | Build system generation |
| vcpkg | latest | C++ package management (manifest mode) |

### Verify toolchain

```powershell
# CMake
cmake --version

# MSVC (run from Visual Studio Developer PowerShell or any terminal)
cl --version

# vcpkg — ensure environment variable is set
$env:VCPKG_ROOT = "C:\vcpkg"   # your actual vcpkg path
```

> If `cl` is not found, open **"Developer PowerShell for VS 2022"** from the Start menu or run:
> ```powershell
> & "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\Launch-VsDevShell.ps1"
> ```

---

## Configure presets

The project provides three presets defined in `CMakePresets.json`:

| Preset | Generator | Build type | Binary dir |
|--------|-----------|------------|------------|
| `default` | Ninja | Release | `build/default` |
| `msvc-x64` | Visual Studio 17 2022 | *(config-time)* | `build/msvc-x64` |
| `debug` | Ninja | Debug | `build/debug` |

**Note:** The `default` and `debug` presets require **Ninja** (bundled with VS2022 as `C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\MSBuild\Ninja\ninja.exe`).
If Ninja is not on your `PATH` or you are building from a non-VS shell, use the `msvc-x64` preset instead.

---

## Step-by-step build

### 1. Set up vcpkg

```powershell
$env:VCPKG_ROOT = "C:\vcpkg"   # set to your vcpkg checkout path
```

> If you do not have vcpkg installed:
> ```powershell
> git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
> C:\vcpkg\bootstrap-vcpkg.bat
> ```

### 2. Configure

Choose one preset:

```powershell
# Option A: MSVC (recommended, no Ninja required)
cmake --preset msvc-x64 -B build/msvc-x64

# Option B: Ninja (default)
cmake --preset default

# Option C: Debug build (Ninja)
cmake --preset debug
```

The first configure will automatically invoke `vcpkg` to download and build all dependencies:
OpenSSL 3.x, argon2, glfw3, imgui (with glfw+opengl3 bindings), nlohmann-json, and GTest.

### 3. Build

```powershell
# After --preset msvc-x64 configure:
cmake --build build/msvc-x64 --config Release --parallel

# After --preset default configure:
cmake --build build/default --parallel

# After --preset debug configure:
cmake --build build/debug --parallel
```

> Use `--parallel` (or `-j`) to speed up with all CPU cores. Add `--verbose` for compiler command lines.

### 4. Run tests (optional)

```powershell
ctest --preset default           # after default build
ctest --test-dir build/msvc-x64  # after msvc-x64 build
```

---

## Build output

| Artifact | Path |
|----------|------|
| Main executable | `build/{preset}/src/Release/passvault.exe` (or `build/{preset}/src/passvault.exe` without `--config`) |
| Core crypto lib | `build/{preset}/src/core/Release/passvault_core.lib` |
| Storage lib | `build/{preset}/src/storage/Release/passvault_storage.lib` |
| UI lib | `build/{preset}/src/ui/Release/passvault_ui.lib` |
| Util lib | `build/{preset}/src/util/Release/passvault_util.lib` |
| Test binaries | `build/{preset}/tests/Release/test_crypto.exe`, `test_vault.exe`, `test_block_file.exe` |

Runtime DLLs (`libcrypto-3-x64.dll`, `argon2.dll`, `glfw3.dll`) are copied to the same directory as the executable by the build system.

To run:

```powershell
.\build\msvc-x64\src\Release\passvault.exe
```

---

## Quick one-liner (clean build)

If you already have all prerequisites:

```powershell
$env:VCPKG_ROOT = "C:\vcpkg"
rm -r build/msvc-x64 -Force -ErrorAction SilentlyContinue
cmake --preset msvc-x64
cmake --build build/msvc-x64 --config Release --parallel
```

---

## Common issues

### Ninja not found

```
CMake Error: Generator: build tool execution failed, command was:
  ninja
```

**Fix:** Use the `msvc-x64` preset (Visual Studio generator) instead of `default`, or add Ninja to your PATH:
```powershell
$env:PATH += ";C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\MSBuild\Ninja"
```

### OpenSSL 3.x deprecation warnings

```
warning C4996: 'HMAC_CTX_new': Since OpenSSL 3.0
```

These are harmless for now. The HMAC code still works but uses legacy OpenSSL 3.0 APIs. A future update should migrate to the EVP MAC API.

### vcpkg not found

```
Could not find VcpkgRoot
```

**Fix:** Set `VCPKG_ROOT`:
```powershell
$env:VCPKG_ROOT = "C:\vcpkg"
```
And make sure vcpkg is bootstrapped.

### MSVC not found from bash (MSYS2 / Git Bash)

If you are using a bash shell on Windows (e.g. Git Bash, MSYS2, Cygwin), MSVC is not on the `PATH` by default. Solutions:

1. Use **Developer PowerShell for VS 2022** instead.
2. Or from bash, call the VS dev environment script first:
   ```bash
   export VCPKG_ROOT="C:/vcpkg"
   source "C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/Tools/InitVisualStudio.bash" 2>/dev/null || \
   eval "$(cmd.exe /c "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" "&&" set | sed -n 's/^\([^=]*\)=\(.*\)/\1="\2"; export/p' | grep -E "^(PATH|INCLUDE|LIB|LIBPATH)=")"
   cmake --preset msvc-x64
   cmake --build build/msvc-x64 --config Release --parallel
   ```

---

## CMake options

| Option | Default | Description |
|--------|---------|-------------|
| `PASSVAULT_BUILD_TESTS` | ON | Build GTest-based unit tests |
| `PASSVAULT_BUILD_GUI` | ON | Build ImGui desktop UI (`OFF` for headless builds) |

Override on the command line:

```powershell
cmake --preset msvc-x64 -DPASSVAULT_BUILD_TESTS=OFF
```

---

## Project structure

```
PassVault/
├── CMakeLists.txt              # Root CMake
├── CMakePresets.json           # Presets: default, msvc-x64, debug
├── vcpkg.json                  # Manifest (dependencies)
├── src/
│   ├── CMakeLists.txt          # Source subdirectories + main()
│   ├── main.cpp
│   ├── core/                   # Crypto primitives + vault logic
│   │   ├── crypto.h / .cpp     # AES-256-GCM, Argon2id, HKDF, HMAC
│   │   ├── secret_wipe.h       # SecureString / SecureBytes (RAII wipe)
│   │   ├── vault.h / .cpp      # Vault create/open/add/get/save
│   │   └── vault_format.h      # Constants & format structs
│   ├── storage/                # File I/O
│   │   ├── block_file.h / .cpp # Encrypted block file reader/writer
│   │   └── index.h / .cpp      # Entry index (de)serialization
│   ├── ui/                     # Dear ImGui interface
│   │   ├── app.h / .cpp        # Main loop, state machine, dialogs
│   │   ├── theme.h / .cpp      # Color scheme & style
│   │   ├── unlock_window.h/.cpp# Unlock / new-vault screen
│   │   ├── main_window.h / .cpp# Vault browser & entry list
│   │   └── entry_editor.h / .cpp# Add / edit entry form
│   └── util/                   # Cross-platform helpers
│       └── string_util.h / .cpp# UTF-8 <-> wide, hex encode/decode
└── tests/
    ├── CMakeLists.txt
    ├── test_crypto.cpp
    ├── test_vault.cpp
    └── test_block_file.cpp
```
