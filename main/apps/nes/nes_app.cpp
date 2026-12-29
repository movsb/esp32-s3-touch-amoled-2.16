#include "nes_app.hpp"
#include "catalog.hpp"
#include "engine.hpp"
#include "controls.hpp"
#include "runtime.hpp"
#include "safe_area.hpp"
#include "bsp/esp-bsp.h"
#include "esp_timer.h"
#include "lvgl.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nes_app {
namespace {
lv_obj_t *screen, *root, *game, *image, *status, *pause_caption, *volume_caption;
lv_image_dsc_t picture{};
uint16_t *pixels;
bool active = false, loaded = false, playing = false;
fc::Controls controls;
int volume = 40;
int64_t deadline = 0, next_frame = 0;
constexpr int dpad_y = 282, dpad_column = 60, dpad_row = 52;
constexpr int dpad_width = dpad_column * 3, dpad_height = dpad_row * 3;

void update_pad()
{
	fc_runtime::set_pad(playing && active ? controls.value() : 0);
}

lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, const lv_font_t *font = &lv_font_montserrat_16)
{
	auto *object = lv_label_create(parent);
	lv_label_set_text(object, text);
	lv_obj_set_style_text_font(object, font, 0);
	lv_obj_set_style_text_color(object, lv_color_hex(0xe7edf6), 0);
	lv_obj_set_pos(object, x, y);
	lv_obj_set_clickable(object, false);
	return object;
}

lv_obj_t *button(lv_obj_t *parent, const char *text, int x, int y, int width, int height, unsigned color = 0x24334b)
{
	auto *object = lv_button_create(parent);
	lv_obj_set_pos(object, x, y);
	lv_obj_set_size(object, width, height);
	lv_obj_set_style_radius(object, 10, 0);
	lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
	lv_obj_set_style_shadow_width(object, 0, 0);
	lv_obj_set_style_pad_all(object, 0, 0);
	auto *caption = label(object, text, 0, 0);
	lv_obj_center(caption);
	return object;
}

void clear_pad()
{
	controls.clear();
	update_pad();
}

void set_playing(bool value)
{
	playing = value;
	clear_pad();
	if (playing)
		fc_runtime::resume();
	else
		fc_runtime::pause();
	if (pause_caption)
		lv_label_set_text(pause_caption, playing ? "Pause" : "Resume");
}

void load_game()
{
	clear_pad();
	playing = loaded = false;
	if (!pixels) {
		lv_label_set_text(status, "Not enough display memory");
		return;
	}
	const auto *error = fc_runtime::load(0);
	if (error) {
		lv_label_set_text(status, error);
		return;
	}
	loaded = true;
	std::memset(pixels, 0, fc::width * fc::height * sizeof(uint16_t));
	lv_image_cache_drop(&picture);
	lv_obj_set_hidden(status, true);
	lv_obj_set_hidden(game, false);
	set_playing(true);
}

void key_event(lv_event_t *event)
{
	const auto key = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
	const auto code = lv_event_get_code(event);
	if (code != LV_EVENT_PRESSED && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST)
		return;
	const void *contact = lv_event_get_indev(event);
	if (!contact)
		contact = lv_event_get_target_obj(event);
	if (code == LV_EVENT_PRESSED)
		controls.set(contact, key);
	else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
		controls.set(contact, 0);
	update_pad();
}

void key(const char *text, int x, int y, int width, int height, uint8_t value, unsigned color = 0x24334b)
{
	auto *object = button(game, text, x, y, width, height, color);
	lv_obj_add_event_cb(object, key_event, LV_EVENT_ALL, reinterpret_cast<void *>(static_cast<uintptr_t>(value)));
}

