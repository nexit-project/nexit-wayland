// The starting point of the nexit compositor: opens the screens, fills them with
// one color and listens on a Wayland socket. It has no windows or input yet.
#include "server.hpp"

int main() {
	wlr_log_init(WLR_INFO, nullptr);
	const auto result = nexit::Server::create().and_then([](auto server) { return server->run(); });
	if (!result) {
		wlr_log(WLR_ERROR, "%s", result.error().c_str());
		return 1;
	}
}
