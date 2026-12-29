#include "launcher.hpp"
#include "safe_area.hpp"
#include "screen_calibration.hpp"
#include "lvgl.h"
#include "audio.hpp"
#include "codex_app.hpp"
#include "meter_ui.hpp"
#include "ui.hpp"
#include "wifi_app.hpp"
#include "sand_app.hpp"
#include "hourglass_app.hpp"
#include "nes_app.hpp"
#include "snake_app.hpp"
#include "bsp/esp-bsp.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include <atomic>
#include <algorithm>
#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_heap_caps.h"
#endif

namespace launcher {
namespace {
enum App { home, codex, fft, dial, bars, wifi, calibration, sandbox, hourglass, nes, snake };
bool is_audio(App app) { return app >= fft && app <= bars; }
std::atomic<int> requested{home};
EventGroupHandle_t events;
constexpr EventBits_t codex_running = BIT0;
constexpr EventBits_t codex_stop = BIT1;
constexpr int64_t background_lifetime = 60000000;
int64_t codex_deadline = 0;
int64_t audio_deadline = 0;
bool codex_reaping = false;
lv_obj_t *desktop;
lv_obj_t *desktop_content;
lv_obj_t *home_hint;
bool wifi_pending_notice = false;
lv_obj_t *audio_screen;
lv_obj_t *notice;
App current = home;
bool audio_ready = false;
bool audio_attempted = false;
bool pmic_ok = false;
int raw_button = 1;
int stable_button = 1;
int64_t changed_at = 0;

lv_obj_t *label(lv_obj_t *parent, const char *text, int y, const lv_font_t *font, unsigned color)
{
	auto *obj = lv_label_create(parent);
	lv_label_set_text(obj, text);
	lv_obj_set_style_text_font(obj, font, 0);
	lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
	lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, y);
	return obj;
}

void switch_to(App next)
{
	if (next == current)
		return;
	if (next == wifi && (current == codex || codex_deadline || codex_reaping)) {
		// The scanner owns the driver exclusively; allow in-flight HTTP to finish.
		if (current != home)
			switch_to(home);
		if (!codex_reaping) {
			codex_app::request_stop();
			codex_deadline = 0;
			codex_reaping = true;
		}
		return;
	}
	if (next == codex) {
		if (codex_reaping)
			return; // Finish the safe shutdown, then honor the pending launch next poll.
		xEventGroupClearBits(events, codex_stop);
		if (current == wifi) {
			esp_lv_adapter_lock(-1);
			lv_screen_load(desktop);
			wifi_app::stop();
			current = home;
			esp_lv_adapter_unlock();
		}
		if (!codex_app::start()) {
			requested.store(home);
			return;
		}
	}
	const auto now = esp_timer_get_time();
	if (current == codex)
		codex_deadline = now + background_lifetime;
	if (is_audio(current) && !is_audio(next))
		audio_deadline = now + background_lifetime;
	if (next == codex)
		codex_deadline = 0;
	if (is_audio(next))
		audio_deadline = 0;
	// Clear the gate first: no new Codex operation starts after leaving it.
	xEventGroupClearBits(events, codex_running);
	if (is_audio(current) && audio_ready)
		audio::set_active(false);
	// Microphone and speaker share the BSP I2S clock. Close playback before capture opens.
	if (current == nes) {
		esp_lv_adapter_lock(-1);
		nes_app::pause();
		esp_lv_adapter_unlock();
	}
	if (is_audio(next) && !audio_attempted) {
		audio_attempted = true;
		audio_ready = audio::start();
		if (audio_ready)
			audio::set_active(false);
	}
	esp_lv_adapter_lock(-1);
	if (current == wifi) {
		lv_screen_load(desktop);
		wifi_app::stop();
	}
	if (current == sandbox)
		sand_app::pause();
	if (current == hourglass)
		hourglass_app::pause();
	if (current == snake)
		snake_app::pause();
	if (current == calibration) {
		lv_screen_load(desktop);
		screen_calibration::stop();
	}
	ui::activate(false);
	if (audio_screen)
		meter_ui::activate(false);
	if (next == home) {
		lv_screen_load(desktop);
	} else if (next == codex) {
		ui::activate(true);
	} else if (next == wifi) {
		wifi_app::start();
	} else if (next == hourglass) {
		hourglass_app::start();
	} else if (next == snake) {
		snake_app::start();
	} else if (next == nes) {
		nes_app::start();
	} else if (next == sandbox) {
		sand_app::start();
	} else if (next == calibration) {
		screen_calibration::start();
	} else {
		if (!audio_screen) {
			audio_screen = lv_obj_create(nullptr);
			lv_screen_load(audio_screen);
			// start() takes the recursive adapter lock itself.
			meter_ui::start(audio_ready, pmic_ok);
		} else {
			lv_screen_load(audio_screen);
		}
		meter_ui::activate(true, next - fft);
	}
#ifdef ESP_PLATFORM
	ESP_LOGI("launcher", "screen %d -> %d, active=%p, DMA largest=%u", current, next,
		static_cast<void *>(lv_screen_active()), static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)));
