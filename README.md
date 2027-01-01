<h1 align="center">nexit-wayland</h1>
<p align="center">The Wayland compositor for the nexit user interface.</p>

nexit is a FreeBSD-based operating system. This repository is its Wayland layer, on top of [nexit-core](https://github.com/nexit-project/nexit-core). It holds the compositor, `nexit-compositor`, built on [wlroots](https://gitlab.freedesktop.org/wlroots/wlroots), together with the Wayland libraries it needs.

**Status:** early. The compositor has the screens, mouse and keyboard, the clipboard and dragging, and shows the windows of programs: at the top left, or on the whole screen when they ask for it, as the desktop does.

## Place in nexit

| Layer | What it gives |
| --- | --- |
| [nexit-shell](https://github.com/nexit-project/nexit-shell) | The desktop, in C++ and Qt |
| **nexit-wayland** | The compositor and the Wayland libraries |
| [nexit-core](https://github.com/nexit-project/nexit-core) | The FreeBSD kernel, `launchd` and the system services |

Still needed in nexit-core: the graphics drivers (`drm-kmod`) built against its kernel. Until then the compositor draws on the picture that UEFI set up, through the kernel's console (`src/console.cpp`).

On nexit, `launchd` starts `seatd` and the compositor; see `session/`.

## Get the code

The libraries are git submodules, so clone them too:

```sh
git clone --recurse-submodules https://github.com/nexit-project/nexit-wayland.git
```

In an existing clone:

```sh
git submodule update --init --depth 1
```

## Build

The code is C++23. The build uses CMake 3.25 or newer and LLVM 19 or newer (`clang` and `lld`; nexit-core uses 21). CMake first builds the submodules with the same LLVM tools, then the compositor. It runs on FreeBSD and Linux, not on Windows; there, use WSL.

Install the tools and the libraries that come from the system:

```sh
# FreeBSD (clang and lld are in the base system)
pkg install cmake ninja meson pkgconf bison python3 git \
  libffi expat libudev-devd libevdev evdev-proto mesa-libs libglvnd hwdata \
  xkeyboard-config seatd

# Debian and Ubuntu
sudo apt install clang-21 lld-21 llvm-21 cmake ninja-build meson pkg-config bison python3 git \
  libffi-dev libexpat1-dev libudev-dev libevdev-dev libegl-dev libgles-dev libgbm-dev \
  hwdata xkb-data seatd
```

If the system has no LLVM 21 packages, add the repository from [apt.llvm.org](https://apt.llvm.org). On Debian and Ubuntu, add `-DLLVM_ROOT=/usr/lib/llvm-21` to the first command below.

Meson must be 1.4 or newer. Ubuntu 24.04 has an older one; there, run `pipx install meson` and also add `-DMESON=$HOME/.local/bin/meson`.

Then:

```sh
cmake --preset debug          # or: release
cmake --build --preset debug
```

The result is `build/debug/nexit-compositor`. The libraries go to `build/debug/deps`; nothing is installed in the system.

### For nexit

On Linux, the preset `nexit` cross-compiles the compositor for nexit, with the sysroot of [nexit-qt](https://github.com/nexit-project/nexit-qt):

```sh
sudo apt install hwdata libexpat1-dev meson
(cd ../nexit-qt && cmake --preset default && cmake --build --preset sysroot)
cmake --preset nexit
cmake --build --preset nexit
DESTDIR=~/nexit-wayland-build/nexit cmake --install ~/nexit-wayland-build
```

Here only wlroots and libliftoff come from `third_party/`. The other libraries are the same releases from FreeBSD's packages, so that the compositor and Qt share one copy.

### Options

Pass them to the first command, for example `cmake --preset debug -DNEXIT_XWAYLAND=ON`.

| Option | Default | Meaning |
| --- | --- | --- |
| `NEXIT_XWAYLAND` | `OFF` | Support X11 programs. Also needs Xwayland and the `xcb` libraries |
| `NEXIT_VULKAN` | `OFF` | Also build the Vulkan renderer. Also needs the Vulkan headers and loader, and `glslang` |
| `NEXIT_DEPS_PREFIX` | `build/<preset>/deps` | Where the libraries are installed. The compositor loads them from here |
| `LLVM_ROOT` | none | Use this LLVM, for example `/usr/lib/llvm-21` or `/usr/local/llvm21` |

## Run

Inside another Wayland session it opens in a window:

```sh
./build/debug/nexit-compositor
```

From a console it takes the whole screen. That needs a graphics driver (`drm-kmod` on FreeBSD), a running `seatd` and access to its socket. `Ctrl+C` stops it.

Without a screen, for a test:

```sh
WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=1 WLR_RENDERER=pixman ./build/debug/nexit-compositor
```

## Libraries

Every submodule in `third_party/` is pinned to a release.

| Library | Version | What it does |
| --- | --- | --- |
| wayland | 1.26.0 | The protocol library and `wayland-scanner` |
| wayland-protocols | 1.50 | Protocol extensions, such as `xdg-shell` |
| wlroots | 0.20.3 | The base of the compositor |
| libdrm | 2.4.134 | Screens and graphics memory |
| libinput | 1.33.1 | Mouse, keyboard, touchpad and touch screen |
| libxkbcommon | 1.13.3 | Keyboard layouts |
| pixman | 0.46.4 | Drawing on the CPU, and regions |
| seatd | 0.9.3 | `libseat`: access to devices without root |
| libdisplay-info | 0.4.0 | Reads what a monitor supports (EDID) |
| libliftoff | 0.5.0 | Hardware planes |
| epoll-shim | 0.0.20240608 | `epoll` on FreeBSD. Not built on Linux |

To move to a newer release, for example of libinput:

```sh
cd third_party/libinput
git fetch --depth 1 origin tag <version>
git checkout <version>
```

Then delete `build/`, build again and commit the submodule. A new minor version of wlroots changes its API and its name, so `wlroots-0.20` in `cmake/deps.cmake` changes with it.

## Where things are

| Path | What it holds |
| --- | --- |
| `src/` | The compositor, in C++23 |
| `session/` | The services of `launchd` on nexit, and the script that starts the compositor as `_windowserver` |
| `cmake/llvm.cmake` | The LLVM toolchain |
| `cmake/deps.cmake` | How each submodule is built |
| `cmake/nexit.cmake`, `cmake/deps-nexit.cmake` | The same when cross-compiling for nexit |
| `CMakePresets.json` | The `debug`, `release` and `nexit` builds |
| `third_party/` | The submodules |

## License

BSD 3-Clause, see [LICENSE](LICENSE). Each library in `third_party/` has its own license.
