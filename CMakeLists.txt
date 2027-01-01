cmake_minimum_required(VERSION 3.25)
project(nexit-wayland VERSION 0.0.1 LANGUAGES C CXX)

if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  message(FATAL_ERROR "nexit-wayland builds with LLVM. Run: cmake --preset debug")
endif()
# Older ones have no std::expected with libstdc++.
if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19)
  message(FATAL_ERROR "C++23 needs LLVM 19 or newer, this is ${CMAKE_CXX_COMPILER_VERSION}. "
    "To choose another: cmake --preset debug -DLLVM_ROOT=/usr/lib/llvm-21")
endif()

option(NEXIT_XWAYLAND "Support X11 programs through Xwayland" OFF)
option(NEXIT_VULKAN "Also build the Vulkan renderer of wlroots" OFF)
set(NEXIT_DEPS_PREFIX "${CMAKE_BINARY_DIR}/deps" CACHE PATH "Where the libraries from third_party/ are installed")

if(CMAKE_CROSSCOMPILING)
  include(cmake/deps-nexit.cmake)
else()
  include(cmake/deps.cmake)
endif()

# wlr_xdg_shell.h includes the header of the protocol, which wlroots does not install.
set(xdg_shell "${CMAKE_BINARY_DIR}/protocols/xdg-shell-protocol.h")
add_custom_command(OUTPUT "${xdg_shell}"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/protocols"
  COMMAND "${protocol_scanner}" server-header "${protocol_xml_dir}/stable/xdg-shell/xdg-shell.xml" "${xdg_shell}"
  DEPENDS ${protocol_depends} VERBATIM)

add_executable(nexit-compositor src/main.cpp src/server.cpp src/input.cpp src/console.cpp "${xdg_shell}")
target_compile_features(nexit-compositor PRIVATE cxx_std_23)
target_compile_options(nexit-compositor PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(nexit-compositor PRIVATE nexit-deps)
set_target_properties(nexit-compositor PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CROSSCOMPILING)
  set_target_properties(nexit-compositor PROPERTIES
    SKIP_BUILD_RPATH ON INSTALL_RPATH /usr/local/lib)
else()
  set_target_properties(nexit-compositor PROPERTIES
    BUILD_RPATH "${NEXIT_DEPS_PREFIX}/lib" INSTALL_RPATH "${NEXIT_DEPS_PREFIX}/lib")
endif()
install(TARGETS nexit-compositor)
# The services with which launchd starts it on nexit.
if(CMAKE_CROSSCOMPILING)
  install(PROGRAMS session/nexit-session DESTINATION libexec)
  install(FILES session/org.nexit.seatd.plist session/org.nextbsd.WindowServer.plist
    DESTINATION /System/Library/LaunchDaemons)
endif()
