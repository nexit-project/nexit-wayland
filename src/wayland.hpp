// Owners for what wlroots and Wayland hand out.
#pragma once

#include <memory>

#include "wlr.hpp"

namespace nexit {

// A pointer that is released with a C function: Owned<wl_display, wl_display_destroy>
template <auto Release>
struct Releaser {
	void operator()(auto *object) const { Release(object); }
};
template <typename T, auto Release>
using Owned = std::unique_ptr<T, Releaser<Release>>;

// Calls a member function on a wl_signal, for as long as the listener lives:
//   frame_.connect<&Output::on_frame>(output->events.frame, this);
// The function may destroy the listener.
class Listener {
public:
	Listener() = default;
	Listener(const Listener &) = delete;
	Listener &operator=(const Listener &) = delete;
	~Listener() { disconnect(); }

	template <auto Method, typename T>
	void connect(wl_signal &signal, T *object) {
		disconnect();
		hook_.object = object;
		hook_.node.notify = [](wl_listener *node, void *data) {
			// node is the first member of Hook, so both have one address.
			(static_cast<T *>(reinterpret_cast<Hook *>(node)->object)->*Method)(data);
		};
		wl_signal_add(&signal, &hook_.node);
	}

	void disconnect() {
		if (hook_.object) wl_list_remove(&hook_.node.link);
		hook_.object = nullptr;
	}

private:
	struct Hook {
		wl_listener node{};
		void *object = nullptr;
	};
	Hook hook_;
};

} // namespace nexit
