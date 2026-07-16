# UI

find_package(glfw3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

add_library(passvault_ui STATIC
  app.cpp
  imgui_impl_dx11.cpp
  theme.cpp
  unlock_window.cpp
  main_window.cpp
  entry_editor.cpp
)
target_include_directories(passvault_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(passvault_ui PUBLIC
  passvault_core
  passvault_storage
  passvault_util
  glfw
  imgui::imgui
  d3d11
  dxgi
)