void create()
{
	screen = lv_obj_create(nullptr);
	lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
	root = safe_area::create(screen);
	status = label(root, "Anemoia / Starting...", 0, 100, &lv_font_montserrat_20);
	lv_obj_set_size(status, 438, 150);
	lv_label_set_long_mode(status, LV_LABEL_LONG_WRAP);
	game = lv_obj_create(root);
	lv_obj_remove_style_all(game);
	lv_obj_set_size(game, 438, 438);
	lv_obj_set_scrollable(game, false);
	lv_obj_set_hidden(game, true);
	label(game, "Anemoia", 0, 5);
	auto *pause_button = button(game, "Pause", 80, 0, 78, 28);
	pause_caption = lv_obj_get_child(pause_button, 0);
	lv_obj_add_event_cb(pause_button, [](lv_event_t *) { set_playing(!playing); }, LV_EVENT_CLICKED, nullptr);
	auto *reset_button = button(game, "Reset", 164, 0, 72, 28);
	lv_obj_add_event_cb(reset_button, [](lv_event_t *) {
		clear_pad();
		fc_runtime::reset();
	}, LV_EVENT_CLICKED, nullptr);
	auto *minus = button(game, "-", 246, 0, 34, 28);
	volume_caption = label(game, "40%", 288, 5);
	auto *plus = button(game, "+", 338, 0, 34, 28);
	auto *mute = button(game, "Mute", 378, 0, 60, 28);
	for (int i = 0; i < 3; ++i) {
		lv_obj_add_event_cb(i == 0 ? minus : i == 1 ? plus : mute, [](lv_event_t *event) {
			const int operation = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
			volume = operation == 2 ? (volume ? 0 : 40) : std::clamp(volume + (operation ? 10 : -10), 0, 80);
			fc_runtime::set_volume(volume);
			char text[8];
			std::snprintf(text, sizeof text, "%d%%", volume);
			lv_label_set_text(volume_caption, text);
		}, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
	}
	pixels = static_cast<uint16_t *>(lv_malloc(fc::width * fc::height * sizeof(uint16_t)));
	if (pixels) {
		std::memset(pixels, 0, fc::width * fc::height * sizeof(uint16_t));
		picture = {};
		picture.header.magic = LV_IMAGE_HEADER_MAGIC;
		picture.header.cf = LV_COLOR_FORMAT_RGB565;
		picture.header.w = fc::width;
		picture.header.h = fc::height;
		picture.header.stride = fc::width * sizeof(uint16_t);
		picture.data_size = fc::width * fc::height * sizeof(uint16_t);
		picture.data = reinterpret_cast<const uint8_t *>(pixels);
		image = lv_image_create(game);
		lv_image_set_src(image, &picture);
		lv_image_set_scale(image, LV_SCALE_NONE); // Native 256x240 pixels, no scaling.
		lv_image_set_antialias(image, false);
		lv_image_set_pivot(image, 0, 0);
		lv_obj_align(image, LV_ALIGN_TOP_MID, 0, 32);
	} else {
		lv_label_set_text(status, "Not enough display memory");
	}
	// One continuous hit area lets a finger slide between directions without lifting.
	const uint8_t directions[] = {fc::up | fc::left, fc::up, fc::up | fc::right,
		fc::left, 0, fc::right, fc::down | fc::left, fc::down, fc::down | fc::right};
	const char *symbols[] = {"", LV_SYMBOL_UP, "", LV_SYMBOL_LEFT, "+", LV_SYMBOL_RIGHT, "", LV_SYMBOL_DOWN, ""};
	for (int i = 0; i < 9; ++i) {
		auto *tile = button(game, symbols[i], (i % 3) * dpad_column, dpad_y + (i / 3) * dpad_row,
			dpad_column - 2, dpad_row - 2);
		lv_obj_set_style_text_font(lv_obj_get_child(tile, 0), &lv_font_montserrat_26, 0);
		lv_obj_set_clickable(tile, false);
	}
	auto *dpad = lv_obj_create(game);
	lv_obj_remove_style_all(dpad);
	lv_obj_set_pos(dpad, 0, dpad_y);
	lv_obj_set_size(dpad, dpad_width, dpad_height);
	lv_obj_set_scrollable(dpad, false);
	lv_obj_set_press_lock(dpad, true);
	static const auto direction_map = std::to_array(directions);
	lv_obj_add_event_cb(dpad, [](lv_event_t *event) {
		const auto code = lv_event_get_code(event);
		if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST)
			return;
		auto *input = lv_event_get_indev(event);
		if (!input)
			return;
		if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
			controls.set(input, 0);
		} else if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
			lv_point_t point;
			lv_indev_get_point(input, &point);
			lv_area_t area;
			lv_obj_get_coords(lv_event_get_target_obj(event), &area);
			const int x = point.x - area.x1, y = point.y - area.y1;
			const auto keys = x >= 0 && x < dpad_width && y >= 0 && y < dpad_height
				? direction_map[(y / dpad_row) * 3 + x / dpad_column] : 0;
			controls.set(input, keys);
		}
		update_pad();
	}, LV_EVENT_ALL, nullptr);
	key("SELECT", 192, 290, 80, 36, fc::select);
	key("START", 192, 338, 80, 36, fc::start);
	key("B", 286, 344, 68, 66, fc::b, 0x6354a0);
	key("A", 366, 344, 72, 66, fc::a, 0xb33e59);
	label(game, "D-pad + A/B", 192, 402, &lv_font_montserrat_12);
}

void destroy()
{
	fc_runtime::stop();
	lv_image_cache_drop(&picture);
	lv_obj_delete(screen);
	lv_free(pixels);
	pixels = nullptr;
	screen = root = game = image = status = pause_caption = volume_caption = nullptr;
	loaded = playing = false;
	controls.clear();
	deadline = 0;
	volume = 40;
	fc_runtime::set_volume(volume);
}
}

void start()
{
	if (!screen)
		create();
	active = true;
	deadline = 0;
	next_frame = 0;
	if (!loaded) {
		if (fc::cartridges().empty())
			lv_label_set_text(status, "Put one .nes file in roms/\nThen build and flash");
		else
			load_game();
	}
	// Return to a paused game so reopening never starts sound unexpectedly.
	lv_screen_load(screen);
}

void pause()
{
	if (loaded)
		set_playing(false);
	active = false;
	clear_pad();
	deadline = esp_timer_get_time() + 60000000;
}

void poll()
{
	const auto now = esp_timer_get_time();
	if (!screen)
		return;
	if (!active) {
		if (deadline && now >= deadline) {
			esp_lv_adapter_lock(-1);
			destroy();
			esp_lv_adapter_unlock();
		}
		return;
	}
	if (!loaded || now < next_frame)
		return;
	next_frame = now + 33333;
	esp_lv_adapter_lock(-1);
	if (pixels && fc_runtime::copy_frame(pixels)) {
		lv_image_cache_drop(&picture);
		lv_obj_invalidate(image);
	}
	const char *caption = playing ? "Pause" : "Resume";
	if (playing && !fc_runtime::sound_ok())
		caption = "No audio";
	if (std::strcmp(lv_label_get_text(pause_caption), caption))
		lv_label_set_text(pause_caption, caption);
	esp_lv_adapter_unlock();
}
}
