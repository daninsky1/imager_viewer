cmake_minimum_required(VERSION 3.26)

project(inkbreaker_image_viewer VERSION 0.1.0 LANGUAGES C CXX)

option(IMAGE_VIEWER_BUILD_TESTS "Build image viewer tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(INKBREAKER_GUI_DIR "${CMAKE_CURRENT_LIST_DIR}/../inkbreaker-gui" CACHE PATH "Path to inkbreaker-gui")

include(FetchContent)
FetchContent_Declare(
  SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG release-3.2.18
)
FetchContent_MakeAvailable(SDL3)
if(TARGET SDL3::SDL3-static)
  set(IMAGE_VIEWER_SDL_TARGET SDL3::SDL3-static)
else()
  set(IMAGE_VIEWER_SDL_TARGET SDL3::SDL3)
endif()

set(ASMJIT_DIR "${INKBREAKER_GUI_DIR}/vendor/asmjit" CACHE PATH "Location of asmjit" FORCE)
set(BLEND2D_DIR "${INKBREAKER_GUI_DIR}/vendor/blend2d" CACHE PATH "Location of blend2d" FORCE)
set(BLEND2D_STATIC TRUE CACHE BOOL "Build Blend2D static" FORCE)
include("${BLEND2D_DIR}/CMakeLists.txt")

find_package(PkgConfig REQUIRED)
pkg_check_modules(IMLIB2 REQUIRED IMPORTED_TARGET imlib2)
pkg_check_modules(LIBEXIF REQUIRED IMPORTED_TARGET libexif)

add_library(image_viewer_inkbreaker_gui STATIC
  "${INKBREAKER_GUI_DIR}/src/widget.cpp"
  "${INKBREAKER_GUI_DIR}/src/window.cpp"
  "${INKBREAKER_GUI_DIR}/src/container.cpp"
  "${INKBREAKER_GUI_DIR}/src/center.cpp"
  "${INKBREAKER_GUI_DIR}/src/align.cpp"
  "${INKBREAKER_GUI_DIR}/src/padding.cpp"
  "${INKBREAKER_GUI_DIR}/src/constrained_box.cpp"
  "${INKBREAKER_GUI_DIR}/src/unconstrained_box.cpp"
  "${INKBREAKER_GUI_DIR}/src/text.cpp"
  "${INKBREAKER_GUI_DIR}/src/button.cpp"
  "${INKBREAKER_GUI_DIR}/src/grid.cpp"
  "${INKBREAKER_GUI_DIR}/src/overlay.cpp"
)
target_include_directories(image_viewer_inkbreaker_gui PUBLIC "${INKBREAKER_GUI_DIR}/src")
target_link_libraries(image_viewer_inkbreaker_gui PUBLIC ${IMAGE_VIEWER_SDL_TARGET} blend2d::blend2d)

add_library(image_viewer_lib STATIC
  src/app/ImageViewerApp.cpp
  src/image/ImageLoader.cpp
  src/metadata/ExifToolMwgXmpReader.cpp
  src/ui/ImageCanvas.cpp
  src/ui/Sidebar.cpp
  src/ui/Toolbar.cpp
)
target_include_directories(image_viewer_lib PUBLIC src)
target_link_libraries(image_viewer_lib PUBLIC image_viewer_inkbreaker_gui PkgConfig::IMLIB2 PkgConfig::LIBEXIF)
target_compile_definitions(image_viewer_lib PUBLIC
  IMAGE_VIEWER_RESOURCE_DIR="${CMAKE_BINARY_DIR}/resources"
)

add_executable(image_viewer src/main.cpp)
target_link_libraries(image_viewer PRIVATE image_viewer_lib)

add_custom_target(image_viewer_copy_resources ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${INKBREAKER_GUI_DIR}/resources"
          "${CMAKE_BINARY_DIR}/resources"
  COMMENT "Copying inkbreaker-gui resources"
)
add_dependencies(image_viewer image_viewer_copy_resources)

if(IMAGE_VIEWER_BUILD_TESTS)
  enable_testing()
  add_executable(image_viewer_tests
    tests/test_main.cpp
  )
  target_link_libraries(image_viewer_tests PRIVATE image_viewer_lib)
  add_test(NAME image_viewer_tests COMMAND image_viewer_tests)
endif()
