#include "launcher.hpp"
#include "safe_area.hpp"
#include "safe_area_check.hpp"
#include "audio.hpp"
#include "codex_app.hpp"
#include "power.hpp"
#include "ui.hpp"
#include "scanner.hpp"
#include "motion.hpp"
#include "sand_app.hpp"
#include "engine.hpp"
#include "runtime.hpp"
#include "../../main/apps/snake/model.hpp"
#include "driver/gpio.h"
#include "lvgl.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace fc_runtime {
	extern bool active, loaded;
	extern uint8_t pad;
	extern int volume, frames, stops, resets;
}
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
namespace sand_motion {
	bool active = false, available = true;
	int starts = 0, reads = 0, stops = 0;
	Sample sample{0, 0, 1};
	Gravity stored_level{};
	bool has_level = false, storage_ok = true;
	bool load_level(Gravity &level) { level = stored_level; return has_level; }
	bool save_level(const Gravity &level) { if (!storage_ok) return false; stored_level = level; has_level = true; return true; }
	bool start() { ++starts; active = available; return active; }
	bool read(Sample &out) { ++reads; out = sample; return active && available; }
	void stop() { if (active) ++stops; active = false; }
}
namespace power {
	Battery battery() { return {75, true, false}; }
}
static lv_point_t pointer_position;
static bool pointer_down = false;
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
	std::array<lv_obj_t *, 10> icons{};
	unsigned count = 0;
	for (uint32_t i = 0; i < lv_obj_get_child_count(safe_area::content(desktop)); ++i) {
		auto *child = lv_obj_get_child(safe_area::content(desktop), i);
		if (lv_obj_check_type(child, &lv_button_class))
			icons.at(count++) = child;
	}
	assert(count == 10);
	assert(!launcher::codex_active() && !audio::active && audio::starts == 0);
	lv_refr_now(display);
	save("/tmp/amoled-desktop.ppm");
	const auto desktop_pixels = pixels;
	for (int cycle = 0; cycle < 5; ++cycle) {
		for (int app = 0; app < 10; ++app) {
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
	std::puts("Desktop: 50 app launches, GPIO18 debounce/Home, pause/resume, hidden Codex results passed");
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
	// Real sandbox UI with a simulated IMU: tilt, controls, exit, retention and failures.
	lv_obj_send_event(icons[6], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	auto *sand_screen = lv_screen_active();
	sand_motion::sample = {-0.4f, 0.8f, 0.3f};
	for (int i = 0; i < 90; ++i) {
		advance(40);
		launcher::poll();
	}
	advance(61000);
	launcher::poll();
	assert(lv_screen_active() == sand_screen && sand_motion::active);
	assert(find_label(sand_screen, "TILT"));
	// Feed actual pointer events through LVGL, including a fast drag between reads.
	auto *pointer = lv_indev_create();
	lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
	lv_indev_set_display(pointer, display);
	lv_indev_set_read_cb(pointer, [](lv_indev_t *, lv_indev_data_t *data) {
		data->point = pointer_position;
		data->state = pointer_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
	});
	auto point = [&](int x, int y, bool down) {
		pointer_position = {x, y};
		pointer_down = down;
		lv_indev_read(pointer);
		lv_refr_now(display);
	};
	auto rgb = [&](int x, int y) {
		return pixels[(y * 480 + x) * 4] | (pixels[(y * 480 + x) * 4 + 1] << 8)
			| (pixels[(y * 480 + x) * 4 + 2] << 16);
	};
	lv_refr_now(display);
	const auto empty = rgb(100, 100);
	click("Draw");
	point(100, 100, true);
	point(320, 100, true);
	point(320, 100, false);
	assert(rgb(100, 100) != empty && rgb(210, 100) != empty);
	click("Erase");
	point(100, 100, true);
	point(100, 100, false);
	assert(rgb(100, 100) == empty && rgb(210, 100) != empty);
	click("Stir");
	point(280, 350, true);
	point(280, 350, false);
	lv_indev_delete(pointer);
	save("/tmp/amoled-sand.ppm");
	click("TILT");
	assert(find_label(sand_screen, "DOWN"));
	click("Reset");
	home();
	const int sand_reads = sand_motion::reads;
	advance(59000);
	launcher::poll();
	assert(sand_motion::reads == sand_reads && !sand_motion::active);
	lv_obj_send_event(icons[6], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(lv_screen_active() == sand_screen);
	assert(find_label(sand_screen, "DOWN"));
	home();
	advance(60001);
	launcher::poll();
	sand_motion::available = false;
	lv_obj_send_event(icons[6], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(find_label(lv_screen_active(), "IMU OFF"));
	click("IMU OFF");
	assert(find_label(lv_screen_active(), "DOWN"));
	home();
	sand_motion::available = true;
	lv_obj_send_event(icons[6], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	click("DOWN"); click("LEFT"); click("UP"); click("RIGHT");
	advance(40); launcher::poll();
	assert(find_label(lv_screen_active(), "TILT"));
	sand_motion::available = false;
	advance(600); launcher::poll();
	assert(find_label(lv_screen_active(), "IMU OFF"));
	sand_motion::available = true;
	advance(40); launcher::poll();
	assert(find_label(lv_screen_active(), "TILT"));
	// Explicit level calibration: reject tilt, capture a stable neutral plane and save it.
	click("Level");
	assert(find_label(lv_screen_active(), "KEEP FLAT"));
	sand_motion::sample = {0.6f, 0, 0.8f};
	for (int i = 0; i < 30; ++i) { advance(40); launcher::poll(); }
	assert(find_label(lv_screen_active(), "KEEP FLAT") && !sand_motion::has_level);
	sand_motion::sample = {-0.18f, 0.03f, 0.983f};
	for (int i = 0; i < 25; ++i) { advance(40); launcher::poll(); }
	assert(find_label(lv_screen_active(), "LEVEL SET") && sand_motion::has_level);
	advance(2100); launcher::poll();
	assert(find_label(lv_screen_active(), "TILT"));
	lv_refr_now(display);
	const auto neutral_pixels = pixels;
	for (int i = 0; i < 60; ++i) { advance(40); launcher::poll(); }
	lv_refr_now(display);
	assert(pixels == neutral_pixels);
	click("Level");
	click("Cancel");
	assert(find_label(lv_screen_active(), "TILT"));
	click("Level");
	sand_motion::available = false;
	advance(10001); launcher::poll();
	assert(find_label(lv_screen_active(), "TRY LEVEL"));
	sand_motion::available = true;
	advance(2100); launcher::poll();
	sand_motion::storage_ok = false;
	click("Level");
	for (int i = 0; i < 25; ++i) { advance(40); launcher::poll(); }
	assert(find_label(lv_screen_active(), "LEVEL RAM"));
	sand_motion::storage_ok = true;
	home();
	std::puts("Sand UI: level capture/save/failure/cancel/timeout, stationary rendering, tilt, tools, reset, manual gravity, pause, 60s reclaim, missing IMU and recovery passed");

	// Hourglass: feed actual accelerometer readings through the launcher and LVGL.
	sand_motion::sample = {0, 1, 0};
	lv_obj_send_event(icons[7], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	auto hold_hourglass = [&](float y, float z = 0, int frames = 10) {
		sand_motion::sample = {0, y, z};
		for (int i = 0; i < frames; ++i) { advance(40); launcher::poll(); }
	};
	hold_hourglass(1);
	assert(find_label(lv_screen_active(), "FLIP TO START"));
	assert(find_label(lv_screen_active(), "01:00"));
	hold_hourglass(-1);
	assert(find_label(lv_screen_active(), "FLOWING"));
	assert(lv_obj_get_style_transform_rotation(safe_area::content(lv_screen_active()), LV_PART_MAIN) == 1800);
	save("/tmp/amoled-hourglass-flipped.ppm");
	// The visible Pause button moves to the top after rotation; touch must follow it.
	auto *hourglass_pointer = lv_indev_create();
	lv_indev_set_type(hourglass_pointer, LV_INDEV_TYPE_POINTER);
	lv_indev_set_display(hourglass_pointer, display);
	lv_indev_set_read_cb(hourglass_pointer, [](lv_indev_t *, lv_indev_data_t *data) {
		data->point = pointer_position;
		data->state = pointer_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
	});
	pointer_position = {240, 80};
	pointer_down = true;
	lv_indev_read(hourglass_pointer);
	pointer_down = false;
	lv_indev_read(hourglass_pointer);
	assert(find_label(lv_screen_active(), "PAUSED"));
	click("Resume");
	assert(find_label(lv_screen_active(), "MANUAL TIMER"));
	lv_indev_delete(hourglass_pointer);
	hold_hourglass(1);
	assert(find_label(lv_screen_active(), "FLOWING"));
	assert(lv_obj_get_style_transform_rotation(safe_area::content(lv_screen_active()), LV_PART_MAIN) == 0);
	hold_hourglass(1, 0, 25);
	assert(find_label(lv_screen_active(), "00:59"));
	save("/tmp/amoled-hourglass.ppm");
	hold_hourglass(0, 1);
	assert(find_label(lv_screen_active(), "PAUSED"));
	lv_refr_now(display);
	const auto hourglass_paused_pixels = pixels;
	hold_hourglass(0, 1, 50);
	lv_refr_now(display);
	assert(pixels == hourglass_paused_pixels);
	hold_hourglass(1);
	assert(find_label(lv_screen_active(), "FLOWING"));
	click("+");
	assert(find_label(lv_screen_active(), "03:00") && find_label(lv_screen_active(), "3 MIN"));
	click("-");
	hold_hourglass(0, 1);
	click("Start");
	hold_hourglass(0, 1, 25);
	assert(find_label(lv_screen_active(), "00:59") && find_label(lv_screen_active(), "MANUAL TIMER"));
	advance(61000); launcher::poll();
	assert(find_label(lv_screen_active(), "TIME'S UP") && find_label(lv_screen_active(), "00:00"));
	save("/tmp/amoled-hourglass-done.ppm");
	// Each background cleanup must leave the foreground app's shared IMU alive.
	lv_obj_send_event(icons[6], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	advance(61000); launcher::poll();
	assert(sand_motion::active && find_label(lv_screen_active(), "TILT"));
	lv_obj_send_event(icons[7], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	hold_hourglass(1); hold_hourglass(-1);
	assert(find_label(lv_screen_active(), "FLOWING"));
	advance(61000); launcher::poll();
	assert(sand_motion::active && find_label(lv_screen_active(), "TIME'S UP"));
	auto *hourglass_screen = lv_screen_active();
	home();
	const int hourglass_reads = sand_motion::reads;
	advance(59000); launcher::poll();
	assert(!sand_motion::active && sand_motion::reads == hourglass_reads);
	lv_obj_send_event(icons[7], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(lv_screen_active() == hourglass_screen && find_label(hourglass_screen, "00:00"));
	home();
	advance(60001); launcher::poll();
	sand_motion::available = false;
	lv_obj_send_event(icons[7], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(find_label(lv_screen_active(), "IMU OFF / TAP START"));
	click("Start");
	advance(1000); launcher::poll();
	assert(find_label(lv_screen_active(), "00:59"));
	home();
	sand_motion::available = true;
	std::puts("Hourglass UI: flip/restart, rotated pointer input, exact countdown, flat pause, presets, finish, sensor fallback, shared IMU cleanup and 60s retention passed");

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

	// Exercise independent LVGL pointer devices against the actual FC controls.
	lv_obj_send_event(icons[8], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(fc_runtime::loaded && fc_runtime::active); // Cold entry auto-starts the only ROM.
	struct Finger { lv_point_t point; bool down = false; lv_indev_t *input = nullptr; };
	std::array<Finger, 3> fingers{};
	for (auto &finger : fingers) {
		finger.input = lv_indev_create();
		lv_indev_set_type(finger.input, LV_INDEV_TYPE_POINTER);
		lv_indev_set_display(finger.input, display);
		lv_indev_set_user_data(finger.input, &finger);
		lv_indev_set_read_cb(finger.input, [](lv_indev_t *input, lv_indev_data_t *data) {
			const auto *finger = static_cast<Finger *>(lv_indev_get_user_data(input));
			data->point = finger->point;
			data->state = finger->down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
		});
	}
	auto touch = [&](int index, int x, int y, bool down) {
		auto &finger = fingers[index];
		finger.point = {x + 21, y + 21};
		finger.down = down;
		lv_indev_read(finger.input);
	};
	advance(50);
	touch(0, 170, 360, true);
	touch(1, 400, 375, true);
	touch(2, 320, 375, true);
	assert(fc_runtime::pad == (fc::right | fc::a | fc::b));
	touch(1, 400, 375, false);
	assert(fc_runtime::pad == (fc::right | fc::b));
	touch(0, 20, 300, true); // Slide directly to up-left without lifting.
	assert(fc_runtime::pad == (fc::up | fc::left | fc::b));
	touch(2, 320, 375, false);
	touch(0, 20, 300, false);
	assert(fc_runtime::pad == 0);
	for (auto &finger : fingers) lv_indev_delete(finger.input);
	click("Mute");
	assert(fc_runtime::volume == 0);
	click("Mute");
	assert(fc_runtime::volume == 40);
	const auto resets = fc_runtime::resets;
	click("Reset");
	assert(fc_runtime::resets == resets + 1);
	advance(50);
	launcher::poll();
	save("/tmp/amoled-fc.ppm");
	click("Pause");
	assert(!fc_runtime::active && fc_runtime::pad == 0);
	const auto fc_frames = fc_runtime::frames;
	advance(100);
	launcher::poll();
	assert(fc_runtime::frames == fc_frames);
	home();
	const auto fc_stops = fc_runtime::stops;
	advance(59000);
	launcher::poll();
	assert(fc_runtime::loaded && fc_runtime::stops == fc_stops);
	advance(1001);
	launcher::poll();
	assert(!fc_runtime::loaded && fc_runtime::stops == fc_stops + 1);
	lv_obj_send_event(icons[8], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(fc_runtime::loaded && fc_runtime::active);
	home();
	std::puts("FC UI: auto launch, three-finger input, diagonal drag, volume/mute, reset, pause, Home and 60s cleanup passed");

	// Snake uses real press events: holding a direction must never repeat a move.
	lv_obj_send_event(icons[9], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	click("Reset");
	auto *snake_screen = lv_screen_active();
	auto snake_pixel = [&](snake::Cell cell) {
		lv_refr_now(display);
		return rgb(42 + cell.x * 22 + 11, 75 + cell.y * 22 + 11);
	};
	assert(snake_pixel({5, 6}) == 0 && snake_pixel({9, 6}) == 0xff2424);
	save("/tmp/amoled-snake.ppm");
	auto *snake_pointer = lv_indev_create();
	lv_indev_set_type(snake_pointer, LV_INDEV_TYPE_POINTER);
	lv_indev_set_display(snake_pointer, display);
	lv_indev_set_read_cb(snake_pointer, [](lv_indev_t *, lv_indev_data_t *data) {
		data->point = pointer_position;
		data->state = pointer_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
	});
	pointer_position = {393, 388};
	pointer_down = true;
	lv_indev_read(snake_pointer);
	assert(snake_pixel({6, 6}) == 0 && snake_pixel({7, 6}) != 0);
	advance(2000);
	launcher::poll();
	lv_indev_read(snake_pointer);
	assert(snake_pixel({6, 6}) == 0 && snake_pixel({7, 6}) != 0);
	pointer_down = false;
	lv_indev_read(snake_pointer);
	lv_indev_delete(snake_pointer);
	constexpr const char *snake_keys[] = {LV_SYMBOL_UP, LV_SYMBOL_DOWN, LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT};
	auto snake_press = [&](snake::Direction direction) {
		auto *key = lv_obj_get_parent(find_label(snake_screen, snake_keys[static_cast<int>(direction)]));
		lv_obj_send_event(key, LV_EVENT_PRESSED, nullptr);
	};
	snake_press(snake::Direction::up);
	assert(snake_pixel({6, 5}) == 0);
	snake_press(snake::Direction::left);
	assert(snake_pixel({5, 5}) == 0);
	snake_press(snake::Direction::down);
	assert(snake_pixel({5, 6}) == 0);
	click("Reset");
	snake::Model snake_model(static_cast<uint32_t>(timestamp));
	int snake_steps = 0;
	while (snake_model.phase() == snake::Phase::playing && ++snake_steps < 4000) {
		const auto h = snake_model.segment(0);
		const auto direction = h.x == 0 ? (h.y ? snake::Direction::up : snake::Direction::right)
			: h.y % 2 == 0 ? (h.x == 17 ? snake::Direction::down : snake::Direction::right)
			: h.x > 1 || h.y == 11 ? snake::Direction::left : snake::Direction::down;
		assert(snake_model.step(direction));
		snake_press(direction);
		if (snake_model.score() == 1) {
			assert(find_label(snake_screen, "BLACK > WHITE   1 / 15"));
			assert(snake_pixel(snake_model.segment(0)) == 0x111111);
		}
	}
	assert(snake_model.phase() == snake::Phase::won);
	assert(find_label(snake_screen, "YOU WIN!  15 / 15"));
	assert(snake_pixel(snake_model.segment(0)) == 0xffffff);
	snake_press(snake::Direction::up);
	assert(snake_pixel(snake_model.segment(0)) == 0xffffff);
	save("/tmp/amoled-snake-win.ppm");
	home();
	advance(59000); launcher::poll();
	lv_obj_send_event(icons[9], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(lv_screen_active() == snake_screen && find_label(snake_screen, "YOU WIN!  15 / 15"));
	click("Reset");
	for (int i = 0; i < 7; ++i) snake_press(snake::Direction::up);
	assert(find_label(snake_screen, "GAME OVER  0 / 15"));
	snake_press(snake::Direction::right);
	assert(snake_pixel({5, 0}) == 0);
	home();
	advance(60001); launcher::poll();
	lv_obj_send_event(icons[9], LV_EVENT_CLICKED, nullptr);
	launcher::poll();
	assert(find_label(lv_screen_active(), "BLACK > WHITE   0 / 15"));
	assert(snake_pixel({5, 6}) == 0);
	home();
	std::puts("Snake UI: four directions, held pointer, red food, grayscale steps, white victory, frozen end states, reset, Home, retention and reclaim passed");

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