#endif
	current = next;
	esp_lv_adapter_unlock();
	if (is_audio(next) && audio_ready)
		audio::set_active(true);
	if (next == codex)
		xEventGroupSetBits(events, codex_running);
}
} // namespace

bool start(bool power_ok)
{
	pmic_ok = power_ok;
	events = xEventGroupCreate();
	if (!events)
		return false;
	gpio_config_t button{};
	button.pin_bit_mask = 1ULL << GPIO_NUM_18;
	button.mode = GPIO_MODE_INPUT;
	button.pull_up_en = GPIO_PULLUP_ENABLE;
	button.intr_type = GPIO_INTR_DISABLE;
	if (gpio_config(&button) != ESP_OK)
		return false;
	raw_button = stable_button = gpio_get_level(GPIO_NUM_18);
	esp_lv_adapter_lock(-1);
	desktop = lv_obj_create(nullptr);
	lv_obj_set_style_bg_color(desktop, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(desktop, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(desktop, false);
	lv_obj_set_style_pad_all(desktop, 0, 0);
	desktop_content = safe_area::create(desktop);
	home_hint = label(desktop_content, "", 420, &lv_font_montserrat_16, 0xb6c9df);
	lv_obj_align(home_hint, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_hidden(home_hint, true);
	struct Entry {
		App app;
		const char *name;
		const char *symbol;
		unsigned color;
	};
	constexpr Entry apps[] = {
		{codex, "Codex", LV_SYMBOL_CHARGE, 0x28ac83},
		{fft, "Spectrum", LV_SYMBOL_AUDIO, 0x6661db},
		{dial, "VU Dial", LV_SYMBOL_VOLUME_MAX, 0xd29543},
		{bars, "VU Bars", LV_SYMBOL_BARS, 0x278db3},
		{wifi, "WiFi Test", LV_SYMBOL_WIFI, 0x167c77},
		{calibration, "Screen Test", LV_SYMBOL_PLUS, 0x68798c},
		{sandbox, "Sand", LV_SYMBOL_SHUFFLE, 0x396ea8},
		{hourglass, "Hourglass", LV_SYMBOL_REFRESH, 0x9a723b},
		{nes, "FC", LV_SYMBOL_PLAY, 0xb33e59},
		{snake, "Snake", LV_SYMBOL_RIGHT, 0x397c62},
	};
	constexpr int icon_size = 82;
	constexpr int icon_radius = 23;
	constexpr int caption_width = 104;
	constexpr int minimum_gap = caption_width - icon_size;
	constexpr int row_pitch = 140;
	const int width = safe_area::bounds(lv_obj_get_display(desktop)).size;
	const int columns = std::max(1, (width + minimum_gap) / (icon_size + minimum_gap));
	int slot = 0;
	for (const auto &app : apps) {
		const int column = slot % columns;
		const int row = slot / columns;
		const int x = columns == 1 ? 0 : column * (width - icon_size) / (columns - 1);
		const int y = row * row_pitch;
		auto *icon = lv_button_create(desktop_content);
		lv_obj_set_size(icon, icon_size, icon_size);
		lv_obj_set_pos(icon, x, y);
		lv_obj_set_style_radius(icon, icon_radius, 0);
		lv_obj_set_style_pad_all(icon, 0, 0);
		lv_obj_set_style_bg_color(icon, lv_color_hex(app.color), 0);
		lv_obj_set_style_shadow_width(icon, 0, 0);
		auto *symbol = label(icon, app.symbol, 0, &lv_font_montserrat_26, 0xffffff);
		lv_obj_center(symbol);
		lv_obj_set_clickable(symbol, false);
		lv_obj_add_event_cb(icon, [](lv_event_t *event) {
			requested.store(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))));
		}, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(app.app)));
		auto *caption = label(desktop_content, app.name, y + icon_size + 8, &lv_font_montserrat_16, 0xe5edf7);
		const int center = x + icon_size / 2;
		const int label_width = std::min(caption_width, 2 * std::min(center, width - center));
		lv_obj_set_width(caption, label_width);
		lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_align(caption, LV_ALIGN_TOP_LEFT, x - (label_width - icon_size) / 2, y + icon_size + 8);
		++slot;
	}
	lv_screen_load(desktop);
	esp_lv_adapter_unlock();
