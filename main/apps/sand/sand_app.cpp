#include "sand_app.hpp"
#include "simulation.hpp"
#include "gravity.hpp"
#include "motion.hpp"
#include "safe_area.hpp"
#include "bsp/esp-bsp.h"
#include "esp_timer.h"
#include "lvgl.h"
#include <cstring>
#include <memory>
#include <new>

namespace sand_app {
namespace {
constexpr int cell_size = 6;
constexpr unsigned colors[] = {0x050a12, 0x5af2bb, 0x36cddd, 0x7199ff, 0xb18bfa, 0xf5a1d6};
struct World : sand::Simulation {
	// Aligned scanlines; a single scaled image keeps LVGL draw-task memory bounded.
	alignas(64) std::array<uint16_t, 96 * height> pixels{};
	lv_image_dsc_t image{};
	World()
	{
		image.header.magic = LV_IMAGE_HEADER_MAGIC;
		image.header.cf = LV_COLOR_FORMAT_RGB565;
		image.header.w = width;
		image.header.h = height;
		image.header.stride = 96 * sizeof(uint16_t);
		image.data_size = sizeof(pixels);
		image.data = reinterpret_cast<const uint8_t *>(pixels.data());
	}
};
std::unique_ptr<World> world;
lv_obj_t *screen, *field, *status, *level_button, *tools[3];
sand::GravityControl gravity_control;
sand::LevelCalibration calibration;
bool level_loaded = false, leveling = false;
int64_t level_timeout = 0, level_notice_until = 0;
const char *level_notice = "";
bool active = false, sensor = false, touching = false;
int mode = 2, last_x = 0, last_y = 0, gravity_mode = 0;
float gx = 0, gy = 0;
int64_t next_frame = 0, last_sample = 0, last_shake = 0, deadline = 0;

void update_status(bool valid)
{
	const char *text[] = {valid ? "TILT" : "IMU OFF", "DOWN", "LEFT", "UP", "RIGHT"};
	const char *message = leveling ? "KEEP FLAT" : esp_timer_get_time() < level_notice_until ? level_notice : text[gravity_mode];
	if (std::strcmp(lv_label_get_text(status), message) == 0)
		return;
	lv_label_set_text(status, message);
	lv_obj_set_style_text_color(status, lv_color_hex(leveling ? 0xf0c879 : valid || gravity_mode ? 0x5af2bb : 0xf5a1a1), 0);
}

lv_obj_t *caption(lv_obj_t *parent, const char *text)
{
	auto *label = lv_label_create(parent);
	lv_label_set_text(label, text);
	lv_obj_set_style_text_font(label, &lv_font_montserrat_16, 0);
	lv_obj_set_style_text_color(label, lv_color_hex(0xe5edf7), 0);
	lv_obj_center(label);
	lv_obj_set_clickable(label, false);
	return label;
}

lv_obj_t *button(lv_obj_t *parent, const char *text, int x, int y, int width)
{
	auto *object = lv_button_create(parent);
	lv_obj_set_pos(object, x, y);
	lv_obj_set_size(object, width, 36);
	lv_obj_set_style_radius(object, 10, 0);
	lv_obj_set_style_pad_all(object, 0, 0);
	lv_obj_set_style_shadow_width(object, 0, 0);
	lv_obj_set_style_bg_color(object, lv_color_hex(0x182436), 0);
	caption(object, text);
	return object;
}

void draw(lv_event_t *event)
{
	if (!world)
		return;
	auto *layer = lv_event_get_layer(event);
	lv_area_t bounds;
	lv_obj_get_coords(field, &bounds);
	for (int y = 0; y < sand::Simulation::height; ++y)
		for (int x = 0; x < sand::Simulation::width; ++x) {
			const auto cell = world->cells[y * sand::Simulation::width + x];
			const unsigned rgb = cell == sand::Simulation::wall ? 0x53667c : colors[cell];
			world->pixels[y * 96 + x] = ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x07e0) | ((rgb >> 3) & 0x001f);
		}
	lv_draw_image_dsc_t image;
	lv_draw_image_dsc_init(&image);
	image.src = &world->image;
	image.scale_x = image.scale_y = cell_size * LV_SCALE_NONE;
	image.antialias = false;
	image.pivot = {0, 0};
	bounds.x2 = bounds.x1 + sand::Simulation::width - 1;
	bounds.y2 = bounds.y1 + sand::Simulation::height - 1;
	lv_draw_image(layer, &image, &bounds);
}

void touch(lv_event_t *event)
{
	const auto code = lv_event_get_code(event);
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		touching = false;
		return;
	}
	if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING)
		return;
	auto *input = lv_indev_active();
	if (!input || !world)
		return;
	lv_point_t point;
	lv_indev_get_point(input, &point);
	lv_area_t bounds;
	lv_obj_get_coords(field, &bounds);
	const int x = std::clamp<int>((point.x - bounds.x1) / cell_size, 0, sand::Simulation::width - 1);
	const int y = std::clamp<int>((point.y - bounds.y1) / cell_size, 0, sand::Simulation::height - 1);
	if (touching)
		world->stroke(last_x, last_y, x, y, mode);
	else
		world->brush(x, y, mode);
	last_x = x;
	last_y = y;
	touching = true;
	lv_obj_invalidate(field);
}

void select_tool(int selected)
{
	mode = selected;
	for (int i = 0; i < 3; ++i)
		lv_obj_set_style_bg_color(tools[i], lv_color_hex(i == mode ? 0x226f68 : 0x182436), 0);
}

