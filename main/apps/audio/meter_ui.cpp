#include "meter_ui.hpp"
#include "safe_area.hpp"
#include "audio.hpp"
#include "spectrum_ui.hpp"
#include "palette.hpp"
#include "bsp/esp-bsp.h"
#include "esp_timer.h"
#include "lvgl.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace meter_ui {
namespace {
constexpr unsigned white = 0xf2eee5;
constexpr unsigned muted = 0x858b92;
constexpr unsigned red = 0xff646c;
constexpr float display_floor = -48.0f;
constexpr meter::Response speeds[] = {meter::fast, meter::normal, meter::slow};
constexpr int gains[] = {0, 12, 24, 36};
constexpr const char *speed_names[] = {"FAST", "VU", "SLOW"};
struct State {
	lv_obj_t *dial = nullptr;
	lv_obj_t *needle = nullptr;
	lv_obj_t *hub = nullptr;
	lv_point_precise_t needle_points[2]{};
	int needle_x = -1;
	int needle_y = -1;
	lv_obj_t *value = nullptr;
	lv_obj_t *peak = nullptr;
	lv_obj_t *status = nullptr;
	lv_obj_t *badge = nullptr;
	lv_obj_t *band_label = nullptr;
	lv_obj_t *unit = nullptr;
	lv_obj_t *buttons[4]{};
	lv_obj_t *captions[4]{};
	meter::Ballistics dynamics;
	int theme = 3; // AURORA: green -> cyan -> indigo -> violet.
	int gain = 1;
	int speed = 0;
	int spectrum_gain = 1;
	int spectrum_speed = 0;
	bool bars = false;
	bool spectrum_view = true;
	bool spectrum_ready = false;
	meter::Band band = meter::Band::drums;
	bool frozen = false;
	bool mic_ok = false;
	bool power_ok = false;
	bool shutting_down = false;
	int64_t clip_until = 0;
	int64_t previous_tick = 0;
	int64_t last_online = 0;
	bool online = false;
} state;
lv_timer_t *refresh_timer = nullptr;

unsigned accent() { return palette::themes[state.theme].accent; }
int &current_gain() { return state.spectrum_view ? state.spectrum_gain : state.gain; }
int &current_speed() { return state.spectrum_view ? state.spectrum_speed : state.speed; }
float position(float db) { return std::clamp((db - display_floor) / -display_floor, 0.0f, 1.0f); }

lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, const lv_font_t *font, unsigned color)
{
	auto *obj = lv_label_create(parent);
	lv_label_set_text(obj, text);
	lv_obj_set_style_text_font(obj, font, 0);
	lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
	lv_obj_align(obj, LV_ALIGN_TOP_MID, x, y);
	return obj;
}

void line(lv_layer_t *layer, float x1, float y1, float x2, float y2, unsigned color, int width, lv_opa_t opacity = LV_OPA_COVER)
{
	lv_draw_line_dsc_t d;
	lv_draw_line_dsc_init(&d);
	d.p1 = {static_cast<lv_value_precise_t>(std::lround(x1)), static_cast<lv_value_precise_t>(std::lround(y1))};
	d.p2 = {static_cast<lv_value_precise_t>(std::lround(x2)), static_cast<lv_value_precise_t>(std::lround(y2))};
	d.color = lv_color_hex(color);
	d.width = width;
	d.opa = opacity;
	d.round_start = true;
	d.round_end = true;
	lv_draw_line(layer, &d);
}

void radial(lv_layer_t *layer, float cx, float cy, float t, float r1, float r2, unsigned color, int width, lv_opa_t opacity = LV_OPA_COVER)
{
	const float angle = (200.0f + t * 140.0f) * 0.01745329252f;
	line(layer, cx + std::cos(angle) * r1, cy + std::sin(angle) * r1,
		cx + std::cos(angle) * r2, cy + std::sin(angle) * r2, color, width, opacity);
}

void draw(lv_event_t *event)
{
	auto *layer = lv_event_get_layer(event);
	lv_area_t bounds;
	lv_obj_get_coords(state.dial, &bounds);
	const float cx = bounds.x1 + 210;
	const float cy = bounds.y1 + 205;
	const float level = position(state.dynamics.level);
	for (int i = 0; i <= 48; ++i) {
		const float t = i / 48.0f;
		const unsigned color = t >= 0.875f ? red : accent();
		if (state.bars) {
			radial(layer, cx, cy, t, 158, 185, color, 5, t <= level ? LV_OPA_COVER : LV_OPA_20);
		} else {
			radial(layer, cx, cy, t, 185, 191, color, 3, LV_OPA_60);
			radial(layer, cx, cy, t, i % 8 ? 172 : 164, 178, i >= 42 ? red : muted, i % 8 ? 1 : 2);
		}
	}
	if (state.bars) {
		for (int i = 0; i < 36; ++i) {
			const float t = i / 35.0f;
			const float x = cx - 123 + i * 7;
			line(layer, x, cy - 12, x, cy + 2, t >= 0.875f ? red : accent(), 4, t <= level ? LV_OPA_COVER : LV_OPA_10);
		}
	}
}

