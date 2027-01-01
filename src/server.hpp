#pragma once

#include <expected>
#include <memory>
#include <string>
#include <vector>

#include "input.hpp"
#include "wayland.hpp"

namespace nexit {

class Server;

inline void destroy_rect(wlr_scene_rect *rect) { wlr_scene_node_destroy(&rect->node); }
inline void destroy_scene(wlr_scene *scene) { wlr_scene_node_destroy(&scene->tree.node); }

// One screen.
class Output {
public:
	Output(Server &server, wlr_output *output);
	wlr_output *handle() const { return output_; }

private:
	void on_frame(void *);
	void on_request_state(void *data);
	void on_destroy(void *);
	void fit_background();

	Server &server_;
	wlr_output *output_;
	wlr_scene_output *scene_output_;
	Owned<wlr_scene_rect, destroy_rect> background_;
	Listener frame_, request_state_, destroy_;
};

// One window of a program.
class Window {
public:
	Window(Server &server, wlr_xdg_toplevel *toplevel);
	// Gives it the size and place for what the program asked for.
	void arrange();

private:
	friend class Server;

	void on_commit(void *);
	void on_map(void *);
	void on_unmap(void *);
	void on_request_fullscreen(void *);
	void on_destroy(void *);

	Server &server_;
	wlr_xdg_toplevel *toplevel_;
	wlr_scene_tree *tree_; // the surface owns it
	Listener commit_, map_, unmap_, request_fullscreen_, destroy_;
};

class Server {
public:
	// Opens the screens. The error says what is missing.
	static std::expected<std::unique_ptr<Server>, std::string> create();
	~Server();

	// Runs until SIGINT or SIGTERM.
	std::expected<void, std::string> run();

private:
	friend class Output;
	friend class Window;
	friend class Input;

	Server() = default;
	// The surface at a point of the layout, and the point in it.
	wlr_surface *surface_at(double x, double y, double *surface_x, double *surface_y);
	void focus_at(double x, double y);
	void focus(Window *window);
	// The window that was opened last; none when there is none.
	void focus_last();
	void on_new_output(void *data);
	void on_new_toplevel(void *data);

	// Released from the last to the first.
	Owned<wl_display, wl_display_destroy> display_;
	Owned<wl_event_source, wl_event_source_remove> sigint_, sigterm_;
	Owned<wlr_renderer, wlr_renderer_destroy> renderer_;
	Owned<wlr_allocator, wlr_allocator_destroy> allocator_;
	Owned<wlr_scene, destroy_scene> scene_;
	wlr_output_layout *layout_ = nullptr;             // the display owns it
	wlr_scene_output_layout *scene_layout_ = nullptr; // the scene owns it
	std::vector<std::unique_ptr<Output>> outputs_;
	Owned<wlr_backend, wlr_backend_destroy> backend_; // its end destroys the outputs
	std::vector<std::unique_ptr<Window>> windows_;
	Window *focused_ = nullptr;
	std::unique_ptr<Input> input_;
	Listener new_output_, new_toplevel_;
};

} // namespace nexit
