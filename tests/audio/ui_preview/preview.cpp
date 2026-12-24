#include "meter_ui.hpp"
#include "audio.hpp"
#include "lvgl.h"
#include <array>
#include <cstdio>
#include <cassert>
#include <cstring>
#include <cmath>
static int64_t timestamp = 1000000;
static bool animate = false;
static uint64_t dirty_pixels = 0;
static uint32_t flushes = 0;
int64_t esp_timer_get_time() { return timestamp; }
namespace audio {
	meter::Frame latest()
	{
		const float rms = animate ? -38.0f + 10.0f * static_cast<float>(std::sin(timestamp / 350000.0)) : -29.4f;
		return {rms, -20.0f, false, true, rms - 6, -26.0f, rms, -20.0f};
	}
	static bool frequency_enabled = false;
	void set_spectrum_enabled(bool enabled) { frequency_enabled = enabled; }
	spectrum::Frame latest_spectrum()
	{
		spectrum::Frame frame;
		frame.valid = frequency_enabled;
		constexpr float values[] = {-34, -25, -18, -22, -20, -26, -28, -21, -29, -25, -31, -23, -27, -29, -33, -36};
		for (size_t i = 0; i < spectrum::band_count; ++i)
			frame.levels[i] = values[i] + (animate ? 3 * std::sin(timestamp / 350000.0 + i * 0.5) : 0);
		return frame;
	}

}
alignas(64) static std::array<uint8_t, 480 * 480 * 4> buffer{};
alignas(64) static std::array<uint8_t, 480 * 480 * 4> draw_buffer{};
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *pixels)
{
	const int width = a->x2 - a->x1 + 1;
	const int height = a->y2 - a->y1 + 1;
	dirty_pixels += width * height;
	++flushes;
	for (int row = 0; row < height; ++row)
		std::memcpy(&buffer[((a->y1 + row) * 480 + a->x1) * 4], pixels + row * width * 4, width * 4);
	lv_display_flush_ready(d);
}
static void save(const char *path)
{
	lv_refr_now(nullptr);
	auto *file = std::fopen(path, "wb");
	assert(file);
	std::fprintf(file, "P6\n480 480\n255\n");
	for (int y = 0; y < 480; ++y) {
		for (int x = 0; x < 480; ++x) {
			const auto *p = &buffer[(y * 480 + x) * 4];
			const bool inside = (x - 240) * (x - 240) + (y - 240) * (y - 240) <= 240 * 240;
			const uint8_t rgb[] = {inside ? p[2] : uint8_t(0), inside ? p[1] : uint8_t(0), inside ? p[0] : uint8_t(0)};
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
	lv_timer_set_period(lv_display_get_refr_timer(display), 20);
	lv_display_set_flush_cb(display, flush);
	meter_ui::start(true, true);
	for (int i = 0; i < 100; ++i) {
		timestamp += 33000;
		lv_tick_inc(33);
		lv_timer_handler();
	}
	assert(audio::frequency_enabled);
	save("/tmp/aurora-spectrum.ppm");
	// The spectrum is always live; clicking its graph cannot freeze it.
	auto *initial_screen = lv_screen_active();
	lv_obj_t *view_button = nullptr;
	for (uint32_t i = 0; i < lv_obj_get_child_count(initial_screen); ++i) {
		auto *child = lv_obj_get_child(initial_screen, i);
		if (lv_obj_check_type(child, &lv_button_class)) {
			view_button = child;
			break;
		}
	}
	assert(view_button);
	lv_obj_send_event(view_button, LV_EVENT_CLICKED, nullptr);
	assert(!audio::frequency_enabled);
	for (int i = 0; i < 100; ++i) {
		timestamp += 33000;
		lv_tick_inc(33);
		lv_timer_handler();
	}
	save("/tmp/aurora-dial.ppm");
	// Exercise the actual LVGL event callbacks for all controls.
	auto *screen = lv_screen_active();
	for (uint32_t i = 0; i < lv_obj_get_child_count(screen); ++i) {
		auto *child = lv_obj_get_child(screen, i);
		if (lv_obj_check_type(child, &lv_button_class))
			lv_obj_send_event(child, LV_EVENT_CLICKED, nullptr);
	}
	for (int i = 0; i < 100; ++i) {
		timestamp += 33000;
		lv_tick_inc(33);
		lv_timer_handler();
	}
	save("/tmp/aurora-bars.ppm");
	for (uint32_t i = 0; i < lv_obj_get_child_count(screen); ++i) {
		auto *child = lv_obj_get_child(screen, i);
		if (lv_obj_check_type(child, &lv_button_class)) {
			lv_obj_send_event(child, LV_EVENT_CLICKED, nullptr);
			break;
		}
	}
	assert(audio::frequency_enabled);
	lv_obj_send_event(view_button, LV_EVENT_CLICKED, nullptr);
	assert(!audio::frequency_enabled);
	animate = true;
	for (int mode = 0; mode < 2; ++mode) {
		dirty_pixels = 0;
		flushes = 0;
		for (int i = 0; i < 200; ++i) {
			timestamp += 20000;
			lv_tick_inc(20);
			if (mode) {
				for (uint32_t j = 0; j < lv_obj_get_child_count(screen); ++j) {
					auto *child = lv_obj_get_child(screen, j);
					if (lv_obj_get_width(child) == 420 && lv_obj_get_height(child) == 225)
						lv_obj_invalidate(child);
				}
			}
			lv_timer_handler();
		}
		std::printf("%s: %llu pixels per tick, %u flushes\n", mode ? "forced full dial" : "local needle", static_cast<unsigned long long>(dirty_pixels / 200), flushes);
	}
	// Compare local redraw with a clean full render at every needle position.
	// Any uncleared old needle or clipped new needle changes the framebuffer.
	for (int i = 0; i < 120; ++i) {
		timestamp += 20000;
		lv_tick_inc(20);
		lv_timer_handler();
		const auto incremental = buffer;
		lv_obj_invalidate(screen);
		lv_refr_now(display);
		assert(incremental == buffer);
	}
	std::puts("120 incremental frames match full redraw: no needle trails");

	// The top badge switches frequency bands without replacing the four controls.
	lv_obj_t *badge = nullptr;
	for (uint32_t i = 0; i < lv_obj_get_child_count(screen); ++i) {
		auto *child = lv_obj_get_child(screen, i);
		if (lv_obj_check_type(child, &lv_label_class) && std::strstr(lv_label_get_text(child), "DRUM"))
			badge = child;
	}
	assert(badge);
	const char *bands[] = {"BASS", "FULL", "DRUM"};
	for (int band = 0; band < 3; ++band) {
		lv_obj_send_event(badge, LV_EVENT_CLICKED, nullptr);
		timestamp += 20000;
		lv_tick_inc(20);
		lv_timer_handler();
		assert(std::strstr(lv_label_get_text(badge), bands[band]));
	}
	std::puts("Top badge DRUM/BASS/FULL switching passed");

	// DIAL -> BARS -> FFT, and compare changing spectrum columns to full redraw.
	lv_obj_send_event(view_button, LV_EVENT_CLICKED, nullptr);
	lv_obj_send_event(view_button, LV_EVENT_CLICKED, nullptr);
	assert(audio::frequency_enabled);
	for (int i = 0; i < 60; ++i) {
		timestamp += 20000;
		lv_tick_inc(20);
		lv_timer_handler();
		const auto incremental = buffer;
		lv_obj_invalidate(screen);
		lv_refr_now(display);
		assert(incremental == buffer);
	}
	std::puts("Spectrum view switching and 60 incremental frames match full redraw");

}