void move_needle()
{
	if (state.spectrum_view)
		return;
	if (state.bars) {
		lv_obj_invalidate(state.dial);
		return;
	}
	const float angle = (200 + position(state.dynamics.level) * 140) * 0.01745329252f;
	const int x = std::lround(std::cos(angle) * 155);
	const int y = std::lround(std::sin(angle) * 155);
	if (x == state.needle_x && y == state.needle_y)
		return;
	state.needle_x = x;
	state.needle_y = y;
	const int tail_x = std::lround(-std::cos(angle) * 15);
	const int tail_y = std::lround(-std::sin(angle) * 15);
	const int left = std::min(x, tail_x);
	const int top = std::min(y, tail_y);
	// Tight local bounds let LVGL invalidate the old and new needle, not the dial.
	state.needle_points[0] = {tail_x - left, tail_y - top};
	state.needle_points[1] = {x - left, y - top};
	lv_line_set_points(state.needle, state.needle_points, 2);
	lv_obj_set_pos(state.needle, 210 + left, 205 + top);
}

void set_text(lv_obj_t *object, const char *text)
{
	if (std::strcmp(lv_label_get_text(object), text))
		lv_label_set_text(object, text);
}

void captions()
{
	lv_label_set_text(state.captions[0], state.spectrum_view ? "FFT" : state.bars ? "BARS" : "DIAL");
	lv_label_set_text(state.captions[1], "COLOR");
	lv_label_set_text_fmt(state.captions[2], "+%d dB", gains[current_gain()]);
	lv_label_set_text(state.captions[3], !state.spectrum_view && state.band == meter::Band::drums && state.speed == 0 ? "BEAT" : speed_names[current_speed()]);
	for (int i = 0; i < 4; ++i) {
		lv_obj_set_style_border_color(state.buttons[i], lv_color_hex(accent()), 0);
		lv_obj_set_style_text_color(state.captions[i], lv_color_hex(accent()), 0);
	}
	lv_obj_set_style_text_color(state.value, lv_color_hex(accent()), 0);
	lv_obj_set_style_line_color(state.needle, lv_color_hex(accent()), 0);
	lv_obj_set_style_border_color(state.hub, lv_color_hex(accent()), 0);
	lv_obj_set_hidden(state.needle, state.bars || state.spectrum_view);
	lv_obj_set_hidden(state.hub, state.bars || state.spectrum_view);
	lv_obj_set_hidden(state.dial, state.spectrum_view);
	lv_obj_set_hidden(state.value, state.spectrum_view);
	lv_obj_set_hidden(state.unit, state.spectrum_view);
	lv_obj_set_hidden(state.peak, state.spectrum_view);
	lv_obj_set_clickable(state.badge, !state.spectrum_view);
	spectrum_ui::show(state.spectrum_view);
	spectrum_ui::theme(state.theme);
	set_text(state.band_label, state.band == meter::Band::drums ? "D R U M" : state.band == meter::Band::bass ? "B A S S" : "F U L L");
	set_text(state.unit, state.band == meter::Band::drums ? "HIT LEVEL / dB" : "dBFS / RMS");
}

void click(lv_event_t *event)
{
	const auto action = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
	switch (action) {
	case 0:
		if (state.spectrum_view) {
			state.spectrum_view = false;
			state.bars = false;
		} else if (!state.bars) {
			state.bars = true;
		} else {
			state.bars = false;
			state.spectrum_view = true;
			state.frozen = false;
		}
		audio::set_spectrum_enabled(state.spectrum_view);
		break;
	case 1: state.theme = (state.theme + 1) % palette::themes.size(); break;
	case 2: current_gain() = (current_gain() + 1) % 4; break;
	case 3: current_speed() = (current_speed() + 1) % 3; break;
	case 4: if (!state.spectrum_view) state.frozen = !state.frozen; break;
	case 5:
		if (state.spectrum_view)
			break;
		state.band = state.band == meter::Band::drums ? meter::Band::bass : state.band == meter::Band::bass ? meter::Band::full : meter::Band::drums;
		state.frozen = false;
		state.dynamics = {};
		break;
	}
	captions();
	move_needle();
	lv_obj_invalidate(state.dial);
}

