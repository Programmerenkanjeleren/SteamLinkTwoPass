# SteamLinkTwoPass: SteamVR driver that turns on NVENC two-pass for Steam Link's HEVC stream
# (Windows PC with an NVIDIA GPU). The two-pass switch of RuBi (https://github.com/Minty245/RuBi) on its own.
#
#   cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release
#   cmake --build build
#
# Result: build/driver/steamlink_twopass (the folder install.ps1 copies and registers with SteamVR).
cmake_minimum_required(VERSION 3.20)
project(steamlink_twopass LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "SteamLinkTwoPass is a Windows SteamVR driver (it hooks Steam Link's NVENC encoder on the PC).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/VERSION TWOPASS_VERSION LIMIT_COUNT 1)
set(DRIVER_DIR ${CMAKE_BINARY_DIR}/driver/steamlink_twopass)

add_library(driver_steamlink_twopass SHARED src/twopass.cpp)
target_include_directories(driver_steamlink_twopass SYSTEM PRIVATE third_party/nvenc third_party/openvr)
target_compile_definitions(driver_steamlink_twopass PRIVATE TWOPASS_VERSION="${TWOPASS_VERSION}")
set_target_properties(driver_steamlink_twopass PROPERTIES
  PREFIX ""
  OUTPUT_NAME driver_steamlink_twopass
  RUNTIME_OUTPUT_DIRECTORY ${DRIVER_DIR}/bin/win64
  LIBRARY_OUTPUT_DIRECTORY ${DRIVER_DIR}/bin/win64)
if(MSVC)
  target_compile_options(driver_steamlink_twopass PRIVATE /W4)
else()
  target_compile_options(driver_steamlink_twopass PRIVATE -Wall -Wextra -Wno-unknown-pragmas
    -Wno-cast-function-type)   # hooks are stored as FARPROC, as the import table holds them
  # No runtime DLLs next to the driver: vrserver must be able to load it on its own.
  target_link_options(driver_steamlink_twopass PRIVATE -static -static-libgcc -static-libstdc++)
endif()
target_link_libraries(driver_steamlink_twopass PRIVATE uuid)

add_custom_command(TARGET driver_steamlink_twopass POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_CURRENT_SOURCE_DIR}/driver.vrdrivermanifest ${DRIVER_DIR}/driver.vrdrivermanifest)
