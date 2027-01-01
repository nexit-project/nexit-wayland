// Mouse and keyboard, and what programs exchange with them: the cursor's
// picture, the clipboard, dragging.
#pragma once

#include <memory>
#include <vector>

#include "wayland.hpp"

namespace nexit {

class Input;
class Server;

class Keyboard {
public:
	Keyboard(Input &input, wlr_keyboard *keyboard);

private:
	void on_key(void *data);
	void on_modifiers(void *);
	void on_destroy(void *);

	Input &input_;
	wlr_keyboard *keyboard_;
	Listener key_, modifiers_, destroy_;
};

class Input {
public:
	explicit Input(Server &server);

	// The keys go to this surface from now on; to none with nullptr.
	void focus(wlr_surface *surface);
	// What is below the mouse may be another surface now.
	void refresh();

private:
	friend class Keyboard;

	void on_new_input(void *data);
	void on_motion(void *data);
	void on_motion_absolute(void *data);
	void on_button(void *data);
	void on_axis(void *data);
	void on_frame(void *);
	void on_set_cursor(void *data);
	void on_set_shape(void *data);
	void on_set_selection(void *data);
	void on_request_drag(void *data);
	void on_start_drag(void *data);
	void moved(uint32_t time);
	void update_capabilities();

	Server &server_;
	wlr_seat *seat_; // the display owns it
	Owned<wlr_cursor, wlr_cursor_destroy> cursor_;
	Owned<wlr_xcursor_manager, wlr_xcursor_manager_destroy> images_;
	Owned<xkb_context, xkb_context_unref> xkb_;
	std::vector<std::unique_ptr<Keyboard>> keyboards_;
	wlr_scene_tree *drag_icons_; // the scene owns it
	double last_x_ = 0, last_y_ = 0;
	Listener new_input_, motion_, motion_absolute_, button_, axis_, frame_;
	Listener set_cursor_, set_shape_, set_selection_, request_drag_, start_drag_;
};

} // namespace nexit