void create()
{
	world.reset(new (std::nothrow) World);
	screen = lv_obj_create(nullptr);
	lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
	auto *root = safe_area::create(screen);
	level_button = button(root, "Level", 0, 0, 138);
	lv_obj_add_event_cb(level_button, [](lv_event_t *) {
		if (leveling) {
			leveling = false;
		} else if (sensor && last_sample && esp_timer_get_time() - last_sample < 500000) {
			leveling = true;
			calibration.reset();
			level_timeout = esp_timer_get_time() + 10000000;
			gravity_mode = 0;
			gx = gy = 0;
		}
		level_notice_until = 0;
		lv_label_set_text(lv_obj_get_child(level_button, 0), leveling ? "Cancel" : "Level");
		update_status(sensor && last_sample && esp_timer_get_time() - last_sample < 500000);
	}, LV_EVENT_CLICKED, nullptr);
	auto *gravity = button(root, "", 150, 0, 152);
	status = lv_obj_get_child(gravity, 0);
	lv_obj_add_event_cb(gravity, [](lv_event_t *) {
		if (leveling)
			return;
		level_notice_until = 0;
		gravity_mode = (gravity_mode + 1) % 5;
		update_status(sensor && esp_timer_get_time() - last_sample < 500000);
	}, LV_EVENT_CLICKED, nullptr);
	auto *reset = button(root, "Reset", 318, 0, 120);
	lv_obj_add_event_cb(reset, [](lv_event_t *) {
		if (world) {
			world->reset();
			lv_obj_invalidate(field);
		}
	}, LV_EVENT_CLICKED, nullptr);
	field = lv_obj_create(root);
	lv_obj_remove_style_all(field);
	lv_obj_set_pos(field, 0, 44);
	lv_obj_set_size(field, sand::Simulation::width * cell_size, sand::Simulation::height * cell_size);
	lv_obj_set_style_bg_color(field, lv_color_hex(colors[0]), 0);
	lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(field, false);
	lv_obj_set_clickable(field, true);
	lv_obj_add_event_cb(field, draw, LV_EVENT_DRAW_MAIN, nullptr);
	lv_obj_add_event_cb(field, touch, LV_EVENT_ALL, nullptr);
	const char *names[] = {"Draw", "Erase", "Stir"};
	for (int i = 0; i < 3; ++i) {
		tools[i] = button(root, names[i], i * 150, 400, 138);
		lv_obj_add_event_cb(tools[i], [](lv_event_t *event) {
			select_tool(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))));
		}, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
	}
	select_tool(2);
	if (!world) {
		auto *error = caption(field, "Not enough memory");
		lv_obj_center(error);
	}
}
}

void start()
{
	if (!screen)
		create();
	if (!level_loaded) {
		sand_motion::Gravity level{};
		if (sand_motion::load_level(level))
			gravity_control.set_level(level);
		level_loaded = true;
	}
	gravity_control.reset();
	active = true;
	deadline = 0;
	touching = false;
	gx = gy = 0;
	next_frame = last_sample = 0;
	last_shake = esp_timer_get_time();
	sensor = world && sand_motion::start();
	update_status(sensor);
	lv_screen_load(screen);
}

void pause()
{
	active = touching = leveling = false;
	level_notice_until = 0;
	if (level_button)
		lv_label_set_text(lv_obj_get_child(level_button, 0), "Level");
	deadline = esp_timer_get_time() + 60000000;
	sand_motion::stop();
	sensor = false;
}

void destroy()
{
	// Paused apps have released the shared IMU; another app may own it now.
	if (sensor)
		sand_motion::stop();
	if (screen)
		lv_obj_delete(screen);
	screen = field = status = level_button = nullptr;
	if (world)
		lv_image_cache_drop(&world->image);
	world.reset();
	active = touching = sensor = leveling = false;
	level_notice_until = 0;
	gravity_mode = 0;
	deadline = 0;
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
	if (!world || now < next_frame)
		return;
	next_frame = now + 40000; // 25 Hz; no catch-up burst after a slow display frame.
	sand_motion::Sample sample{};
	const bool fresh = sensor && sand_motion::read(sample);
	esp_lv_adapter_lock(-1);
	if (fresh) {
		last_sample = now;
		const auto gravity = gravity_control.update(sample);
		gx = gravity.x;
		gy = gravity.y;
	}
	const bool valid = sensor && last_sample && now - last_sample < 500000;
	if (!valid)
		gravity_control.reset();
	if (leveling) {
		sand_motion::Gravity level{};
		if (fresh && calibration.add(sample, level)) {
			gravity_control.set_level(level);
			gx = gy = 0;
			level_notice = sand_motion::save_level(level) ? "LEVEL SET" : "LEVEL RAM";
			level_notice_until = now + 2000000;
			leveling = false;
		} else if (now >= level_timeout) {
			level_notice = "TRY LEVEL";
			level_notice_until = now + 2000000;
			leveling = false;
		}
		if (!leveling)
			lv_label_set_text(lv_obj_get_child(level_button, 0), "Level");
		update_status(valid);
		esp_lv_adapter_unlock();
		return; // Keep sand still while measuring the neutral plane.
	}
	update_status(valid);
	bool changed = false;
	if (fresh && std::sqrt(sample.x * sample.x + sample.y * sample.y + sample.z * sample.z) > 2.2f
		&& now - last_shake > 1200000) {
		world->shuffle();
		last_shake = now;
		changed = true;
	}
	const float directions[][2] = {{valid ? gx : 0, valid ? gy : 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 0}};
	for (int i = 0; i < 2; ++i)
		changed |= world->step(directions[gravity_mode][0], directions[gravity_mode][1]);
	if (changed)
		lv_obj_invalidate(field);
	esp_lv_adapter_unlock();
}
}
