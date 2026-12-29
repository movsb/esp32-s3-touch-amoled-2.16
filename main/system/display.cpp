#include "display.hpp"
#include "bsp/esp-bsp.h"
#include "bsp/touch.h"
#include "esp_log.h"

namespace display {
namespace {
void round_area(lv_event_t *event)
{
	auto *area = static_cast<lv_area_t *>(lv_event_get_param(event));
	area->x1 &= ~1;
	area->y1 &= ~1;
	area->x2 |= 1;
	area->y2 |= 1;
}
} // namespace

bool start()
{
	esp_lv_adapter_config_t adapter{};
	adapter.task_stack_size = ESP_LV_ADAPTER_DEFAULT_STACK_SIZE;
	adapter.task_priority = ESP_LV_ADAPTER_DEFAULT_TASK_PRIORITY;
	adapter.task_core_id = ESP_LV_ADAPTER_DEFAULT_TASK_CORE_ID;
	adapter.tick_period_ms = ESP_LV_ADAPTER_DEFAULT_TICK_PERIOD_MS;
	adapter.task_min_delay_ms = ESP_LV_ADAPTER_DEFAULT_TASK_MIN_DELAY_MS;
	adapter.task_max_delay_ms = ESP_LV_ADAPTER_DEFAULT_TASK_MAX_DELAY_MS;
	if (esp_lv_adapter_init(&adapter) != ESP_OK)
		return false;
	esp_lcd_panel_handle_t panel = nullptr;
	esp_lcd_panel_io_handle_t io = nullptr;
	bsp_display_config_t hardware{};
	// Three SPI transactions may each own an internal DMA bounce allocation.
	// Keep each block below 8 KiB so full-screen app switches still fit after
	// microphone, monitor and network tasks have reserved internal RAM.
	hardware.max_transfer_sz = BSP_LCD_H_RES * 8 * BSP_LCD_BITS_PER_PIXEL / 8;
	if (bsp_display_new(&hardware, &panel, &io) != ESP_OK)
		return false;

	esp_lv_adapter_display_config_t config{};
	config.panel = panel;
	config.panel_io = io;
	config.profile.interface = ESP_LV_ADAPTER_PANEL_IF_OTHER;
	config.profile.rotation = ESP_LV_ADAPTER_ROTATE_0;
	config.profile.hor_res = BSP_LCD_H_RES;
	config.profile.ver_res = BSP_LCD_V_RES;
	// Fit an entire dirty rectangle in one draw buffer, rather than 50-row strips.
	// Keep PARTIAL mode: full-size buffers need not force full-screen transfers.
	config.profile.buffer_height = BSP_LCD_V_RES;
	config.profile.use_psram = true;
	config.profile.require_double_buffer = true;
	// LCD_TE ends at a test pad on the board schematic, without an MCU GPIO.
	config.tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE;
	config.te_sync.gpio_num = -1;
	auto *screen = esp_lv_adapter_register_display(&config);
	if (!screen)
		return false;
	lv_display_add_event_cb(screen, round_area, LV_EVENT_INVALIDATE_AREA, nullptr);
	lv_timer_set_period(lv_display_get_refr_timer(screen), 20);

	bsp_display_cfg_t touch_config{};
	touch_config.touch_flags.swap_xy = 1;
	touch_config.touch_flags.mirror_y = 1;
	esp_lcd_touch_handle_t touch = nullptr;
	if (bsp_touch_new(&touch_config, &touch) != ESP_OK)
		return false;
	esp_lv_adapter_touch_config_t input{};
	input.disp = screen;
	input.handle = touch;
	input.scale.x = 1;
	input.scale.y = 1;
	input.multi_touch.mode = ESP_LV_ADAPTER_TOUCH_MODE_MULTI_CONTROL;
	input.multi_touch.pointers = 5;
	if (!esp_lv_adapter_register_touch(&input))
		return false;
	// Program brightness before the LVGL worker can submit SPI transactions.
	if (bsp_display_brightness_init() != ESP_OK || bsp_display_brightness_set(80) != ESP_OK
		|| esp_lv_adapter_start() != ESP_OK)
		return false;
	ESP_LOGI("display", "480-row double buffers, partial refresh, 20 ms period; no wired TE");
	return true;
}
} // namespace display
