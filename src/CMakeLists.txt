# PassVault src

add_subdirectory(core)
add_subdirectory(storage)
add_subdirectory(util)

if(PASSVAULT_BUILD_GUI)
  add_subdirectory(ui)
endif()

add_executable(passvault main.cpp)
target_link_libraries(passvault PRIVATE
  passvault_core
  passvault_storage
  passvault_ui
  passvault_util
)
set_target_properties(passvault PROPERTIES
  WIN32_EXECUTABLE ON
  OUTPUT_NAME passvault
)
# ── Embedded icon: SVG → C++ string literal for runtime window icon ──
set(EMBEDDED_ICON_H "${CMAKE_CURRENT_BINARY_DIR}/embedded_icon_svg.h")
file(READ "${CMAKE_SOURCE_DIR}/assets/icon.svg" _svg_raw)
file(WRITE "${EMBEDDED_ICON_H}"
"#pragma once\n"
"namespace passvault::util {\n"
"static const char kEmbeddedIconSvg[] =\n"
"R\"__SVG__(${_svg_raw})__SVG__\";\n"
"}\n"
)
target_include_directories(passvault_util PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

# ── Embedded .exe icon (generated from SVG at build time) ──
if(EXISTS "${NANOSVG_DIR}/nanosvg.h" AND EXISTS "${NANOSVG_DIR}/nanosvgrast.h")
  # Standalone tool: SVG → ICO
  add_executable(gen_ico EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/src/util/gen_ico.cpp"
  )
  target_include_directories(gen_ico PRIVATE ${NANOSVG_DIR})
  set_target_properties(gen_ico PROPERTIES
    FOLDER "tools"
    OUTPUT_NAME gen_ico
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools"
  )

  # Generate icon.ico from the SVG
  set(ICON_ICO "${CMAKE_CURRENT_BINARY_DIR}/icon.ico")
  add_custom_command(
    OUTPUT  ${ICON_ICO}
    COMMAND gen_ico "${CMAKE_SOURCE_DIR}/assets/icon.svg" ${ICON_ICO}
    DEPENDS gen_ico "${CMAKE_SOURCE_DIR}/assets/icon.svg"
    COMMENT "Generating icon.ico from assets/icon.svg"
  )

  # Resource script referencing the generated ICO
  set(APP_RC "${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc")
  file(TO_NATIVE_PATH "${ICON_ICO}" ICON_ICO_NATIVE)
  file(WRITE ${APP_RC} "IDI_APP_ICON ICON \"${ICON_ICO_NATIVE}\"\n")

  # Wire the resource into the executable and ensure icon.ico is built first
  target_sources(passvault PRIVATE ${APP_RC})
  add_custom_target(ico_dep ALL DEPENDS ${ICON_ICO})
  add_dependencies(passvault ico_dep)
endif()
