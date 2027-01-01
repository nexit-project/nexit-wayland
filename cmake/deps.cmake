# Builds the submodules in third_party/ into NEXIT_DEPS_PREFIX. Most of them use
# Meson, so CMake calls it with the same LLVM tools.
include(ExternalProject)

find_program(MESON meson REQUIRED)
execute_process(COMMAND ${MESON} --version OUTPUT_VARIABLE meson_version
  OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
if(meson_version VERSION_LESS 1.4)
  message(FATAL_ERROR "libxkbcommon needs Meson 1.4 or newer; ${MESON} is ${meson_version}. "
    "Newer ones: pipx install meson, then -DMESON=$HOME/.local/bin/meson")
endif()
find_program(NINJA NAMES ninja ninja-build samu REQUIRED)
find_program(PKG_CONFIG NAMES pkgconf pkg-config REQUIRED)
find_program(BISON NAMES bison byacc REQUIRED) # libxkbcommon

set(deps "${NEXIT_DEPS_PREFIX}")
if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
  set(share /usr/local/share)
else()
  set(share /usr/share)
endif()

# FreeBSD keeps .pc files in libdata. Ours come before those of the system.
set(pc "${deps}/lib/pkgconfig:${deps}/share/pkgconfig:${deps}/libdata/pkgconfig")
if(DEFINED ENV{PKG_CONFIG_PATH})
  string(APPEND pc ":$ENV{PKG_CONFIG_PATH}")
endif()

set(dep_env ${CMAKE_COMMAND} -E env
  "PKG_CONFIG_PATH=${pc}" "PATH=${deps}/bin:$ENV{PATH}"
  "CC=${CMAKE_C_COMPILER}" "CXX=${CMAKE_CXX_COMPILER}" "CC_LD=lld" "CXX_LD=lld"
  "AR=${CMAKE_AR}" "NM=${CMAKE_NM}" "STRIP=${CMAKE_STRIP}")

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(dep_type debug)
else()
  set(dep_type debugoptimized)
endif()

function(check_submodule name)
  file(GLOB files "${PROJECT_SOURCE_DIR}/third_party/${name}/*")
  if(NOT files)
    message(FATAL_ERROR "third_party/${name} is empty. Run: git submodule update --init --depth 1")
  endif()
endfunction()

# meson_dep(<name> [DEPENDS <deps>] [OPTIONS <-Dx=y>] [LIBS <file names in lib/>])
function(meson_dep name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "DEPENDS;OPTIONS;LIBS")
  check_submodule(${name})
  list(TRANSFORM arg_LIBS PREPEND "${deps}/lib/")
  ExternalProject_Add(${name}
    SOURCE_DIR "${PROJECT_SOURCE_DIR}/third_party/${name}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CONFIGURE_COMMAND ${dep_env} ${MESON} setup --reconfigure
      --prefix=${deps} --libdir=lib --buildtype=${dep_type} --wrap-mode=nodownload
      -Dwerror=false ${arg_OPTIONS} <BINARY_DIR> <SOURCE_DIR>
    BUILD_COMMAND ${dep_env} ${NINJA} -C <BINARY_DIR>
    INSTALL_COMMAND ${dep_env} ${MESON} install -C <BINARY_DIR> --no-rebuild
    BUILD_BYPRODUCTS ${arg_LIBS}
    DEPENDS ${arg_DEPENDS}
    USES_TERMINAL_BUILD ON
  )
endfunction()

# Linux has epoll; on FreeBSD this library gives it, on top of kqueue.
set(epoll)
if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
  set(epoll epoll-shim)
  check_submodule(epoll-shim)
  ExternalProject_Add(epoll-shim
    SOURCE_DIR "${PROJECT_SOURCE_DIR}/third_party/epoll-shim"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CMAKE_ARGS
      -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE} -DLLVM_ROOT=${LLVM_ROOT}
      -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
      -DCMAKE_INSTALL_PREFIX=${deps} -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_TESTING=OFF
  )
endif()

meson_dep(wayland DEPENDS ${epoll} LIBS libwayland-server.so
  OPTIONS -Dtests=false -Ddocumentation=false -Ddtd_validation=false -Dicon_directory=${share}/icons)
meson_dep(wayland-protocols DEPENDS wayland OPTIONS -Dtests=false)
meson_dep(libdrm OPTIONS -Dtests=false -Dman-pages=disabled -Dcairo-tests=disabled -Dvalgrind=disabled)
meson_dep(pixman LIBS libpixman-1.so OPTIONS -Dtests=disabled -Ddemos=disabled -Dgtk=disabled -Dlibpng=disabled -Dopenmp=disabled)
meson_dep(libxkbcommon LIBS libxkbcommon.so
  OPTIONS -Denable-tools=false -Denable-x11=false -Denable-docs=false -Denable-wayland=false
    -Denable-xkbregistry=false -Denable-bash-completion=false
    -Dxkb-config-root=${share}/X11/xkb -Dx-locale-root=${share}/X11/locale)
# Only libseat; the seatd service comes from the system.
meson_dep(seatd OPTIONS -Dserver=disabled -Dexamples=disabled -Dman-pages=disabled)
meson_dep(libinput DEPENDS ${epoll}
  OPTIONS -Dtests=false -Ddebug-gui=false -Dlibwacom=false -Dmtdev=false -Dlua-plugins=disabled
    -Dudev-dir=${deps}/lib/udev -Dzshcompletiondir=no)
meson_dep(libdisplay-info)
meson_dep(libliftoff DEPENDS libdrm)

set(renderers gles2)
if(NEXIT_VULKAN)
  string(APPEND renderers ",vulkan")
endif()
if(NEXIT_XWAYLAND)
  set(xwayland enabled)
else()
  set(xwayland disabled)
endif()
meson_dep(wlroots LIBS libwlroots-0.20.so
  DEPENDS wayland wayland-protocols libdrm pixman libxkbcommon seatd libinput libdisplay-info libliftoff
  OPTIONS -Dexamples=false -Dbackends=drm,libinput -Drenderers=${renderers} -Dallocators=gbm
    -Dsession=enabled -Dlibliftoff=enabled -Dcolor-management=disabled -Dxcb-errors=disabled
    -Dxwayland=${xwayland} -Dicon_directory=${share}/icons)

# What the compositor links with.
add_library(nexit-deps INTERFACE)
add_dependencies(nexit-deps wlroots)
target_compile_definitions(nexit-deps INTERFACE WLR_USE_UNSTABLE)
target_include_directories(nexit-deps SYSTEM INTERFACE
  "${CMAKE_BINARY_DIR}/protocols" "${deps}/include/wlroots-0.20" "${deps}/include/pixman-1" "${deps}/include/libdrm" "${deps}/include")
target_link_libraries(nexit-deps INTERFACE
  "${deps}/lib/libwlroots-0.20.so" "${deps}/lib/libwayland-server.so" "${deps}/lib/libxkbcommon.so"
  "${deps}/lib/libpixman-1.so")
# DT_RPATH, unlike RUNPATH, also holds for the libraries that wlroots loads.
target_link_options(nexit-deps INTERFACE "LINKER:--disable-new-dtags")

set(protocol_xml_dir "${deps}/share/wayland-protocols")
set(protocol_scanner "${deps}/bin/wayland-scanner")
set(protocol_depends wayland wayland-protocols)
