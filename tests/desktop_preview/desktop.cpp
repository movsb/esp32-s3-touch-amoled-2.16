#include "launcher.hpp"
#include "safe_area.hpp"
#include "safe_area_check.hpp"
#include "audio.hpp"
#include "codex_app.hpp"
#include "power.hpp"
#include "ui.hpp"
#include "scanner.hpp"
#include "driver/gpio.h"
#include "lvgl.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

static int64_t timestamp = 1000000;
int64_t esp_timer_get_time() { return timestamp; }
namespace audio {
	bool active = false;
	bool fft = false;
	int reads = 0;
	int starts = 0;
	int stops = 0;
	bool start() { ++starts; return true; }
	void stop() { ++stops; active = fft = false; }
	void set_active(bool value) { active = value; }
	void set_spectrum_enabled(bool value) { fft = value; }
	meter::Frame latest() { ++reads; return {}; }
	spectrum::Frame latest_spectrum() { return {}; }
}
namespace codex_app {
	bool alive = false;
	bool pending = false;
	bool can_reap = true;
	int starts = 0;
	int stops = 0;
	bool start() { if (!alive) ++starts; alive = true; return true; }
	void request_stop() { pending = true; launcher::cancel_codex(); }
	bool reap() { if (!can_reap) return false; if (pending && alive) ++stops; pending = alive = false; return true; }
}
namespace wifi_scanner {
	bool active = false;
	bool pending = false;
	Result result;
	bool start() { assert(!codex_app::alive); active = true; return true; }
	void stop() { active = false; }
	bool poll(Result &out, const AccessPoint *) {
		if (!pending) return false;
		pending = false;
		out = result;
		return true;
	}
}
namespace power {
	Battery battery() { return {75, true, false}; }
}
alignas(64) static std::array<uint8_t, 480 * 480 * 4> pixels{};
alignas(64) static std::array<uint8_t, 480 * 480 * 4> draw_buffer{};
static void advance(unsigned ms)
{
	timestamp += ms * 1000;
	lv_tick_inc(ms);
	lv_timer_handler();
}
static void button(int level, unsigned ms)
{
	button_level = level;
	launcher::poll();
	advance(ms);
	launcher::poll();
}
static void home()
{
	button(0, 40);
	button(1, 40);
}
static lv_obj_t *find_label(lv_obj_t *root, const char *text)
{
	if (lv_obj_check_type(root, &lv_label_class) && std::strcmp(lv_label_get_text(root), text) == 0)
		return root;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
		if (auto *found = find_label(lv_obj_get_child(root, i), text))
			return found;
	return nullptr;
}
static void click(const char *caption)
{
	auto *label = find_label(lv_screen_active(), caption);
	assert(label);
	lv_obj_send_event(lv_obj_get_parent(label), LV_EVENT_CLICKED, nullptr);
}
static void scan(int rssi, bool ok = true)
{
	wifi_scanner::result.ok = ok;
	wifi_scanner::result.target_rssi = rssi;
	wifi_scanner::pending = true;
	launcher::poll();
}
static void save(const char *path, bool uses_safe_area = true)
{
	if (uses_safe_area)
		check_safe_area(lv_screen_active());
	lv_refr_now(nullptr);
	auto *file = std::fopen(path, "wb");
	assert(file);
	std::fprintf(file, "P6\n480 480\n255\n");
	for (int y = 0; y < 480; ++y) {
		for (int x = 0; x < 480; ++x) {
			const auto *p = &pixels[(y * 480 + x) * 4];
			const uint8_t rgb[] = {p[2], p[1], p[0]};
			std::fwrite(rgb, 1, 3, file);
		}
	}
	std::fclose(file);
}
int main()
{
	lv_init();
	auto *display = lv_display_create(480, 480);
	lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
	lv_display_set_buffers(display, draw_buffer.data(), nullptr, draw_buffer.size(), LV_DISPLAY_RENDER_MODE_PARTIAL);
	lv_display_set_flush_cb(display, [](lv_display_t *d, const lv_area_t *a, uint8_t *source) {
		const int width = a->x2 - a->x1 + 1;
		for (int y = a->y1; y <= a->y2; ++y)
			std::memcpy(&pixels[(y * 480 + a->x1) * 4], source + (y - a->y1) * width * 4, width * 4);
		lv_display_flush_ready(d);
	});
	assert(launcher::start(true));
	auto *desktop = lv_screen_active();
	std::array<lv_obj_t *, 6> icons{};
	unsigned count = 0;
	for (uint32_t i = 0; i < lv_obj_get_child_count(safe_area::content(desktop)); ++i) {
		auto *child = lv_obj_get_child(safe_area::content(desktop), i);
		if (lv_obj_check_type(child, &lv_button_class))
			icons.at(count++) = child;
	}
	assert(count == 6);
	assert(!launcher::codex_active() && !audio::active && audio::starts == 0);
	lv_refr_now(display);
	save("/tmp/amoled-desktop.ppm");
	const auto desktop_pixels = pixels;
	for (int cycle = 0; cycle < 5; ++cycle) {
		for (int app = 0; app < 6; ++app) {
			lv_obj_send_event(icons[app], LV_EVENT_CLICKED, nullptr);
			launcher::poll();
			launcher::poll(); // Complete the cooperative Codex-to-scanner handoff.
			assert(lv_screen_active() != desktop);
			assert(launcher::codex_active() == (app == 0));
			assert(audio::active == (app >= 1 && app <= 3));
			assert(wifi_scanner::active == (app == 4));
			assert(audio::fft == (app == 1));
			advance(100);
			// A short bounce must not return to Home.
			button(0, 10);
			button(1, 40);
			assert(lv_screen_active() != desktop);
			home();
			lv_refr_now(display);
			assert(pixels == desktop_pixels);
			assert(lv_screen_active() == desktop);
			assert(!launcher::codex_active() && !audio::active && !audio::fft && !wifi_scanner::active);
			const int reads = audio::reads;
			advance(200);
			assert(audio::reads == reads);
			// A late network completion must update its own screen only.
			ui::message("Late result", "Hidden Codex update");
			assert(lv_screen_active() == desktop);
			Quota quota{};
			ui::update(quota);
			lv_refr_now(display);
			assert(pixels == desktop_pixels);
			assert(lv_screen_active() == desktop);
		}
	}
	assert(audio::starts == 1);
	std::puts("Desktop: 30 app launches, GPIO18 debounce/Home, pause/resume, hidden Codex results passed");
	lv_obj_send_event(icons[5], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(find_label(lv_screen_active(), "438 x 438 px"));
	auto adjust_square = [&](const char *caption, int count) {
		auto *control = lv_obj_get_parent(find_label(lv_screen_active(), caption));
		for (int i = 0; i < count; ++i)
			lv_obj_send_event(control, LV_EVENT_SHORT_CLICKED, nullptr);
	};
	auto check_square = [&](int side) {
		lv_obj_update_layout(lv_screen_active());
		lv_area_t square;
		lv_obj_get_coords(lv_obj_get_child(lv_screen_active(), 0), &square);
		assert(lv_area_get_width(&square) == side && lv_area_get_height(&square) == side);
		assert(square.x1 == (480 - side) / 2 && square.y1 == (480 - side) / 2);
	};
	check_square(438);
	save("/tmp/amoled-screen-test.ppm", false);
	adjust_square("+", 50);
	check_square(480);
	assert(find_label(lv_screen_active(), "480 x 480 px"));
	adjust_square("-", 250);
	check_square(240);
	assert(find_label(lv_screen_active(), "240 x 240 px"));
	adjust_square("+", 198);
	check_square(438);
	home();
	lv_obj_send_event(icons[5], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(find_label(lv_screen_active(), "438 x 438 px"));
	home();
	std::puts("Screen calibration: full-screen centered square, 1px steps, size limits, exit and reopen passed");
	const int codex_starts = codex_app::starts;
	const int codex_stops = codex_app::stops;
	// A live foreground app is never reclaimed, even after a full minute.
	lv_obj_send_event(icons[1], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	advance(61000);
	launcher::poll();
	assert(audio::active && audio::stops == 0);
	home();
	advance(59000);
	launcher::poll();
	assert(audio::stops == 0);
	advance(1100);
	launcher::poll();
	assert(audio::stops == 1 && codex_app::stops == codex_stops);
	lv_refr_now(display);
	assert(pixels == desktop_pixels);
	for (int cycle = 0; cycle < 3; ++cycle) {
		lv_obj_send_event(icons[1], LV_EVENT_CLICKED, nullptr);
		launcher::poll();
		const int starts = audio::starts;
		home();
		advance(30000);
		launcher::poll();
		lv_obj_send_event(icons[2], LV_EVENT_CLICKED, nullptr);
		launcher::poll();
		assert(audio::starts == starts); // Return before expiry reuses the task.
		home();
		advance(60001);
		launcher::poll();
		assert(audio::stops == cycle + 2);
		lv_refr_now(display);
		assert(pixels == desktop_pixels);
	}
	lv_obj_send_event(icons[0], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(codex_app::starts == codex_starts + 1);
	assert(launcher::wait_codex());
	home();
	advance(60001);
	launcher::poll();
	assert(codex_app::stops == codex_stops + 1);
	assert(!launcher::wait_codex());
	std::puts("Background expiry: 59s retention, foreground protection, 60s cleanup, repeated cold restarts passed");
	// A pending Codex request must finish before the scanner acquires WiFi.
	lv_obj_send_event(icons[0], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	codex_app::can_reap = false;
	lv_obj_send_event(icons[4], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	launcher::poll();
	assert(!wifi_scanner::active && codex_app::alive);
	assert(lv_screen_active() == desktop);
	codex_app::can_reap = true;
	launcher::poll();
	assert(wifi_scanner::active && !codex_app::alive);

	wifi_scanner::result = {};
	wifi_scanner::result.count = 1;
	std::strcpy(wifi_scanner::result.nearby[0].ssid, "Living Room");
	wifi_scanner::result.nearby[0].channel = 6;
	wifi_scanner::result.nearby[0].rssi = -50;
	scan(-50);
	lv_obj_t *selector = nullptr;
	for (uint32_t i = 0; i < lv_obj_get_child_count(safe_area::content(lv_screen_active())); ++i) {
		auto *child = lv_obj_get_child(safe_area::content(lv_screen_active()), i);
		if (lv_obj_check_type(child, &lv_dropdown_class)) selector = child;
	}
	assert(selector);
	lv_dropdown_open(selector);
	lv_obj_update_layout(lv_screen_active());
	lv_area_t popup;
	lv_obj_get_coords(lv_dropdown_get_list(selector), &popup);
	const auto safe = safe_area::bounds(display);
	assert(popup.x1 >= safe.x && popup.x2 < safe.x + safe.size);
	assert(popup.y1 >= safe.y && popup.y2 < safe.y + safe.size);
	assert(lv_area_get_height(&popup) > 40);
	save("/tmp/amoled-wifi-select.ppm");
	lv_dropdown_close(selector);
	lv_dropdown_set_selected(selector, 1);
	lv_obj_send_event(selector, LV_EVENT_VALUE_CHANGED, nullptr);
	scan(-50);
	assert(find_label(lv_screen_active(), "EXCELLENT"));
	click("Mark");
	assert(find_label(lv_screen_active(), "P1: -50 dBm"));
	scan(-80);
	assert(find_label(lv_screen_active(), "WEAK / DEAD ZONE"));
	scan(-127);
	assert(find_label(lv_screen_active(), "NO SIGNAL"));
	assert(find_label(lv_screen_active(), "Min -80   Avg -65   Max -50 dBm\nMissed 1 / 3 scans"));
	click("Mark");
	assert(find_label(lv_screen_active(), "P1: -50 dBm   P2: NO SIGNAL"));
	scan(-127, false);
	assert(find_label(lv_screen_active(), "Scan failed / Retrying..."));
	click("Mark"); // An error must not create a false coverage measurement.
	assert(find_label(lv_screen_active(), "P1: -50 dBm   P2: NO SIGNAL"));
	click("Reset");
	assert(find_label(lv_screen_active(), "Min --   Avg --   Max --\nMissed 0 / 0 scans"));
	for (int i = 0; i < 60; ++i)
		scan(-45 - (i % 20) * 2);
	click("Mark");
	lv_refr_now(display);
	save("/tmp/amoled-wifi.ppm");
	lv_obj_send_event(icons[0], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(launcher::codex_active() && !wifi_scanner::active);
	home();
	lv_obj_send_event(icons[4], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	launcher::poll();
	assert(wifi_scanner::active);
	home();
	assert(!wifi_scanner::active);
	std::puts("WiFi: delayed driver handoff, select/measure/mark/reset, scan errors, lost target, and exit cleanup passed");

	// Render all Codex states with explicit mock data; no network or real credentials.
	ui::activate(true);
	Quota preview{};
	preview[0].pct = 37;
	preview[0].minutes = 300;
	preview[0].resets_at = time(nullptr) + 2 * 3600 + 17 * 60;
	std::strcpy(preview[0].reset, "12/25 18:30");
	preview[1].pct = 62;
	preview[1].minutes = 10080;
	preview[1].resets_at = time(nullptr) + 3 * 86400 + 5 * 3600;
	std::strcpy(preview[1].reset, "12/28 21:13");
	ui::update(preview);
	save("/tmp/amoled-codex.ppm");
	ui::message("Wi-Fi offline", "Reconnecting...");
	save("/tmp/amoled-codex-message.ppm");
	ui::wifi_setup("Codex-Meter", "0123456789abcdef");
	save("/tmp/amoled-codex-setup.ppm");
	ui::activate(false);
	lv_screen_load(desktop);

}
