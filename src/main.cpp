// The nexit compositor: has the screens, the mouse and the keyboard, and shows
// the windows of programs. One of them, on the whole screen, is the desktop.
#include "server.hpp"

int main() {
	wlr_log_init(WLR_INFO, nullptr);
	const auto result = nexit::Server::create().and_then([](auto server) { return server->run(); });
	if (!result) {
		wlr_log(WLR_ERROR, "%s", result.error().c_str());
		return 1;
	}
}
