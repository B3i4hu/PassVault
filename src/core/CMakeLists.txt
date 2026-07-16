# Core: crypto primitives + vault

add_library(passvault_core STATIC
  crypto.cpp
  vault.cpp
)
target_include_directories(passvault_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(passvault_core PUBLIC
  OpenSSL::Crypto
  unofficial::argon2::libargon2
  nlohmann_json::nlohmann_json
)
