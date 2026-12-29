#include "snake_app.hpp"
#include "model.hpp"
#include "safe_area.hpp"
#include "bsp/esp-bsp.h"
#include "esp_timer.h"
#include "lvgl.h"

namespace snake_app {
namespace {
snake::Model model;
lv_obj_t *screen, *board, *status;
bool active = false;
int64_t deadline = 0;
constexpr int cell_size = 22;

lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, unsigned color)
{
	auto *object = lv_label_create(parent);
	lv_label_set_text(object, text);
	lv_obj_set_style_text_font(object, &lv_font_montserrat_16, 0);
	lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
	lv_obj_set_pos(object, x, y);
	lv_obj_set_clickable(object, false);
	return object;
}

void draw(lv_event_t *event)
{
	auto *layer = lv_event_get_layer(event);
	lv_area_t bounds;
	lv_obj_get_coords(board, &bounds);
	lv_draw_rect_dsc_t tile;
	lv_draw_rect_dsc_init(&tile);
	tile.bg_opa = LV_OPA_COVER;
	auto square = [&](snake::Cell cell, unsigned color, int inset) {
		tile.radius = inset ? 3 : 0;
		tile.bg_color = lv_color_hex(color);
		const int x = bounds.x1 + cell.x * cell_size, y = bounds.y1 + cell.y * cell_size;
		lv_area_t area{x + inset, y + inset, x + cell_size - inset - 1, y + cell_size - inset - 1};
		lv_draw_rect(layer, &tile, &area);
	};
	for (int y = 0; y < snake::Model::rows; ++y)
		for (int x = 0; x < snake::Model::columns; ++x)
			square({x, y}, (x + y) % 2 ? 0xb3c4c2 : 0xbdcecc, 0);
	for (int i = model.length() - 1; i >= 0; --i) {
		const unsigned gray = model.shade();
		square(model.segment(i), i ? 0x3c6965 : gray * 0x010101, 2);
		if (!i) {
			// A contrasting outline keeps the white head visible on the board.
			tile.bg_opa = LV_OPA_TRANSP;
			tile.border_width = 1;
			tile.border_color = lv_color_hex(0x253d3b);
			square(model.segment(0), gray * 0x010101, 2);
			tile.bg_opa = LV_OPA_COVER;
			tile.border_width = 0;
		}
	}
	if (model.phase() != snake::Phase::won)
		square(model.food(), 0xff2424, 3);
}

void refresh()
{
	if (model.phase() == snake::Phase::won)
		lv_label_set_text(status, "YOU WIN!  15 / 15");
	else if (model.phase() == snake::Phase::lost)
		lv_label_set_text_fmt(status, "GAME OVER  %d / 15", model.score());
	else
		lv_label_set_text_fmt(status, "BLACK > WHITE   %d / 15", model.score());
	lv_obj_invalidate(board);
}

lv_obj_t *button(lv_obj_t *root, const char *text, int x, int y, int width, int height)
{
	auto *object = lv_button_create(root);
	lv_obj_set_pos(object, x, y);
	lv_obj_set_size(object, width, height);
	lv_obj_set_style_bg_color(object, lv_color_hex(0x234c49), 0);
	lv_obj_set_style_radius(object, 12, 0);
	lv_obj_set_style_shadow_width(object, 0, 0);
	lv_obj_center(label(object, text, 0, 0, 0xffffff));
	return object;
}

void create()
{
	screen = lv_obj_create(nullptr);
	lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
	auto *root = safe_area::create(screen);
	label(root, "SNAKE", 21, 0, 0xffffff);
	status = label(root, "", 21, 27, 0xb9d8d2);
	auto *reset = button(root, "Reset", 335, 0, 82, 36);
	lv_obj_add_event_cb(reset, [](lv_event_t *) {
		if (!active) return;
		model.reset(static_cast<uint32_t>(esp_timer_get_time()));
		refresh();
	}, LV_EVENT_CLICKED, nullptr);
	board = lv_obj_create(root);
	lv_obj_remove_style_all(board);
	lv_obj_set_pos(board, 21, 54);
	lv_obj_set_size(board, cell_size * snake::Model::columns, cell_size * snake::Model::rows);
	lv_obj_set_clickable(board, false);
	lv_obj_set_scrollable(board, false);
	lv_obj_add_event_cb(board, draw, LV_EVENT_DRAW_MAIN, nullptr);
	constexpr const char *arrows[] = {LV_SYMBOL_UP, LV_SYMBOL_DOWN, LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT};
	for (int i = 0; i < 4; ++i) {
		auto *key = button(root, arrows[i], 21 + i * 102, 335, 90, 64);
		lv_obj_add_event_cb(key, [](lv_event_t *event) {
			if (!active) return;
			const auto direction = static_cast<snake::Direction>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
			model.step(direction);
			refresh();
		}, LV_EVENT_PRESSED, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
	}
	label(root, "One press, one step. Eat red to turn white.", 21, 416, 0x93aaa6);
	model.reset(static_cast<uint32_t>(esp_timer_get_time()));
	refresh();
}
}

void start()
{
	if (!screen)
		create();
	active = true;
	deadline = 0;
	lv_screen_load(screen);
}

void pause()
{
	active = false;
	deadline = esp_timer_get_time() + 60000000;
}

void poll()
{
	if (!active && deadline && esp_timer_get_time() >= deadline) {
		esp_lv_adapter_lock(-1);
		lv_obj_delete(screen);
		screen = board = status = nullptr;
		deadline = 0;
		esp_lv_adapter_unlock();
	}
}
}
