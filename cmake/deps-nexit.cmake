# The libraries when cross-compiling for nexit (the preset nexit).
#
# Only wayland, wlroots and libliftoff come from third_party/. The others are
# those of the sysroot, the same releases as in third_party/: Qt uses them too.
# libwayland is that release as well, with patches/wayland; it has the same file
# names as the package, which it replaces in the image, so there is one copy.
include(ExternalProject)

find_program(MESON meson REQUIRED)
find_program(NINJA NAMES ninja ninja-build samu REQUIRED)
find_program(PKG_CONFIG NAMES pkgconf pkg-config REQUIRED)

# wlroots makes a table of monitor makers from this file while it is built.
find_file(NEXIT_PNP_IDS pnp.ids PATHS /usr/share/hwdata /usr/share/misc
  NO_CMAKE_FIND_ROOT_PATH NO_DEFAULT_PATH DOC "pnp.ids, from the package hwdata")
if(NOT NEXIT_PNP_IDS)
  message(FATAL_ERROR "pnp.ids is missing. Run: sudo apt install hwdata, or pass -DNEXIT_PNP_IDS=<file>")
endif()

foreach(name wayland wlroots libliftoff)
  file(GLOB files "${PROJECT_SOURCE_DIR}/third_party/${name}/*")
  if(NOT files)
    message(FATAL_ERROR "third_party/${name} is empty. Run: git submodule update --init --depth 1")
  endif()
endforeach()

set(tools "${CMAKE_BINARY_DIR}/tools")   # runs on this computer
set(stage "${CMAKE_BINARY_DIR}/nexit")   # the result, as it is to be put in /
set(local "${NEXIT_SYSROOT}/usr/local")

get_filename_component(hwdata_dir "${NEXIT_PNP_IDS}" DIRECTORY)
file(WRITE "${CMAKE_BINARY_DIR}/tools-pc/hwdata.pc"
  "pkgdatadir=${hwdata_dir}\nName: hwdata\nDescription: pnp.ids\nVersion: 1\n")

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(dep_type debug)
else()
  set(dep_type debugoptimized)
endif()

set(target_args "'--target=${CMAKE_C_COMPILER_TARGET}', '--sysroot=${NEXIT_SYSROOT}'")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/nexit.meson" @ONLY CONTENT "\
[binaries]
c = ['@CMAKE_C_COMPILER@', @target_args@]
cpp = ['@CMAKE_CXX_COMPILER@', @target_args@]
c_ld = 'lld'
cpp_ld = 'lld'
ar = '@CMAKE_AR@'
nm = '@CMAKE_NM@'
strip = '@CMAKE_STRIP@'
pkg-config = '@PKG_CONFIG@'

[built-in options]
c_link_args = ['-L@local@/lib', '-Wl,-rpath-link,@local@/lib']

[properties]
sys_root = '@NEXIT_SYSROOT@'
pkg_config_libdir = ['@local@/libdata/pkgconfig', '@local@/share/pkgconfig', '@NEXIT_SYSROOT@/usr/libdata/pkgconfig']

[host_machine]
system = 'freebsd'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
")

# wayland-scanner for this computer: that of the distribution may be too old.
ExternalProject_Add(wayland-scanner
  SOURCE_DIR "${PROJECT_SOURCE_DIR}/third_party/wayland"
  DOWNLOAD_COMMAND ""
  UPDATE_COMMAND ""
  CONFIGURE_COMMAND ${MESON} setup --reconfigure --prefix=${tools} --libdir=lib --buildtype=release
    -Dlibraries=false -Dtests=false -Ddocumentation=false -Ddtd_validation=false <BINARY_DIR> <SOURCE_DIR>
  BUILD_COMMAND ${NINJA} -C <BINARY_DIR>
  INSTALL_COMMAND ${MESON} install -C <BINARY_DIR> --no-rebuild
)