#ifdef AURORA_FC_SELF_TEST
	requested.store(nes);
#endif
	return true;
}

void poll()
{
	sand_app::poll();
	hourglass_app::poll();
	nes_app::poll();
	snake_app::poll();
	const auto cleanup_time = esp_timer_get_time();
	if (codex_deadline && cleanup_time >= codex_deadline && current != codex) {
		codex_app::request_stop();
		codex_deadline = 0;
		codex_reaping = true;
	}
	if (codex_reaping && codex_app::reap()) {
		esp_lv_adapter_lock(-1);
		ui::destroy();
		esp_lv_adapter_unlock();
		codex_reaping = false;
#ifdef ESP_PLATFORM
		ESP_LOGI("launcher", "Codex reclaimed, internal free=%u", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
#endif
	}
	if (audio_deadline && cleanup_time >= audio_deadline && !is_audio(current)) {
		audio::stop();
		esp_lv_adapter_lock(-1);
		meter_ui::destroy();
		if (audio_screen)
			lv_obj_delete(audio_screen);
		audio_screen = nullptr;
		esp_lv_adapter_unlock();
		audio_ready = audio_attempted = false;
		audio_deadline = 0;
#ifdef ESP_PLATFORM
		ESP_LOGI("launcher", "Audio reclaimed after 60s in background, internal free=%u", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
#endif
	}

#ifdef AURORA_DISPLAY_SELF_TEST
	// Explicit hardware regression: leave apps paused for a real minute, then reopen.
	static int last_test_app = -1;
	const auto seconds = esp_timer_get_time() / 1000000;
	if (seconds < 94) {
		const App target = seconds < 3 ? home : seconds < 8 ? codex : seconds < 12 ? fft
			: seconds < 15 ? dial : seconds < 18 ? bars : seconds < 80 ? home
			: seconds < 84 ? codex : seconds < 88 ? fft : home;
		if (target != last_test_app) {
			last_test_app = target;
			requested.store(target);
		}
	}
#endif
	const int level = gpio_get_level(GPIO_NUM_18);
	const auto now = esp_timer_get_time();
	if (level != raw_button) {
		raw_button = level;
		changed_at = now;
	}
	if (level != stable_button && now - changed_at >= 35000) {
		stable_button = level;
		if (!level)
			requested.store(home);
	}
	switch_to(static_cast<App>(requested.load()));
	const bool preparing_wifi = requested.load() == wifi && codex_reaping;
	if (preparing_wifi != wifi_pending_notice) {
		esp_lv_adapter_lock(-1);
		lv_label_set_text(home_hint, preparing_wifi ? "Preparing WiFi..." : "");
		lv_obj_set_hidden(home_hint, !preparing_wifi);
		esp_lv_adapter_unlock();
		wifi_pending_notice = preparing_wifi;
	}
	if (current == wifi) {
		esp_lv_adapter_lock(-1);
		wifi_app::poll();
		esp_lv_adapter_unlock();
	}
}

bool codex_active()
{
	return events && (xEventGroupGetBits(events) & codex_running);
}

bool wait_codex()
{
	const auto bits = xEventGroupWaitBits(events, codex_running | codex_stop, pdFALSE, pdFALSE, portMAX_DELAY);
	return !(bits & codex_stop);
}

bool codex_stopping()
{
	return events && (xEventGroupGetBits(events) & codex_stop);
}

void cancel_codex()
{
	xEventGroupSetBits(events, codex_stop);
}

void power_message(bool still_powered)
{
	esp_lv_adapter_lock(-1);
	if (notice)
		lv_obj_delete(notice);
	notice = label(lv_layer_top(), still_powered ? "Still powered / Check USB" : "Power off / Press PWR to start", 220, &lv_font_montserrat_20, 0xffffff);
	lv_obj_set_style_bg_color(notice, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(notice, LV_OPA_COVER, 0);
	lv_obj_set_style_pad_all(notice, 0, 0);
	const auto area = safe_area::bounds(lv_obj_get_display(notice));
	lv_obj_set_width(notice, area.size);
	lv_obj_set_style_text_align(notice, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(notice, LV_ALIGN_TOP_MID, 0, area.y + area.size / 2 - 12);
	if (still_powered) {
		auto *timer = lv_timer_create([](lv_timer_t *) {
			lv_obj_delete(notice);
			notice = nullptr;
		}, 3000, nullptr);
		lv_timer_set_repeat_count(timer, 1);
	}
	esp_lv_adapter_unlock();
}
} // namespace launcher