void tick(lv_timer_t *)
{
	if (state.shutting_down)
		return;
	const auto now = esp_timer_get_time();
	const float dt = std::clamp((now - state.previous_tick) / 1000000.0f, 0.001f, 0.1f);
	state.previous_tick = now;
	const auto frame = audio::latest();
	state.online = frame.online;
	if (frame.online)
		state.last_online = now;
	if (frame.clipped)
		state.clip_until = now + 1000000;
	if (state.spectrum_view) {
		const auto frequencies = audio::latest_spectrum();
		state.spectrum_ready = frequencies.valid;
		spectrum_ui::update(frequencies, gains[state.spectrum_gain], state.spectrum_speed == 0 ? meter::beat : speeds[state.spectrum_speed], dt);
	} else if (!state.frozen) {
		const auto &response = state.band == meter::Band::drums && state.speed == 0 ? meter::beat : speeds[state.speed];
		state.dynamics.update(frame.band(state.band), gains[state.gain] + (state.band == meter::Band::bass ? meter::bass_boost_db : 0), response, dt);
		char text[40];
		const int tenths = std::lround(std::max(display_floor, state.dynamics.level) * 10);
		std::snprintf(text, sizeof text, "%s%d.%d", tenths < 0 ? "-" : "", std::abs(tenths) / 10, std::abs(tenths) % 10);
		set_text(state.value, text);
		const int peak_tenths = std::lround(std::max(display_floor, state.dynamics.peak) * 10);
		std::snprintf(text, sizeof text, "PEAK  %s%d.%d %s", peak_tenths < 0 ? "-" : "", std::abs(peak_tenths) / 10, std::abs(peak_tenths) % 10, state.band == meter::Band::drums ? "dB" : "dBFS");
		set_text(state.peak, text);
		move_needle();
	}
	const bool unavailable = !state.mic_ok || (!state.online && now - state.last_online > 1000000);
	set_text(state.badge, unavailable ? "MIC ERROR" : now < state.clip_until ? "INPUT CLIP" : state.spectrum_view ? (state.spectrum_ready ? "SPECTRUM / LIVE" : "SPECTRUM / START") : state.frozen ? (state.band == meter::Band::drums ? "DRUM / HOLD" : state.band == meter::Band::bass ? "BASS / HOLD" : "FULL / HOLD") : state.band == meter::Band::drums ? "DRUM / LIVE" : state.band == meter::Band::bass ? "BASS +6 / LIVE" : "FULL / LIVE");
	lv_obj_set_style_text_color(state.badge, lv_color_hex(unavailable || now < state.clip_until ? red : accent()), 0);
	set_text(state.status, unavailable ? "Check microphone / restart" : !state.power_ok ? "PWR control unavailable" : "");
}
} // namespace

