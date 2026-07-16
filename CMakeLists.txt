cmake_minimum_required(VERSION 3.20)

project(PassVault
  VERSION 0.1.0
  DESCRIPTION "Modern local password manager (AES-256-GCM + Argon2id, ImGui UI)"
  LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Universal warning flags (MSVC / GCC/Clang)
if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion
                     -Wno-sign-conversion -Wnon-virtual-dtor)
endif()

option(PASSVAULT_BUILD_TESTS "Build unit tests" ON)
option(PASSVAULT_BUILD_GUI "Build ImGui GUI application" ON)

find_package(OpenSSL REQUIRED)
find_package(unofficial-argon2 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

# Nanosvg — single-header SVG rasterizer, loaded at configure time.
set(NANOSVG_DIR "${CMAKE_BINARY_DIR}/_deps/nanosvg")
if(NOT EXISTS "${NANOSVG_DIR}/nanosvg.h")
  file(DOWNLOAD
    https://raw.githubusercontent.com/memononen/nanosvg/master/src/nanosvg.h
    "${NANOSVG_DIR}/nanosvg.h"
    TIMEOUT 30
    STATUS NANOSVG_DL1
  )
  if(NOT NANOSVG_DL1 EQUAL 0)
    message(WARNING "nanosvg.h download failed — window icon disabled")
    file(WRITE "${NANOSVG_DIR}/nanosvg.h" "// stub")
  endif()
endif()
if(NOT EXISTS "${NANOSVG_DIR}/nanosvgrast.h")
  file(DOWNLOAD
    https://raw.githubusercontent.com/memononen/nanosvg/master/src/nanosvgrast.h
    "${NANOSVG_DIR}/nanosvgrast.h"
    TIMEOUT 30
    STATUS NANOSVG_DL2
  )
  if(NOT NANOSVG_DL2 EQUAL 0)
    message(WARNING "nanosvgrast.h download failed — window icon disabled")
    file(WRITE "${NANOSVG_DIR}/nanosvgrast.h" "// stub")
  endif()
endif()

add_subdirectory(src)

if(PASSVAULT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