# The submodule is never changed: the patches are for a copy.
find_program(PATCH patch REQUIRED)
file(GLOB wayland_patches CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/patches/wayland/*.patch")
list(SORT wayland_patches)
set(wayland_src "${CMAKE_BINARY_DIR}/wayland-src")
set(apply_patches)
foreach(file ${wayland_patches})
  list(APPEND apply_patches COMMAND ${PATCH} -d ${wayland_src} -p1 --fuzz=0 -i ${file})
endforeach()
ExternalProject_Add(wayland
  SOURCE_DIR "${PROJECT_SOURCE_DIR}/third_party/wayland"
  DOWNLOAD_COMMAND ""
  UPDATE_COMMAND ""
  CONFIGURE_COMMAND ${CMAKE_COMMAND} -E rm -rf ${wayland_src}
  COMMAND ${CMAKE_COMMAND} -E copy_directory <SOURCE_DIR> ${wayland_src}
  ${apply_patches}
  COMMAND ${CMAKE_COMMAND} -E env "PKG_CONFIG_PATH_FOR_BUILD=${tools}/lib/pkgconfig:${tools}/share/pkgconfig"
    ${MESON} setup --reconfigure --cross-file ${CMAKE_BINARY_DIR}/nexit.meson
      --prefix=/usr/local --libdir=lib --buildtype=${dep_type} --wrap-mode=nodownload
      -Dscanner=false -Dtests=false -Ddocumentation=false -Ddtd_validation=false <BINARY_DIR> ${wayland_src}
  BUILD_COMMAND ${NINJA} -C <BINARY_DIR>
  INSTALL_COMMAND ${MESON} install -C <BINARY_DIR> --no-rebuild --destdir ${stage}
  DEPENDS wayland-scanner
)
ExternalProject_Add_StepDependencies(wayland configure ${wayland_patches})

# libliftoff goes into libwlroots as a Meson subproject, which has to be inside
# the sources, so those of wlroots are copied.
set(wlroots_src "${CMAKE_BINARY_DIR}/wlroots-src")
ExternalProject_Add(wlroots
  SOURCE_DIR "${PROJECT_SOURCE_DIR}/third_party/wlroots"
  DOWNLOAD_COMMAND ""
  UPDATE_COMMAND ""
  CONFIGURE_COMMAND ${CMAKE_COMMAND} -E rm -rf ${wlroots_src}
  COMMAND ${CMAKE_COMMAND} -E copy_directory <SOURCE_DIR> ${wlroots_src}
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/third_party/libliftoff ${wlroots_src}/subprojects/libliftoff
  COMMAND ${CMAKE_COMMAND} -E env
    "PKG_CONFIG_PATH_FOR_BUILD=${tools}/lib/pkgconfig:${tools}/share/pkgconfig:${CMAKE_BINARY_DIR}/tools-pc"
    ${MESON} setup --reconfigure --cross-file ${CMAKE_BINARY_DIR}/nexit.meson
      --prefix=/usr/local --libdir=lib --buildtype=${dep_type} --wrap-mode=nodownload
      --force-fallback-for=libliftoff -Dlibliftoff:default_library=static -Dwerror=false
      -Dexamples=false -Dbackends=drm,libinput -Drenderers=gles2 -Dallocators=gbm
      -Dsession=enabled -Dlibliftoff=enabled -Dcolor-management=disabled -Dxcb-errors=disabled
      -Dxwayland=disabled -Dicon_directory=/usr/local/share/icons <BINARY_DIR> ${wlroots_src}
  BUILD_COMMAND ${NINJA} -C <BINARY_DIR>
  INSTALL_COMMAND ${MESON} install -C <BINARY_DIR> --no-rebuild --destdir ${stage} --skip-subprojects
  BUILD_BYPRODUCTS "${stage}/usr/local/lib/libwlroots-0.20.so"
  DEPENDS wayland-scanner
  USES_TERMINAL_BUILD ON
)

add_library(nexit-deps INTERFACE)
add_dependencies(nexit-deps wayland wlroots)
target_compile_definitions(nexit-deps INTERFACE WLR_USE_UNSTABLE)
target_include_directories(nexit-deps SYSTEM INTERFACE
  "${CMAKE_BINARY_DIR}/protocols" "${stage}/usr/local/include/wlroots-0.20"
  "${local}/include/pixman-1" "${local}/include/libdrm" "${local}/include")
target_link_libraries(nexit-deps INTERFACE
  "${stage}/usr/local/lib/libwlroots-0.20.so" "${local}/lib/libwayland-server.so" "${local}/lib/libxkbcommon.so"
  "${local}/lib/libpixman-1.so")
target_link_options(nexit-deps INTERFACE "LINKER:-rpath-link,${local}/lib")

# The headers of wlroots include those of the protocols, made with the scanner.
set(protocol_xml_dir "${local}/share/wayland-protocols")
set(protocol_scanner "${tools}/bin/wayland-scanner")
set(protocol_depends wayland-scanner)
