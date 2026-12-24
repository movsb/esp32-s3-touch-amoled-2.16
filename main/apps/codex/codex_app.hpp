#pragma once

namespace codex_app {
	bool start();
	void request_stop();
	// Deletes the task only after it has closed requests and released its own resources.
	bool reap();
}
