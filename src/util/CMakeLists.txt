# Util

add_library(passvault_util STATIC
  string_util.cpp
  icon_loader.cpp
)
target_include_directories(passvault_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(passvault_util PRIVATE ${NANOSVG_DIR})
