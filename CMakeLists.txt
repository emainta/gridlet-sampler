cmake_minimum_required(VERSION 3.16)
project(GridletSampler VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Build options
option(GRIDLET_BUILD_CLAP "Build CLAP plugin format" ON)
option(GRIDLET_BUILD_VST3 "Build VST3 plugin format" ON)
option(GRIDLET_BUILD_LV2  "Build LV2 plugin format (optional)" OFF)
option(GRIDLET_BUILD_TESTS "Build headless DSP unit tests" ON)
option(GRIDLET_AUTO_INSTALL_DEV "Copy VST3 and CLAP bundles to Common Files/develop after build" ON)

# Collect requested DPF plugin targets
set(GRIDLET_TARGETS "")
if(GRIDLET_BUILD_CLAP)
  list(APPEND GRIDLET_TARGETS clap)
endif()
if(GRIDLET_BUILD_VST3)
  list(APPEND GRIDLET_TARGETS vst3)
endif()
if(GRIDLET_BUILD_LV2)
  list(APPEND GRIDLET_TARGETS lv2)
endif()

if(NOT GRIDLET_TARGETS)
  message(FATAL_ERROR "At least one plugin target must be enabled (CLAP, VST3, or LV2).")
endif()

# Enable Position Independent Code for shared plugin libraries
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Add DISTRHO Plugin Framework (ISC license)
add_subdirectory(third_party/DPF)

# ImGui sources (MIT license)
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
set(IMGUI_SOURCES
  "${IMGUI_DIR}/imgui.cpp"
  "${IMGUI_DIR}/imgui_draw.cpp"
  "${IMGUI_DIR}/imgui_tables.cpp"
  "${IMGUI_DIR}/imgui_widgets.cpp"
  "${IMGUI_DIR}/backends/imgui_impl_opengl2.cpp"
)

dpf_add_plugin(GridletSampler
  TARGETS ${GRIDLET_TARGETS}
  UI_TYPE opengl
  USE_FILE_BROWSER
  NO_SHARED_RESOURCES
  FILES_COMMON
    src/dsp/SampleLoader.cpp
  FILES_DSP
    src/plugin/GridletPlugin.cpp
  FILES_UI
    src/ui/GridletUI.cpp
    ${IMGUI_SOURCES}
)

target_include_directories(GridletSampler PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/dsp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/ui"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dr_libs"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb"
)

target_include_directories(GridletSampler-ui PUBLIC
  "${IMGUI_DIR}"
  "${IMGUI_DIR}/backends"
)

if(WIN32)
  target_compile_definitions(GridletSampler PUBLIC
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
  )
  target_link_libraries(GridletSampler-ui PUBLIC opengl32 shell32)
elseif(APPLE)
  target_link_libraries(GridletSampler-ui PUBLIC "-framework OpenGL")
else()
  find_package(OpenGL REQUIRED)
  target_link_libraries(GridletSampler-ui PUBLIC OpenGL::GL)
endif()

# Compiler warnings (non-blocking)
if(MSVC)
  target_compile_options(GridletSampler-dsp PRIVATE /W3 /permissive- /utf-8)
  target_compile_options(GridletSampler-ui PRIVATE /W3 /permissive- /utf-8)
else()
  target_compile_options(GridletSampler-dsp PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_compile_options(GridletSampler-ui PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Post-build copy into Common Files/develop (or user-writable fallback) for fast DAW testing
if(GRIDLET_AUTO_INSTALL_DEV)
  if(TARGET GridletSampler-vst3)
    add_custom_command(TARGET GridletSampler-vst3 POST_BUILD
      COMMAND "${CMAKE_COMMAND}"
        -DFORMAT=vst3
        "-DSOURCE_PATH=${CMAKE_BINARY_DIR}/bin/GridletSampler.vst3"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/install_dev.cmake"
      COMMENT "Installing VST3 bundle to develop folder"
    )
  endif()
  if(TARGET GridletSampler-clap)
    add_custom_command(TARGET GridletSampler-clap POST_BUILD
      COMMAND "${CMAKE_COMMAND}"
        -DFORMAT=clap
        "-DSOURCE_PATH=${CMAKE_BINARY_DIR}/bin/GridletSampler.clap"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/install_dev.cmake"
      COMMENT "Installing CLAP plugin to develop folder"
    )
  endif()
endif()

# Headless DSP unit tests
if(GRIDLET_BUILD_TESTS)
  enable_testing()
  add_executable(gridlet_tests
    tests/dsp_tests.cpp
    src/dsp/SampleLoader.cpp
  )
  target_include_directories(gridlet_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/dsp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dr_libs"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb"
  )
  if(WIN32)
    target_compile_definitions(gridlet_tests PRIVATE
      NOMINMAX
      WIN32_LEAN_AND_MEAN
      _CRT_SECURE_NO_WARNINGS
    )
    target_compile_options(gridlet_tests PRIVATE /W3 /utf-8)
  else()
    target_compile_options(gridlet_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME gridlet_dsp_tests COMMAND gridlet_tests)
endif()