void start(bool microphone_ok, bool power_ok)
{
	// Use the adapter API directly: BSP's bool wrapper returns esp_err_t,
	// and timeout 0 is a non-blocking attempt, despite its public comment.
	if (esp_lv_adapter_lock(-1) != ESP_OK)
		return;
	state.mic_ok = microphone_ok;
	state.power_ok = power_ok;
	state.previous_tick = state.last_online = esp_timer_get_time();
	auto *display_screen = lv_screen_active();
	lv_obj_set_style_bg_color(display_screen, lv_color_black(), 0);
	auto *screen = safe_area::create(display_screen);
	lv_obj_set_style_bg_color(screen, lv_color_hex(0x080c10), 0);
	lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(screen, false);
	lv_obj_set_style_pad_all(screen, 0, 0);
	state.badge = label(screen, "SPECTRUM / START", 0, 0, &lv_font_montserrat_12, accent());
	lv_obj_set_clickable(state.badge, true);
	lv_obj_set_ext_click_area(state.badge, 10);
	lv_obj_add_event_cb(state.badge, click, LV_EVENT_CLICKED, reinterpret_cast<void *>(5));

	state.dial = lv_obj_create(screen);
	lv_obj_remove_style_all(state.dial);
	lv_obj_set_size(state.dial, 420, 225);
	lv_obj_align(state.dial, LV_ALIGN_TOP_MID, 0, 48);
	lv_obj_set_clickable(state.dial, true);
	lv_obj_set_scrollable(state.dial, false);
	lv_obj_add_event_cb(state.dial, draw, LV_EVENT_DRAW_MAIN, nullptr);
	lv_obj_add_event_cb(state.dial, click, LV_EVENT_CLICKED, reinterpret_cast<void *>(4));
	state.needle = lv_line_create(state.dial);
	lv_obj_remove_style_all(state.needle);
	lv_obj_set_clickable(state.needle, false);
	lv_obj_set_style_line_width(state.needle, 2, 0);
	lv_obj_set_style_line_rounded(state.needle, true, 0);
	state.hub = lv_obj_create(state.dial);
	lv_obj_remove_style_all(state.hub);
	lv_obj_set_clickable(state.hub, false);
	lv_obj_set_size(state.hub, 18, 18);
	lv_obj_set_pos(state.hub, 201, 196);
	lv_obj_set_style_radius(state.hub, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(state.hub, lv_color_hex(0x303943), 0);
	lv_obj_set_style_bg_opa(state.hub, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(state.hub, 3, 0);
	move_needle();
	for (int i = 0; i <= 6; ++i) {
		const float angle = (200.0f + i * 140.0f / 6) * 0.01745329252f;
		char text[12];
		std::snprintf(text, sizeof text, "%d", -48 + i * 8);
		auto *tick_label = label(state.dial, text, 0, 0, &lv_font_montserrat_14, i == 6 ? red : muted);
		lv_obj_align(tick_label, LV_ALIGN_CENTER, std::lround(std::cos(angle) * 142), std::lround(205 + std::sin(angle) * 142 - 112));
	}
	state.band_label = label(state.dial, "D R U M", 0, 152, &lv_font_montserrat_12, muted);
	state.value = label(screen, "-48.0", 0, 278, &lv_font_montserrat_40, accent());
	state.unit = label(screen, "HIT LEVEL / dB", 0, 330, &lv_font_montserrat_12, muted);
	state.peak = label(screen, "PEAK  -48.0 dB", 0, 354, &lv_font_montserrat_14, white);
	for (uintptr_t i = 0; i < 4; ++i) {
		auto *button = lv_button_create(screen);
		state.buttons[i] = button;
		lv_obj_remove_style_all(button);
		const int side = safe_area::bounds(lv_obj_get_display(screen)).size;
		const int width = (side - 3 * 12) / 4;
		lv_obj_set_size(button, width, 34);
		lv_obj_set_pos(button, i * (side - width) / 3, side - 34);
		lv_obj_set_style_radius(button, 12, 0);
		lv_obj_set_style_bg_color(button, lv_color_hex(0x151c23), 0);
		lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
		lv_obj_set_style_border_width(button, 1, 0);
		lv_obj_set_style_border_opa(button, LV_OPA_30, 0);
		lv_obj_set_style_bg_color(button, lv_color_hex(0x303d49), LV_STATE_PRESSED);
		lv_obj_set_clickable(button, true);
		lv_obj_add_event_cb(button, click, LV_EVENT_CLICKED, reinterpret_cast<void *>(i));
		state.captions[i] = label(button, "", 0, 0, &lv_font_montserrat_12, accent());
		lv_obj_center(state.captions[i]);
	}
	state.status = label(screen, "", 0, safe_area::bounds(lv_obj_get_display(screen)).size - 60, &lv_font_montserrat_12, muted);
	spectrum_ui::create(screen);
	captions();
	audio::set_spectrum_enabled(state.spectrum_view);
	refresh_timer = lv_timer_create(tick, 20, nullptr);
	esp_lv_adapter_unlock();
}

void activate(bool active, int view)
{
	if (!refresh_timer)
		return;
	if (!active) {
		lv_timer_pause(refresh_timer);
		audio::set_spectrum_enabled(false);
		return;
	}
	state.spectrum_view = view == 0;
	state.bars = view == 2;
	state.previous_tick = state.last_online = esp_timer_get_time();
	state.clip_until = 0;
	state.dynamics = {};
	state.spectrum_ready = false;
	audio::set_spectrum_enabled(state.spectrum_view);
	captions();
	lv_timer_resume(refresh_timer);
	lv_timer_ready(refresh_timer);
}

void destroy()
{
	if (refresh_timer)
		lv_timer_delete(refresh_timer);
	refresh_timer = nullptr;
	spectrum_ui::reset();
	state = {};
}

void power_message(bool still_powered)
{
	// Use the adapter API directly: BSP's bool wrapper returns esp_err_t,
	// and timeout 0 is a non-blocking attempt, despite its public comment.
	if (esp_lv_adapter_lock(-1) != ESP_OK)
		return;
	state.shutting_down = !still_powered;
	lv_label_set_text(state.badge, still_powered ? "STILL POWERED" : "POWER OFF");
	lv_label_set_text(state.status, still_powered ? "Check USB power" : "Press PWR to start");
	esp_lv_adapter_unlock();
}
} // namespace meter_ui
