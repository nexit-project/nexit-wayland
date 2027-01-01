#include "console.hpp"

#include <cstdlib>

#ifdef __FreeBSD__

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>
#include <utility>

#include <fcntl.h>
#include <sys/consio.h>
#include <sys/fbio.h>
#include <sys/kbio.h>
#include <sys/mman.h>
#include <unistd.h>

namespace nexit {

namespace {

constexpr const char *device = "/dev/ttyv0";
constexpr int frame_ms = 16;
constexpr uint32_t supported = WLR_OUTPUT_STATE_BACKEND_OPTIONAL | WLR_OUTPUT_STATE_BUFFER |
	WLR_OUTPUT_STATE_ENABLED | WLR_OUTPUT_STATE_MODE;
constexpr uint32_t format_xrgb = 0x34325258, format_argb = 0x34325241; // DRM_FORMAT_XRGB8888, ARGB8888

struct Console {
	wlr_backend backend{};
	wlr_output output{};
	wl_event_loop *loop = nullptr;
	wl_event_source *timer = nullptr;
	bool has_output = false, shown = false;

	int fd = -1;
	int old_mode = KD_TEXT, old_keys = K_XLATE;
	uint8_t *pixels = nullptr;
	size_t size = 0, stride = 0;
	int width = 0, height = 0;
	bool red_first = false; // red is the lowest byte, not blue

