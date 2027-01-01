#include "server.hpp"

#include <array>
#include <csignal>
#include <ranges>

#include "console.hpp"

namespace nexit {

namespace {
constexpr std::array background_color{0.09f, 0.10f, 0.14f, 1.0f};

// The screen of the console, with the mouse and the keyboard from seatd.
std::expected<wlr_backend *, std::string> open_console(wl_event_loop *loop) {
	Owned<wlr_backend, wlr_backend_destroy> all(wlr_multi_backend_create(loop));
	if (!all) return std::unexpected("cannot create a backend");
	wlr_session *session = wlr_session_create(loop); // ends with the loop
	if (!session) return std::unexpected("cannot open the seat; does seatd run?");
	wlr_backend *input = wlr_libinput_backend_create(session);
	if (!input) return std::unexpected("cannot open the input devices");
	wlr_multi_backend_add(all.get(), input);
	const auto screen = console_create(loop);
	if (!screen) return screen;
	wlr_multi_backend_add(all.get(), *screen);
	return all.release();
}
}

Output::Output(Server &server, wlr_output *output)
	: server_(server), output_(output), scene_output_(wlr_scene_output_create(server.scene_.get(), output)),
	  background_(wlr_scene_rect_create(&server.scene_->tree, 0, 0, background_color.data())) {
	wlr_output_layout_output *place = wlr_output_layout_add_auto(server.layout_, output);
	wlr_scene_output_layout_add_output(server.scene_layout_, place, scene_output_);
	fit_background();

	frame_.connect<&Output::on_frame>(output->events.frame, this);
	request_state_.connect<&Output::on_request_state>(output->events.request_state, this);
	destroy_.connect<&Output::on_destroy>(output->events.destroy, this);
}

void Output::fit_background() {
	wlr_box box{};
	wlr_output_layout_get_box(server_.layout_, output_, &box);
	wlr_scene_node_set_position(&background_->node, box.x, box.y);
	wlr_scene_rect_set_size(background_.get(), box.width, box.height);
	for (const auto &window : server_.windows_) window->arrange();
}

void Output::on_frame(void *) {
	wlr_scene_output_commit(scene_output_, nullptr);
	timespec now{};
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_scene_output_send_frame_done(scene_output_, &now);
}

void Output::on_request_state(void *data) {
	const auto *event = static_cast<const wlr_output_event_request_state *>(data);
	wlr_output_commit_state(output_, event->state);
	fit_background();
}

void Output::on_destroy(void *) {
	// Destroys this object, so nothing may follow.
	std::erase_if(server_.outputs_, [this](const auto &output) { return output.get() == this; });
}

Window::Window(Server &server, wlr_xdg_toplevel *toplevel)
	: server_(server), toplevel_(toplevel),
	  tree_(wlr_scene_xdg_surface_create(&server.scene_->tree, toplevel->base)) {
	commit_.connect<&Window::on_commit>(toplevel->base->surface->events.commit, this);
	map_.connect<&Window::on_map>(toplevel->base->surface->events.map, this);
	unmap_.connect<&Window::on_unmap>(toplevel->base->surface->events.unmap, this);
	request_fullscreen_.connect<&Window::on_request_fullscreen>(toplevel->events.request_fullscreen, this);
	destroy_.connect<&Window::on_destroy>(toplevel->events.destroy, this);
}

void Window::on_commit(void *) {
	// The program waits for an answer to its first commit.
	if (toplevel_->base->initial_commit) arrange();
}

void Window::arrange() {
	if (!toplevel_->base->initialized) return;
	wlr_box box{};
	const bool full = toplevel_->requested.fullscreen && !server_.outputs_.empty();
	if (full) {
		wlr_output *output = toplevel_->requested.fullscreen_output;
		if (!output) output = server_.outputs_.front()->handle();
		wlr_output_layout_get_box(server_.layout_, output, &box);
	}
	wlr_scene_node_set_position(&tree_->node, box.x, box.y);
	wlr_xdg_toplevel_set_fullscreen(toplevel_, full);
	// 0 by 0 lets it choose its size.
	wlr_xdg_toplevel_set_size(toplevel_, box.width, box.height);
}

void Window::on_request_fullscreen(void *) { arrange(); }

void Window::on_map(void *) {
	wlr_log(WLR_INFO, "Window mapped: %s", toplevel_->title ? toplevel_->title : "(no title)");
	server_.focus(this);
	server_.input_->refresh();
}

void Window::on_unmap(void *) {
	if (server_.focused_ == this) server_.focus_last();
	server_.input_->refresh();
}

void Window::on_destroy(void *) {
	if (server_.focused_ == this) server_.focused_ = nullptr;
	// Destroys this object, so nothing may follow.
	std::erase_if(server_.windows_, [this](const auto &window) { return window.get() == this; });
}

wlr_surface *Server::surface_at(double x, double y, double *surface_x, double *surface_y) {
	wlr_scene_node *node = wlr_scene_node_at(&scene_->tree.node, x, y, surface_x, surface_y);
	if (!node || node->type != WLR_SCENE_NODE_BUFFER) return nullptr;
	const wlr_scene_surface *found = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
	return found ? found->surface : nullptr;
}

void Server::focus_at(double x, double y) {
	double ignored_x, ignored_y;
	wlr_surface *surface = surface_at(x, y, &ignored_x, &ignored_y);
	if (!surface) return;
	surface = wlr_surface_get_root_surface(surface);
	for (const auto &window : windows_)
		if (window->toplevel_->base->surface == surface && window.get() != focused_) return focus(window.get());
}

void Server::focus(Window *window) {
	if (focused_ && focused_ != window && focused_->toplevel_->base->initialized)
		wlr_xdg_toplevel_set_activated(focused_->toplevel_, false);
	focused_ = window;
	if (!window) return input_->focus(nullptr);
	wlr_scene_node_raise_to_top(&window->tree_->node);
	wlr_xdg_toplevel_set_activated(window->toplevel_, true);
	input_->focus(window->toplevel_->base->surface);
}

void Server::focus_last() {
	for (const auto &window : windows_ | std::views::reverse)
		if (window.get() != focused_ && window->toplevel_->base->surface->mapped) return focus(window.get());
	focus(nullptr);
}

std::expected<std::unique_ptr<Server>, std::string> Server::create() {
	std::unique_ptr<Server> server(new Server);
	server->display_.reset(wl_display_create());
	wl_display *display = server->display_.get();
	if (!display) return std::unexpected("cannot create a Wayland display");

	wl_event_loop *loop = wl_display_get_event_loop(display);
	const auto quit = [](int, void *data) {
		wl_display_terminate(static_cast<wl_display *>(data));
		return 0;
	};
	server->sigint_.reset(wl_event_loop_add_signal(loop, SIGINT, quit, display));
	server->sigterm_.reset(wl_event_loop_add_signal(loop, SIGTERM, quit, display));

	if (console_wanted()) {
		const auto backend = open_console(loop);
		if (!backend) return std::unexpected(backend.error());
		server->backend_.reset(*backend);
	} else {
		server->backend_.reset(wlr_backend_autocreate(loop, nullptr));
	}
	if (!server->backend_) return std::unexpected("cannot open the screen or the seat");
	server->renderer_.reset(wlr_renderer_autocreate(server->backend_.get()));
	if (!server->renderer_) return std::unexpected("cannot start a renderer");
	server->allocator_.reset(wlr_allocator_autocreate(server->backend_.get(), server->renderer_.get()));
	if (!server->allocator_) return std::unexpected("cannot start an allocator");

	wlr_renderer_init_wl_display(server->renderer_.get(), display);
	wlr_compositor_create(display, 6, server->renderer_.get());
	wlr_subcompositor_create(display);
	wlr_viewporter_create(display);

	server->layout_ = wlr_output_layout_create(display);
	server->scene_.reset(wlr_scene_create());
	server->scene_layout_ = wlr_scene_attach_output_layout(server->scene_.get(), server->layout_);
	server->new_output_.connect<&Server::on_new_output>(server->backend_->events.new_output, server.get());

	wlr_xdg_shell *shell = wlr_xdg_shell_create(display, 6);
	server->new_toplevel_.connect<&Server::on_new_toplevel>(shell->events.new_toplevel, server.get());
	wlr_screencopy_manager_v1_create(display); // screenshots, which the tests take
	server->input_ = std::make_unique<Input>(*server);
	return server;
}

Server::~Server() {
	if (display_) wl_display_destroy_clients(display_.get());
}

std::expected<void, std::string> Server::run() {
	const char *socket = wl_display_add_socket_auto(display_.get());
	if (!socket) return std::unexpected("cannot open a Wayland socket; is XDG_RUNTIME_DIR set?");
	if (!wlr_backend_start(backend_.get())) return std::unexpected("cannot start the backend");
	wlr_log(WLR_INFO, "Running on WAYLAND_DISPLAY=%s", socket);
	wl_display_run(display_.get());
	return {};
}

void Server::on_new_output(void *data) {
	auto *output = static_cast<wlr_output *>(data);
	if (!wlr_output_init_render(output, allocator_.get(), renderer_.get())) return;

	wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	if (wlr_output_mode *mode = wlr_output_preferred_mode(output)) wlr_output_state_set_mode(&state, mode);
	const bool on = wlr_output_commit_state(output, &state);
	wlr_output_state_finish(&state);
	if (!on) {
		wlr_log(WLR_ERROR, "Cannot turn on output %s", output->name);
		return;
	}
	outputs_.push_back(std::make_unique<Output>(*this, output));
}

void Server::on_new_toplevel(void *data) {
	windows_.push_back(std::make_unique<Window>(*this, static_cast<wlr_xdg_toplevel *>(data)));
}

} // namespace nexit
