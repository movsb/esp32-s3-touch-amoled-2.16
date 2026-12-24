#pragma once

namespace launcher {
	bool start(bool power_ok);
	void poll();
	bool wait_codex();
	bool codex_stopping();
	void cancel_codex();
	bool codex_active();
	void power_message(bool still_powered);
}
