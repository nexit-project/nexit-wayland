// The screen without a graphics driver: the picture that the firmware set up
// (UEFI), which the kernel's console on FreeBSD lets a program draw in.
#pragma once

#include <expected>
#include <string>

#include "wlr.hpp"

namespace nexit {

// Whether to use it: there is such a console and no graphics driver (DRM).
bool console_wanted();

// A backend with that one screen; `loop` has to outlive it. Until it is
// destroyed the kernel does not draw on the screen or take its keys.
std::expected<wlr_backend *, std::string> console_create(wl_event_loop *loop);

} // namespace nexit