	~Console() {
		if (pixels) munmap(pixels, size);
		if (fd < 0) return;
		ioctl(fd, KDSKBMODE, old_keys);
		ioctl(fd, KDSETMODE, old_mode);
		close(fd);
	}
};

Console *of(wlr_backend *backend) { return wl_container_of(backend, static_cast<Console *>(nullptr), backend); }
Console *of(wlr_output *output) { return wl_container_of(output, static_cast<Console *>(nullptr), output); }

void copy(Console &c, const uint8_t *from, size_t from_stride, const pixman_box32_t &part) {
	const int x1 = std::max(part.x1, 0), x2 = std::min(part.x2, c.width);
	const int y1 = std::max(part.y1, 0), y2 = std::min(part.y2, c.height);
	if (x1 >= x2) return;
	for (int y = y1; y < y2; ++y) {
		const auto *in = reinterpret_cast<const uint32_t *>(from + y * from_stride) + x1;
		auto *out = reinterpret_cast<uint32_t *>(c.pixels + y * c.stride) + x1;
		if (!c.red_first) {
			std::memcpy(out, in, size_t(x2 - x1) * 4);
			continue;
		}
		for (int x = x1; x < x2; ++x, ++in, ++out)
			*out = (*in & 0x00ff00) | (*in >> 16 & 0xff) | (*in & 0xff) << 16;
	}
}

bool test(wlr_output *output, const wlr_output_state *state) {
	const Console &c = *of(output);
	if (state->committed & ~supported) return false;
	// The firmware chose the size; only a graphics driver can change it.
	if (state->committed & WLR_OUTPUT_STATE_MODE)
		return state->mode_type == WLR_OUTPUT_STATE_MODE_CUSTOM && state->custom_mode.width == c.width &&
			state->custom_mode.height == c.height;
	return true;
}

bool commit(wlr_output *output, const wlr_output_state *state) {
	Console &c = *of(output);
	if (!test(output, state)) return false;
	if (state->committed & WLR_OUTPUT_STATE_BUFFER) {
		void *data;
		uint32_t format;
		size_t stride;
		if (!wlr_buffer_begin_data_ptr_access(state->buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data, &format, &stride))
			return false;
		const bool known = (format == format_xrgb || format == format_argb) && state->buffer->width >= c.width &&
			state->buffer->height >= c.height;
		if (known) {
			const pixman_box32_t all{0, 0, c.width, c.height};
			int count = 1;
			const pixman_box32_t *parts = &all;
			// What changed since the last picture, which is still on the screen.
			if (c.shown && state->committed & WLR_OUTPUT_STATE_DAMAGE)
				parts = pixman_region32_rectangles(&state->damage, &count);
			for (int i = 0; i < count; ++i) copy(c, static_cast<const uint8_t *>(data), stride, parts[i]);
			c.shown = true;
		}
		wlr_buffer_end_data_ptr_access(state->buffer);
		if (!known) return false;
	}
	const bool on = state->committed & WLR_OUTPUT_STATE_ENABLED ? state->enabled : output->enabled;
	if (on) wl_event_source_timer_update(c.timer, frame_ms);
	return true;
}

void destroy_output(wlr_output *output) {
	Console &c = *of(output);
	wlr_output_finish(output);
	wl_event_source_remove(std::exchange(c.timer, nullptr));
	c.has_output = false;
}

const wlr_output_impl output_impl = [] {
	wlr_output_impl impl{}; // without set_cursor: wlroots draws the cursor itself
	impl.destroy = destroy_output, impl.test = test, impl.commit = commit;
	return impl;
}();

bool start(wlr_backend *backend) {
	wl_signal_emit_mutable(&backend->events.new_output, &of(backend)->output);
	return true;
}

void destroy(wlr_backend *backend) {
	const std::unique_ptr<Console> c(of(backend));
	wlr_backend_finish(backend);
	if (c->has_output) wlr_output_destroy(&c->output);
}

const wlr_backend_impl backend_impl = [] {
	wlr_backend_impl impl{};
	impl.start = start, impl.destroy = destroy;
	return impl;
}();

std::unexpected<std::string> failed(const char *what) {
	return std::unexpected(std::string(what) + " " + device + ": " + std::strerror(errno));
}

} // namespace

bool console_wanted() {
	return !std::getenv("WLR_BACKENDS") && !std::getenv("WAYLAND_DISPLAY") && access("/dev/dri/card0", F_OK) != 0 &&
		access(device, F_OK) == 0;
}

std::expected<wlr_backend *, std::string> console_create(wl_event_loop *loop) {
	auto c = std::make_unique<Console>();
	c->loop = loop;
	const int fd = open(device, O_RDWR | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
	if (fd < 0) return failed("cannot open");
	// Read before the fd is the Console's, which puts them back.
	ioctl(fd, KDGETMODE, &c->old_mode);
	ioctl(fd, KDGKBMODE, &c->old_keys);
	c->fd = fd;

	fbtype type{};
	u_int stride = 0;
	if (ioctl(fd, FBIOGTYPE, &type) != 0 || ioctl(fd, FBIO_GETLINEWIDTH, &stride) != 0)
		return failed("there is no picture behind");
	if (type.fb_depth != 24 && type.fb_depth != 32) return std::unexpected("the screen does not have 32 bits for a pixel");
	c->width = type.fb_width, c->height = type.fb_height, c->stride = stride;
	if (c->width <= 0 || c->height <= 0 || c->stride < size_t(c->width) * 4)
		return std::unexpected("the screen does not have 32 bits for a pixel");
	c->size = c->stride * c->height;
	fb_rgboffs offsets{};
	// Not every driver says; the firmware usually has blue first.
	if (ioctl(fd, FBIO_GETRGBOFFS, &offsets) == 0) c->red_first = offsets.red == 0;

	void *memory = mmap(nullptr, c->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (memory == MAP_FAILED) return failed("cannot map");
	c->pixels = static_cast<uint8_t *>(memory);

	// These two take the value itself, not a pointer.
	if (ioctl(fd, KDSETMODE, KD_GRAPHICS) != 0) return failed("cannot take");
	// Else the kernel would act on keys too, such as Ctrl+Alt+Del.
	if (ioctl(fd, KDSKBMODE, K_RAW) != 0) wlr_log(WLR_ERROR, "The kernel keeps reading the keyboard: %s", std::strerror(errno));

	wlr_backend_init(&c->backend, &backend_impl);
	c->backend.buffer_caps = WLR_BUFFER_CAP_DATA_PTR | WLR_BUFFER_CAP_SHM;
	wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_custom_mode(&state, c->width, c->height, 0);
	wlr_output_init(&c->output, &c->backend, &output_impl, loop, &state);
	wlr_output_state_finish(&state);
	wlr_output_set_name(&c->output, "CONSOLE-1");
	wlr_output_set_description(&c->output, "The screen as the firmware set it up");
	c->timer = wl_event_loop_add_timer(loop, [](void *data) {
		auto *output = static_cast<wlr_output *>(data);
		wlr_output_event_present event{};
		event.commit_seq = output->commit_seq;
		event.presented = true;
		wlr_output_send_present(output, &event);
		wlr_output_send_frame(output);
		return 0;
	}, &c->output);
	c->has_output = true;
	wlr_log(WLR_INFO, "Drawing on %s, %d by %d", device, c->width, c->height);
	return &c.release()->backend;
}

} // namespace nexit

#else

namespace nexit {
bool console_wanted() { return false; }
std::expected<wlr_backend *, std::string> console_create(wl_event_loop *) { return std::unexpected("only on nexit"); }
} // namespace nexit

#endif
