#include "launcher.hpp"
#include "audio.hpp"
#include "codex_app.hpp"
#include "power.hpp"
#include "ui.hpp"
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
	int starts = 0;
	int stops = 0;
	bool start() { if (!alive) ++starts; alive = true; return true; }
	void request_stop() { pending = true; launcher::cancel_codex(); }
	bool reap() { if (pending && alive) ++stops; pending = alive = false; return true; }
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
	std::array<lv_obj_t *, 4> icons{};
	unsigned count = 0;
	for (uint32_t i = 0; i < lv_obj_get_child_count(desktop); ++i) {
		auto *child = lv_obj_get_child(desktop, i);
		if (lv_obj_check_type(child, &lv_button_class))
			icons.at(count++) = child;
	}
	assert(count == 4);
	assert(!launcher::codex_active() && !audio::active && audio::starts == 0);
	lv_refr_now(display);
	auto *file = std::fopen("/tmp/amoled-desktop.ppm", "wb");
	assert(file);
	std::fprintf(file, "P6\n480 480\n255\n");
	for (int y = 0; y < 480; ++y) {
		for (int x = 0; x < 480; ++x) {
			const auto *p = &pixels[(y * 480 + x) * 4];
			const bool inside = (x - 240) * (x - 240) + (y - 240) * (y - 240) <= 240 * 240;
			const uint8_t rgb[] = {inside ? p[2] : uint8_t(0), inside ? p[1] : uint8_t(0), inside ? p[0] : uint8_t(0)};
			std::fwrite(rgb, 1, 3, file);
		}
	}
	std::fclose(file);
	const auto desktop_pixels = pixels;
	for (int cycle = 0; cycle < 5; ++cycle) {
		for (int app = 0; app < 4; ++app) {
			lv_obj_send_event(icons[app], LV_EVENT_CLICKED, nullptr);
			launcher::poll();
			assert(lv_screen_active() != desktop);
			assert(launcher::codex_active() == (app == 0));
			assert(audio::active == (app != 0));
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
			assert(!launcher::codex_active() && !audio::active && !audio::fft);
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
	std::puts("Desktop: 20 app launches, GPIO18 debounce/Home, pause/resume, hidden Codex results passed");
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
	assert(audio::stops == 1 && codex_app::stops == 1);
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
	assert(codex_app::starts == 2);
	assert(launcher::wait_codex());
	home();
	advance(60001);
	launcher::poll();
	assert(codex_app::stops == 2);
	assert(!launcher::wait_codex());
	std::puts("Background expiry: 59s retention, foreground protection, 60s cleanup, repeated cold restarts passed");
}
