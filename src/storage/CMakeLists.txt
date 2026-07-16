# Storage layer

add_library(passvault_storage STATIC
  block_file.cpp
  index.cpp
)
target_include_directories(passvault_storage PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(passvault_storage PUBLIC
  passvault_core
)
