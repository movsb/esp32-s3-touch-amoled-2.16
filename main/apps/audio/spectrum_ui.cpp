#include "spectrum_ui.hpp"
#include "safe_area.hpp"
#include "palette.hpp"
#include <algorithm>
#include <cmath>

namespace spectrum_ui {
namespace {
constexpr int chart_height = 252;
constexpr unsigned muted = 0x858b92;
lv_obj_t *root;
lv_obj_t *bars[spectrum::band_count]{};
lv_obj_t *tracks[spectrum::band_count]{};
lv_obj_t *categories[3]{};
lv_obj_t *legend;
meter::Ballistics dynamics[spectrum::band_count];

lv_obj_t *label(const char *text, int x, int y, int width = 40)
{
	auto *object = lv_label_create(root);
	lv_obj_set_style_text_font(object, &lv_font_montserrat_12, 0);
	lv_obj_set_style_text_color(object, lv_color_hex(muted), 0);
	lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_width(object, width);
	lv_label_set_text(object, text);
	lv_obj_set_pos(object, x, y);
	return object;
}

lv_obj_t *rectangle(lv_obj_t *parent, int x, int y, int width, int height, unsigned color)
{
	auto *object = lv_obj_create(parent);
	lv_obj_remove_style_all(object);
	lv_obj_set_pos(object, x, y);
	lv_obj_set_size(object, width, height);
	lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
	lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
	lv_obj_set_clickable(object, false);
	lv_obj_set_scrollable(object, false);
	return object;
}
} // namespace

void reset()
{
	root = legend = nullptr;
	std::fill(std::begin(bars), std::end(bars), nullptr);
	std::fill(std::begin(tracks), std::end(tracks), nullptr);
	std::fill(std::begin(categories), std::end(categories), nullptr);
	for (auto &value : dynamics)
		value = {};
}

void create(lv_obj_t *parent)
{
	root = lv_obj_create(parent);
	lv_obj_remove_style_all(root);
	lv_obj_set_pos(root, 0, 40);
	const int width = safe_area::bounds(lv_obj_get_display(parent)).size;
	lv_obj_set_size(root, width, 340);
	lv_obj_set_clickable(root, false);
	lv_obj_set_scrollable(root, false);
	categories[0] = label("LOW", 63, 0, 72);
	categories[1] = label("MID", 201, 0, 72);
	categories[2] = label("HIGH", 339, 0, 72);
	const char *levels[] = {"0", "-12", "-24", "-36", "-48"};
	for (int i = 0; i < 5; ++i) {
		const int y = 32 + i * chart_height / 4;
		rectangle(root, 32, y, width - 32, 1, 0x202932);
		label(levels[i], 0, y - 6, 30);
	}
	for (size_t i = 0; i < spectrum::band_count; ++i) {
		const int plot_width = width - 40;
		const int band_width = plot_width / spectrum::band_count - 5;
		auto *track = rectangle(root, 40 + i * plot_width / spectrum::band_count, 32, band_width, chart_height, 0x131c24);
		tracks[i] = track;
		lv_obj_set_style_radius(track, 3, 0);
		bars[i] = rectangle(track, 0, chart_height - 1, band_width, 1, 0x67e8c2);
		lv_obj_set_style_radius(bars[i], 3, 0);
		lv_obj_set_hidden(bars[i], true);
	}
	const char *frequencies[] = {"32", "125", "500", "2k", "8k"};
	for (int i = 0; i < 5; ++i)
		label(frequencies[i], 20 + i * (width - 60) / 4, 294);
	legend = label("GOLD   /   16 BANDS", (width - 260) / 2, 320, 260);
	show(false);
}

void show(bool visible)
{
	lv_obj_set_hidden(root, !visible);
}

void theme(size_t index)
{
	const auto &selected = palette::themes[index % palette::themes.size()];
	const auto background = lv_color_hex(0x080c10);
	for (size_t i = 0; i < spectrum::band_count; ++i) {
		// Interpolate four color stops across frequency, then mix a neighboring
		// hue down each column for a soft two-dimensional gradient.
		const unsigned position = i * (selected.colors.size() - 1) * 255 / (spectrum::band_count - 1);
		const unsigned segment = std::min<unsigned>(position / 255, selected.colors.size() - 2);
		const unsigned blend = position - segment * 255;
		const auto next = lv_color_hex(selected.colors[segment + 1]);
		const auto tint = lv_color_mix(next, lv_color_hex(selected.colors[segment]), blend);
		const auto base = lv_color_mix(next, tint, 70);
		lv_obj_set_style_bg_color(bars[i], tint, 0);
		lv_obj_set_style_bg_grad_color(bars[i], lv_color_mix(base, background, 140), 0);
		lv_obj_set_style_bg_grad_dir(bars[i], LV_GRAD_DIR_VER, 0);
		lv_obj_set_style_bg_color(tracks[i], lv_color_mix(tint, background, 20), 0);
	}
	for (size_t i = 0; i < 3; ++i)
		lv_obj_set_style_text_color(categories[i], lv_color_mix(lv_color_hex(selected.colors[i * 3 / 2]), lv_color_hex(muted), 160), 0);
	lv_label_set_text_fmt(legend, "%s   /   16 BANDS", selected.name);
	lv_obj_set_style_text_color(legend, lv_color_hex(selected.accent), 0);
}

void update(const spectrum::Frame &frame, float gain, const meter::Response &response, float dt)
{
	for (size_t i = 0; i < spectrum::band_count; ++i) {
		meter::Frame input;
		input.rms = input.peak = frame.valid ? frame.levels[i] : meter::signal_floor_db;
		dynamics[i].update(input, gain, response, dt);
		const float level = std::clamp(dynamics[i].level, -48.0f, 0.0f);
		const int height = std::lround((level + 48) / 48 * chart_height);
		lv_obj_set_hidden(bars[i], height == 0);
		if (height > 0) {
			lv_obj_set_height(bars[i], height);
			lv_obj_set_y(bars[i], chart_height - height);
		}
	}
}
} // namespace spectrum_ui
