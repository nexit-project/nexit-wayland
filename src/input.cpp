#include "input.hpp"

#include "server.hpp"

namespace nexit {

namespace {

uint32_t now_ms() {
	timespec now{};
	clock_gettime(CLOCK_MONOTONIC, &now);
	return uint32_t(now.tv_sec * 1000 + now.tv_nsec / 1000000);
}

} // namespace

Keyboard::Keyboard(Input &input, wlr_keyboard *keyboard) : input_(input), keyboard_(keyboard) {
	// The layout is that of XKB_DEFAULT_LAYOUT and the like, else US English.
	xkb_keymap *keymap = xkb_keymap_new_from_names(input.xkb_.get(), nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (keymap) wlr_keyboard_set_keymap(keyboard, keymap);
	else wlr_log(WLR_ERROR, "There is no keyboard layout with that name");
	xkb_keymap_unref(keymap);
	wlr_keyboard_set_repeat_info(keyboard, 25, 500);
	key_.connect<&Keyboard::on_key>(keyboard->events.key, this);
	modifiers_.connect<&Keyboard::on_modifiers>(keyboard->events.modifiers, this);
	destroy_.connect<&Keyboard::on_destroy>(keyboard->base.events.destroy, this);
}

void Keyboard::on_key(void *data) {
	const auto *event = static_cast<const wlr_keyboard_key_event *>(data);
	wlr_seat_set_keyboard(input_.seat_, keyboard_);
	wlr_seat_keyboard_notify_key(input_.seat_, event->time_msec, event->keycode, event->state);
}

void Keyboard::on_modifiers(void *) {
	wlr_seat_set_keyboard(input_.seat_, keyboard_);
	wlr_seat_keyboard_notify_modifiers(input_.seat_, &keyboard_->modifiers);
}

void Keyboard::on_destroy(void *) {
	Input &input = input_;
	// Destroys this object.
	std::erase_if(input.keyboards_, [this](const auto &keyboard) { return keyboard.get() == this; });
	input.update_capabilities();
}

Input::Input(Server &server)
	: server_(server), seat_(wlr_seat_create(server.display_.get(), "seat0")), cursor_(wlr_cursor_create()),
	  images_(wlr_xcursor_manager_create(nullptr, 24)), xkb_(xkb_context_new(XKB_CONTEXT_NO_FLAGS)),
	  drag_icons_(wlr_scene_tree_create(&server.scene_->tree)) {
	wl_display *display = server.display_.get();
	wlr_cursor_attach_output_layout(cursor_.get(), server.layout_);
	wlr_data_device_manager_create(display);
	wlr_cursor_shape_manager_v1 *shapes = wlr_cursor_shape_manager_v1_create(display, 1);

	new_input_.connect<&Input::on_new_input>(server.backend_->events.new_input, this);
	motion_.connect<&Input::on_motion>(cursor_->events.motion, this);
	motion_absolute_.connect<&Input::on_motion_absolute>(cursor_->events.motion_absolute, this);
	button_.connect<&Input::on_button>(cursor_->events.button, this);
	axis_.connect<&Input::on_axis>(cursor_->events.axis, this);
	frame_.connect<&Input::on_frame>(cursor_->events.frame, this);
	set_cursor_.connect<&Input::on_set_cursor>(seat_->events.request_set_cursor, this);
	set_shape_.connect<&Input::on_set_shape>(shapes->events.request_set_shape, this);
	set_selection_.connect<&Input::on_set_selection>(seat_->events.request_set_selection, this);
	request_drag_.connect<&Input::on_request_drag>(seat_->events.request_start_drag, this);
	start_drag_.connect<&Input::on_start_drag>(seat_->events.start_drag, this);
}

void Input::focus(wlr_surface *surface) {
	if (!surface) return wlr_seat_keyboard_notify_clear_focus(seat_);
	const wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat_);
	if (keyboard)
		wlr_seat_keyboard_notify_enter(seat_, surface, keyboard->keycodes, keyboard->num_keycodes, &keyboard->modifiers);
	else
		wlr_seat_keyboard_notify_enter(seat_, surface, nullptr, 0, nullptr);
}

void Input::refresh() { moved(now_ms()); }

void Input::on_new_input(void *data) {
	auto *device = static_cast<wlr_input_device *>(data);
	if (device->type == WLR_INPUT_DEVICE_KEYBOARD) {
		keyboards_.push_back(std::make_unique<Keyboard>(*this, wlr_keyboard_from_input_device(device)));
		wlr_seat_set_keyboard(seat_, wlr_keyboard_from_input_device(device));
	} else if (device->type == WLR_INPUT_DEVICE_POINTER) {
		wlr_cursor_attach_input_device(cursor_.get(), device);
		wlr_cursor_set_xcursor(cursor_.get(), images_.get(), "default");
	}
	wlr_log(WLR_INFO, "Input device: %s", device->name ? device->name : "(no name)");
	update_capabilities();
}

void Input::update_capabilities() {
	// The cursor is always there, so that a mouse can come and go.
	uint32_t capabilities = WL_SEAT_CAPABILITY_POINTER;
	if (!keyboards_.empty()) capabilities |= WL_SEAT_CAPABILITY_KEYBOARD;
	wlr_seat_set_capabilities(seat_, capabilities);
}

void Input::on_motion(void *data) {
	const auto *event = static_cast<const wlr_pointer_motion_event *>(data);
	wlr_cursor_move(cursor_.get(), &event->pointer->base, event->delta_x, event->delta_y);
	moved(event->time_msec);
}

void Input::on_motion_absolute(void *data) {
	const auto *event = static_cast<const wlr_pointer_motion_absolute_event *>(data);
	wlr_cursor_warp_absolute(cursor_.get(), &event->pointer->base, event->x, event->y);
	moved(event->time_msec);
}

void Input::moved(uint32_t time) {
	wlr_scene_node_set_position(&drag_icons_->node, int(cursor_->x), int(cursor_->y));
	// While a button is down, the surface it went down on gets the mouse.
	if (seat_->pointer_state.button_count > 0 && !seat_->drag && seat_->pointer_state.focused_surface) {
		const double x = seat_->pointer_state.sx + cursor_->x - last_x_, y = seat_->pointer_state.sy + cursor_->y - last_y_;
		last_x_ = cursor_->x, last_y_ = cursor_->y;
		return wlr_seat_pointer_notify_motion(seat_, time, x, y);
	}
	last_x_ = cursor_->x, last_y_ = cursor_->y;
	double x, y;
	wlr_surface *surface = server_.surface_at(cursor_->x, cursor_->y, &x, &y);
	if (!surface) {
		wlr_cursor_set_xcursor(cursor_.get(), images_.get(), "default");
		return wlr_seat_pointer_notify_clear_focus(seat_);
	}
	wlr_seat_pointer_notify_enter(seat_, surface, x, y);
	wlr_seat_pointer_notify_motion(seat_, time, x, y);
}

void Input::on_button(void *data) {
	const auto *event = static_cast<const wlr_pointer_button_event *>(data);
	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) server_.focus_at(cursor_->x, cursor_->y);
	wlr_seat_pointer_notify_button(seat_, event->time_msec, event->button, event->state);
	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) moved(event->time_msec);
}

