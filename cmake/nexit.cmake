# Cross-compiles for nexit on Linux with clang and lld, against the sysroot that
# nexit-qt makes (cmake --build --preset sysroot there).
#
# Settings, as CMake or environment variables: NEXIT_SYSROOT and LLVM_ROOT.
foreach(setting NEXIT_SYSROOT LLVM_ROOT)
  if(NOT ${setting} AND DEFINED ENV{${setting}})
    set(${setting} "$ENV{${setting}}")
  endif()
endforeach()
if(NOT NEXIT_SYSROOT)
  set(NEXIT_SYSROOT "$ENV{HOME}/nexit-qt-build/sysroot")
endif()
if(NOT LLVM_ROOT)
  set(LLVM_ROOT /usr/lib/llvm-21)
endif()
if(NOT EXISTS "${NEXIT_SYSROOT}/usr/local/include/wayland-server-core.h")
  message(FATAL_ERROR "There is no sysroot in '${NEXIT_SYSROOT}'; in nexit-qt run: cmake --build --preset sysroot")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES NEXIT_SYSROOT)

# nexit runs the FreeBSD ABI.
set(CMAKE_SYSTEM_NAME FreeBSD)
set(CMAKE_SYSTEM_VERSION 15.2)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_SYSROOT "${NEXIT_SYSROOT}")
set(CMAKE_C_COMPILER_TARGET x86_64-unknown-freebsd15.2)
set(CMAKE_CXX_COMPILER_TARGET x86_64-unknown-freebsd15.2)

include("${CMAKE_CURRENT_LIST_DIR}/llvm.cmake")

set(CMAKE_FIND_ROOT_PATH "${NEXIT_SYSROOT}" "${NEXIT_SYSROOT}/usr/local")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
