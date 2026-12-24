#include "hourglass_app.hpp"
#include "model.hpp"
#include "safe_area.hpp"
#include "bsp/esp-bsp.h"
#include "esp_timer.h"
#include "lvgl.h"
#include <cstdio>
#include <cstring>

namespace hourglass_app {
namespace {
constexpr int durations[] = {60, 180, 300, 900, 1500};
hourglass::Model model;
lv_obj_t *screen, *root, *glass, *time_label, *status_label, *duration_label, *action_label, *hint;
bool active = false, sensor = false, rotated = false;
int duration_index = 0;
int64_t next_frame = 0, deadline = 0;

void text(lv_obj_t *label, const char *value)
{
	if (std::strcmp(lv_label_get_text(label), value))
		lv_label_set_text(label, value);
}

lv_obj_t *label(lv_obj_t *parent, const char *value, int y, const lv_font_t *font, unsigned color)
{
	auto *object = lv_label_create(parent);
	lv_label_set_text(object, value);
	lv_obj_set_style_text_font(object, font, 0);
	lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
	lv_obj_align(object, LV_ALIGN_TOP_MID, 0, y);
	lv_obj_set_clickable(object, false);
	return object;
}

void line(lv_layer_t *layer, int x1, int y1, int x2, int y2, unsigned color, int width)
{
	lv_draw_line_dsc_t descriptor;
	lv_draw_line_dsc_init(&descriptor);
	descriptor.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
	descriptor.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
	descriptor.color = lv_color_hex(color);
	descriptor.width = width;
	descriptor.round_start = descriptor.round_end = true;
	lv_draw_line(layer, &descriptor);
}

void draw(lv_event_t *event)
{
	auto *layer = lv_event_get_layer(event);
	lv_area_t bounds;
	lv_obj_get_coords(glass, &bounds);
	const int cx = bounds.x1 + 150, neck = bounds.y1 + 120;
	const float fraction = model.fraction();
	const int surface = static_cast<int>(103 * std::sqrt(fraction));
	lv_draw_rect_dsc_t sand;
	lv_draw_rect_dsc_init(&sand);
	sand.bg_opa = LV_OPA_COVER;
	for (int y = -102; y <= 102; y += 3) {
		if (std::abs(y) < 6 || (y < 0 ? y < -surface : y < surface))
			continue;
		const int half = 4 + std::abs(y) * 84 / 108;
		sand.bg_color = lv_color_hex(y % 9 == 0 ? 0xffdb93 : 0xeab65c);
		lv_area_t area{cx - half, neck + y, cx + half, neck + y + 2};
		lv_draw_rect(layer, &sand, &area);
	}
	if (model.state() == hourglass::Phase::running) {
		const int shift = static_cast<int>((esp_timer_get_time() / 60000) % 9);
		for (int y = -2 + shift; y < surface; y += 9)
			line(layer, cx, neck + y, cx, neck + y + 3, 0xffe4aa, 2);
	}
	const unsigned edge = model.state() == hourglass::Phase::done ? 0x61e6b2 : 0x638897;
	line(layer, cx - 94, neck - 108, cx - 7, neck - 4, edge, 2);
	line(layer, cx - 7, neck - 4, cx - 7, neck + 4, edge, 2);
	line(layer, cx - 7, neck + 4, cx - 94, neck + 108, edge, 2);
	line(layer, cx + 94, neck - 108, cx + 7, neck - 4, edge, 2);
	line(layer, cx + 7, neck - 4, cx + 7, neck + 4, edge, 2);
	line(layer, cx + 7, neck + 4, cx + 94, neck + 108, edge, 2);
	line(layer, cx - 105, neck - 111, cx + 105, neck - 111, 0xd7b87b, 7);
	line(layer, cx - 105, neck + 111, cx + 105, neck + 111, 0xd7b87b, 7);
}

void refresh(int64_t now)
{
	char buffer[32];
	const int seconds = model.seconds_left();
	std::snprintf(buffer, sizeof buffer, "%02d:%02d", seconds / 60, seconds % 60);
	text(time_label, buffer);
	std::snprintf(buffer, sizeof buffer, "%d MIN", durations[duration_index] / 60);
	text(duration_label, buffer);
	const auto phase = model.state();
	const bool valid = sensor && model.imu_valid(now);
	const char *status = phase == hourglass::Phase::done ? "TIME'S UP" : phase == hourglass::Phase::ready
		? "FLIP TO START" : phase == hourglass::Phase::paused ? "PAUSED" : model.is_manual() ? "MANUAL TIMER" : "FLOWING";
	if (!valid && phase != hourglass::Phase::done)
		status = "IMU OFF / TAP START";
	text(status_label, status);
	lv_obj_set_style_text_color(status_label, lv_color_hex(phase == hourglass::Phase::done ? 0x61e6b2 : 0xc1d0df), 0);
	text(action_label, phase == hourglass::Phase::running ? "Pause" : phase == hourglass::Phase::paused ? "Resume" : "Start");
	text(hint, valid ? "Flip to restart / Lay flat to pause" : "Touch Start to use the timer");
	const bool upside_down = model.upside_down();
	if (rotated != upside_down) {
		rotated = upside_down;
		lv_obj_set_style_transform_rotation(root, rotated ? 1800 : 0, 0);
	}
	lv_obj_invalidate(glass);
}

lv_obj_t *button(const char *value, int x, int width)
{
	auto *object = lv_button_create(root);
	lv_obj_set_pos(object, x, 360);
	lv_obj_set_size(object, width, 42);
	lv_obj_set_style_radius(object, 12, 0);
	lv_obj_set_style_pad_all(object, 0, 0);
	lv_obj_set_style_shadow_width(object, 0, 0);
	lv_obj_set_style_bg_color(object, lv_color_hex(0x192a37), 0);
	auto *caption = label(object, value, 0, &lv_font_montserrat_18, 0xf2e3c9);
	lv_obj_center(caption);
	return object;
}

void create()
{
	screen = lv_obj_create(nullptr);
	lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
	root = safe_area::create(screen);
	lv_obj_set_style_transform_pivot_x(root, 219, 0);
	lv_obj_set_style_transform_pivot_y(root, 219, 0);
	time_label = label(root, "01:00", 0, &lv_font_montserrat_40, 0xffdc9b);
	status_label = label(root, "FLIP TO START", 51, &lv_font_montserrat_16, 0xc1d0df);
	glass = lv_obj_create(root);
	lv_obj_remove_style_all(glass);
	lv_obj_set_pos(glass, 69, 78);
	lv_obj_set_size(glass, 300, 240);
	lv_obj_set_clickable(glass, false);
	lv_obj_set_scrollable(glass, false);
	lv_obj_add_event_cb(glass, draw, LV_EVENT_DRAW_MAIN, nullptr);
	duration_label = label(root, "1 MIN", 327, &lv_font_montserrat_16, 0xe0bd7f);
	auto *minus = button("-", 0, 90);
	auto *action = button("Start", 104, 230);
	action_label = lv_obj_get_child(action, 0);
	lv_obj_set_style_bg_color(action, lv_color_hex(0x226f68), 0);
	auto *plus = button("+", 348, 90);
	for (int i = 0; i < 2; ++i) {
		lv_obj_add_event_cb(i ? plus : minus, [](lv_event_t *event) {
			const int delta = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
			duration_index = std::clamp(duration_index + delta, 0, 4);
			const auto now = esp_timer_get_time();
			model.set_duration(durations[duration_index], now);
			refresh(now);
		}, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(i ? 1 : -1)));
	}
	lv_obj_add_event_cb(action, [](lv_event_t *) {
		const auto now = esp_timer_get_time();
		model.toggle(now);
		refresh(now);
	}, LV_EVENT_CLICKED, nullptr);
	hint = label(root, "Flip to restart / Lay flat to pause", 419, &lv_font_montserrat_12, 0x879cab);
}

void destroy()
{
	// A paused app no longer owns the sensor; Sand may be using it now.
	if (sensor)
		sand_motion::stop();
	if (screen)
		lv_obj_delete(screen);
	screen = root = glass = time_label = status_label = duration_label = action_label = hint = nullptr;
	active = sensor = rotated = false;
	deadline = 0;
	duration_index = 0;
	model = hourglass::Model{};
}
}

void start()
{
	if (!screen)
		create();
	sensor = sand_motion::start();
	active = true;
	deadline = 0;
	const auto now = esp_timer_get_time();
	model.open(now);
	next_frame = now;
	refresh(now);
	lv_screen_load(screen);
}

void pause()
{
	const auto now = esp_timer_get_time();
	model.close(now);
	active = false;
	deadline = now + 60000000;
	if (sensor)
		sand_motion::stop();
	sensor = false;
}

void poll()
{
	const auto now = esp_timer_get_time();
	if (!active) {
		if (deadline && now >= deadline) {
			esp_lv_adapter_lock(-1);
			destroy();
			esp_lv_adapter_unlock();
		}
		return;
	}
	if (now < next_frame)
		return;
	next_frame = now + 40000;
	sand_motion::Sample sample{};
	const bool fresh = sensor && sand_motion::read(sample);
	esp_lv_adapter_lock(-1);
	model.update(now, fresh ? &sample : nullptr);
	refresh(now);
	esp_lv_adapter_unlock();
}
}
