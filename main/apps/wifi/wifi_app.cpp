#include "wifi_app.hpp"
#include "safe_area.hpp"
#include "scanner.hpp"
#include "survey.hpp"
#include "lvgl.h"
#include <cstdio>
#include <cstring>
#include <string>

namespace wifi_app {
namespace {
lv_obj_t *screen, *content, *selector, *reading, *grade, *stats, *info, *points, *graph;
lv_chart_series_t *series;
wifi_scanner::Result nearby;
wifi_scanner::AccessPoint target;
wifi_survey::Survey survey;
bool ready = false, measuring = false, markable = false;
unsigned point_count = 0;
std::string marks;

lv_obj_t *label(const char *text, int y, const lv_font_t *font, unsigned color = 0xe5edf7)
{
	auto *obj = lv_label_create(content);
	lv_label_set_text(obj, text);
	lv_obj_set_width(obj, safe_area::bounds(lv_obj_get_display(screen)).size);
	lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_font(obj, font, 0);
	lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
	lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, y);
	return obj;
}

void clear_measurements()
{
	survey = {};
	markable = false;
	point_count = 0;
	marks.clear();
	lv_label_set_text(points, "Walk to a spot, then tap Mark");
	lv_label_set_text(reading, "-- dBm");
	lv_label_set_text(grade, "Waiting for target...");
	lv_label_set_text(stats, "Min --   Avg --   Max --\nMissed 0 / 0 scans");
	lv_chart_set_all_value(graph, series, LV_CHART_POINT_NONE);
}

void choose(lv_event_t *)
{
	const unsigned selected = lv_dropdown_get_selected(selector);
	if (!selected || selected > nearby.count)
		return;
	target = nearby.nearby[selected - 1];
	measuring = true;
	lv_obj_set_hidden(selector, true);
	clear_measurements();
	char text[150];
	const auto &b = target.bssid;
	std::snprintf(text, sizeof text, "%.32s / CH %u\n%02X:%02X:%02X:%02X:%02X:%02X", target.ssid[0] ? target.ssid : "Hidden network",
		target.channel, b[0], b[1], b[2], b[3], b[4], b[5]);
	lv_label_set_text(info, text);
}

void button(const char *text, int column, lv_event_cb_t callback)
{
	auto *obj = lv_button_create(content);
	const int side = safe_area::bounds(lv_obj_get_display(screen)).size;
	const int width = (side - 2 * 12) / 3;
	lv_obj_set_size(obj, width, 42);
	lv_obj_set_style_shadow_width(obj, 0, 0);
	lv_obj_align(obj, LV_ALIGN_BOTTOM_MID, column * (side - width) / 2, 0);
	lv_obj_set_style_bg_color(obj, lv_color_hex(0x167c77), 0);
	auto *caption = lv_label_create(obj);
	lv_label_set_text(caption, text);
	lv_obj_center(caption);
	lv_obj_add_event_cb(obj, callback, LV_EVENT_CLICKED, nullptr);
}
}

