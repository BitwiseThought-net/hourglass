cmake_minimum_required(VERSION 3.16)
project(hourglass VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(HOURGLASS_BUILD_TESTS "Build the test suite" ON)
option(HOURGLASS_COVERAGE "Instrument for gcov/llvm-cov line coverage (slow, Debug-like)" OFF)
set(HOURGLASS_WITH_SDL "AUTO" CACHE STRING "Window support through SDL2: AUTO, ON or OFF")
set_property(CACHE HOURGLASS_WITH_SDL PROPERTY STRINGS AUTO ON OFF)

# ---------------------------------------------------------------- SDL2 (optional)
set(HG_SDL_FOUND FALSE)
set(HG_SDL_LIBS "")
if(NOT HOURGLASS_WITH_SDL STREQUAL "OFF")
  find_package(SDL2 CONFIG QUIET)
  if(TARGET SDL2::SDL2)
    set(HG_SDL_FOUND TRUE)
    set(HG_SDL_LIBS SDL2::SDL2)
  elseif(SDL2_FOUND AND SDL2_LIBRARIES)
    set(HG_SDL_FOUND TRUE)
    set(HG_SDL_LIBS ${SDL2_LIBRARIES})
  else()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(SDL2PC QUIET IMPORTED_TARGET sdl2)
      if(SDL2PC_FOUND)
        set(HG_SDL_FOUND TRUE)
        set(HG_SDL_LIBS PkgConfig::SDL2PC)
      endif()
    endif()
  endif()
  if(NOT HG_SDL_FOUND AND HOURGLASS_WITH_SDL STREQUAL "ON")
    message(FATAL_ERROR "HOURGLASS_WITH_SDL=ON but SDL2 was not found (see README.md, section Building)")
  endif()
endif()
if(HG_SDL_FOUND)
  message(STATUS "hourglass: window support ON (SDL2)")
else()
  message(WARNING "hourglass: SDL2 not found, building WITHOUT a window (headless only). See README.md.")
endif()

# ------------------------------------------------------- GPU kernels as a string
set(HG_KERNELS_CL ${CMAKE_CURRENT_SOURCE_DIR}/src/gpu/kernels.cl)
set(HG_KERNELS_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/kernels_embedded.cpp)
add_custom_command(
  OUTPUT ${HG_KERNELS_CPP}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated
  COMMAND ${CMAKE_COMMAND} -DINPUT=${HG_KERNELS_CL} -DOUTPUT=${HG_KERNELS_CPP}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_kernels.cmake
  DEPENDS ${HG_KERNELS_CL} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_kernels.cmake
  COMMENT "Embedding GPU kernels")

# --------------------------------------------------------------------- library
add_library(hourglass_core STATIC
  src/core/common.cpp src/core/rng.cpp src/core/json.cpp src/core/config.cpp
  src/core/geometry.cpp src/core/physics.cpp src/core/timer.cpp src/core/world.cpp
  src/gpu/gpu_physics.cpp src/gpu/opencl_device.cpp src/gpu/gpu_select.cpp ${HG_KERNELS_CPP}
  src/render/framebuffer.cpp src/render/png.cpp src/render/font.cpp src/render/renderer.cpp
  src/app/app.cpp src/app/cli.cpp src/app/screensaver.cpp src/app/sdl_platform.cpp)
target_include_directories(hourglass_core PUBLIC src)
target_link_libraries(hourglass_core PUBLIC ${CMAKE_DL_LIBS})
if(HG_SDL_FOUND)
  target_compile_definitions(hourglass_core PUBLIC HOURGLASS_WITH_SDL=1)
  target_link_libraries(hourglass_core PUBLIC ${HG_SDL_LIBS})
endif()

if(MSVC)
  target_compile_options(hourglass_core PUBLIC /W4 /utf-8 /permissive- /wd4100)
  target_compile_definitions(hourglass_core PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  target_compile_options(hourglass_core PUBLIC -Wall -Wextra)
endif()

if(HOURGLASS_COVERAGE)
  if(MSVC)
    message(FATAL_ERROR "HOURGLASS_COVERAGE needs GCC or Clang")
  endif()
  target_compile_options(hourglass_core PUBLIC -O0 -g --coverage)
  target_link_options(hourglass_core PUBLIC --coverage)
endif()

# ------------------------------------------------------------------ executable
add_executable(hourglass src/app/main.cpp)
target_link_libraries(hourglass PRIVATE hourglass_core)
if(WIN32 AND HG_SDL_FOUND AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
  add_custom_command(TARGET hourglass POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:hourglass> $<TARGET_FILE_DIR:hourglass>
    COMMAND_EXPAND_LISTS)
endif()

# Windows screensaver: the same program built for the GUI subsystem (no console window) and named
# hourglass.scr.  Windows starts it as "hourglass.scr /s" (see README.md, Screensaver).
if(WIN32)
  add_executable(hourglass_screensaver WIN32 src/app/main.cpp)
  target_link_libraries(hourglass_screensaver PRIVATE hourglass_core)
  if(MSVC)
    target_link_options(hourglass_screensaver PRIVATE /ENTRY:mainCRTStartup)  # keep main(), no WinMain
  else()
    target_link_options(hourglass_screensaver PRIVATE -mwindows)
  endif()
  add_dependencies(hourglass_screensaver hourglass)  # build one after the other: both copy SDL2.dll
  set_target_properties(hourglass_screensaver PROPERTIES OUTPUT_NAME "hourglass" SUFFIX ".scr")
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.21 AND HG_SDL_FOUND)
    add_custom_command(TARGET hourglass_screensaver POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:hourglass_screensaver> $<TARGET_FILE_DIR:hourglass_screensaver>
      COMMAND_EXPAND_LISTS)
  endif()
  install(TARGETS hourglass_screensaver RUNTIME DESTINATION bin)
endif()

install(TARGETS hourglass RUNTIME DESTINATION bin)
install(FILES config.json DESTINATION share/hourglass)

# ----------------------------------------------------------------------- tests
if(HOURGLASS_BUILD_TESTS)
  enable_testing()
  file(GLOB HG_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp)
  add_executable(hourglass_tests ${HG_TEST_SOURCES})
  target_link_libraries(hourglass_tests PRIVATE hourglass_core)
  target_compile_definitions(hourglass_tests PRIVATE HG_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  # A stand-in OpenCL driver so the real loader and device code run in the tests.
  add_library(fake_opencl MODULE tests/fake/fake_opencl.cpp)
  add_library(fake_opencl_partial MODULE tests/fake/fake_opencl.cpp)
  target_compile_definitions(fake_opencl_partial PRIVATE FAKE_PARTIAL)
  foreach(t fake_opencl fake_opencl_partial)
    set_target_properties(${t} PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden)
  endforeach()
  add_dependencies(hourglass_tests fake_opencl fake_opencl_partial)
  target_compile_definitions(hourglass_tests PRIVATE
    HG_FAKE_CL_PATH="$<TARGET_FILE:fake_opencl>"
    HG_FAKE_CL_PARTIAL_PATH="$<TARGET_FILE:fake_opencl_partial>")
  add_test(NAME hourglass_tests COMMAND hourglass_tests)
endif()