void Input::on_axis(void *data) {
	const auto *event = static_cast<const wlr_pointer_axis_event *>(data);
	wlr_seat_pointer_notify_axis(seat_, event->time_msec, event->orientation, event->delta, event->delta_discrete,
		event->source, event->relative_direction);
}

void Input::on_frame(void *) { wlr_seat_pointer_notify_frame(seat_); }

void Input::on_set_cursor(void *data) {
	const auto *event = static_cast<const wlr_seat_pointer_request_set_cursor_event *>(data);
	if (event->seat_client == seat_->pointer_state.focused_client)
		wlr_cursor_set_surface(cursor_.get(), event->surface, event->hotspot_x, event->hotspot_y);
}

void Input::on_set_shape(void *data) {
	const auto *event = static_cast<const wlr_cursor_shape_manager_v1_request_set_shape_event *>(data);
	if (event->device_type == WLR_CURSOR_SHAPE_MANAGER_V1_DEVICE_TYPE_POINTER &&
		event->seat_client == seat_->pointer_state.focused_client)
		wlr_cursor_set_xcursor(cursor_.get(), images_.get(), wlr_cursor_shape_v1_name(event->shape));
}

void Input::on_set_selection(void *data) {
	const auto *event = static_cast<const wlr_seat_request_set_selection_event *>(data);
	wlr_seat_set_selection(seat_, event->source, event->serial);
}

void Input::on_request_drag(void *data) {
	const auto *event = static_cast<const wlr_seat_request_start_drag_event *>(data);
	if (wlr_seat_validate_pointer_grab_serial(seat_, event->origin, event->serial))
		wlr_seat_start_pointer_drag(seat_, event->drag, event->serial);
	else
		wlr_data_source_destroy(event->drag->source);
}

void Input::on_start_drag(void *data) {
	const auto *drag = static_cast<const wlr_drag *>(data);
	if (!drag->icon) return;
	wlr_scene_drag_icon_create(drag_icons_, drag->icon);
	wlr_scene_node_raise_to_top(&drag_icons_->node);
	moved(now_ms());
}

} // namespace nexit