void start()
{
	ready = wifi_scanner::start();
	screen = lv_obj_create(nullptr);
	lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
	lv_obj_set_style_text_color(screen, lv_color_hex(0xe5edf7), 0);
	lv_obj_set_scrollable(screen, false);
	content = safe_area::create(screen);
	info = label(ready ? "2.4 GHz / Scanning nearby WiFi..." : "WiFi unavailable / Reopen to retry", 0, &lv_font_montserrat_14);
	selector = lv_dropdown_create(content);
	lv_obj_set_size(selector, safe_area::bounds(lv_obj_get_display(screen)).size, 40);
	lv_obj_align(selector, LV_ALIGN_TOP_MID, 0, 42);
	lv_dropdown_set_options(selector, "Scanning...");
	safe_area::constrain_dropdown(selector);
	lv_obj_add_state(selector, LV_STATE_DISABLED);
	lv_obj_add_event_cb(selector, choose, LV_EVENT_VALUE_CHANGED, nullptr);
	reading = label("-- dBm", 104, &lv_font_montserrat_40);
	grade = label("Choose a WiFi to begin", 158, &lv_font_montserrat_16, 0x49d6b3);
	stats = label("No password needed", 188, &lv_font_montserrat_14);
	graph = lv_chart_create(content);
	lv_obj_set_size(graph, safe_area::bounds(lv_obj_get_display(screen)).size, 104);
	lv_obj_set_style_pad_all(graph, 0, 0);
	lv_obj_align(graph, LV_ALIGN_TOP_MID, 0, 236);
	lv_obj_set_style_bg_color(graph, lv_color_hex(0x101923), 0);
	lv_obj_set_style_border_width(graph, 0, 0);
	lv_obj_set_style_size(graph, 0, 0, LV_PART_INDICATOR);
	lv_chart_set_type(graph, LV_CHART_TYPE_LINE);
	lv_chart_set_range(graph, LV_CHART_AXIS_PRIMARY_Y, -100, -20);
	lv_chart_set_point_count(graph, 60);
	lv_chart_set_div_line_count(graph, 3, 0);
	series = lv_chart_add_series(graph, lv_color_hex(0x49d6b3), LV_CHART_AXIS_PRIMARY_Y);
	lv_chart_set_all_value(graph, series, LV_CHART_POINT_NONE);
	points = label("Signal history / Last 60 scans", 352, &lv_font_montserrat_14);
	button("Choose", -1, [](lv_event_t *) {
		measuring = false;
		lv_obj_set_hidden(selector, false);
		lv_label_set_text(info, "2.4 GHz / Choose a router (BSSID)");
		lv_label_set_text(grade, "Choose a WiFi to begin");
	});
	button("Mark", 0, [](lv_event_t *) {
		if (!measuring || !markable)
			return;
		char text[64];
		if (survey.latest == wifi_survey::missing)
			std::snprintf(text, sizeof text, "P%u: NO SIGNAL", ++point_count);
		else
			std::snprintf(text, sizeof text, "P%u: %d dBm", ++point_count, survey.latest);
		if (point_count % 3 == 1)
			marks.clear();
		if (!marks.empty())
			marks += "   ";
		marks += text;
		lv_label_set_text(points, marks.c_str());
	});
	button("Reset", 1, [](lv_event_t *) {
		if (measuring)
			clear_measurements();
	});
	lv_screen_load(screen);
}

void poll()
{
	if (!ready)
		return;
	wifi_scanner::Result result;
	if (!wifi_scanner::poll(result, measuring ? &target : nullptr))
		return;
	if (!result.ok) {
		lv_label_set_text(grade, "Scan failed / Retrying...");
		// Failed scans are not evidence of a coverage dead zone.
		markable = false;
		lv_label_set_text(reading, "-- dBm");
		return;
	}
	if (!measuring) {
		if (lv_dropdown_is_open(selector))
			return;
		nearby = result;
		std::string options = "Select WiFi...";
		for (unsigned i = 0; i < nearby.count; ++i) {
			options += '\n';
			char name[33];
			std::memcpy(name, nearby.nearby[i].ssid, sizeof name);
			for (char &c : name)
				if (static_cast<unsigned char>(c) < 32 && c)
					c = ' ';
			const auto &ap = nearby.nearby[i];
			char row[100];
			std::snprintf(row, sizeof row, "%.20s  %d  CH%u  %02X%02X%02X", name[0] ? name : "Hidden", ap.rssi,
				ap.channel, ap.bssid[3], ap.bssid[4], ap.bssid[5]);
			options += row;
		}
		lv_dropdown_set_options(selector, !nearby.count ? "No networks / Scanning..." : options.c_str());
		if (nearby.count)
			lv_obj_remove_state(selector, LV_STATE_DISABLED);
		else
			lv_obj_add_state(selector, LV_STATE_DISABLED);
		return;
	}
	markable = true;
	survey.add(result.target_rssi);
	const int rssi = survey.latest;
	char text[150];
	if (rssi == wifi_survey::missing)
		lv_label_set_text(reading, "-- dBm");
	else {
		std::snprintf(text, sizeof text, "%d dBm", rssi);
		lv_label_set_text(reading, text);
	}
	lv_label_set_text(grade, wifi_survey::quality(rssi));
	const auto color = lv_color_hex(rssi == wifi_survey::missing || rssi < -75 ? 0xff6b6b : rssi < -67 ? 0xffca65 : 0x49d6b3);
	lv_obj_set_style_text_color(grade, color, 0);
	if (survey.seen)
		std::snprintf(text, sizeof text, "Min %d   Avg %d   Max %d dBm\nMissed %u / %u scans", survey.weakest, survey.average(), survey.strongest, survey.lost, survey.count);
	else
		std::snprintf(text, sizeof text, "Min --   Avg --   Max --\nMissed %u / %u scans", survey.lost, survey.count);
	lv_label_set_text(stats, text);
	lv_chart_set_next_value(graph, series, rssi == wifi_survey::missing ? LV_CHART_POINT_NONE : std::clamp(rssi, -100, -20));
}

void stop()
{
	wifi_scanner::stop();
	if (screen)
		lv_obj_delete(screen);
	screen = nullptr;
	ready = measuring = false;
	nearby = {};
}
}
