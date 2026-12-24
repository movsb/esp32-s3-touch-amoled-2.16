#include "power.hpp"
#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "network.hpp"
#include "ui.hpp"
#include "launcher.hpp"
#include <mutex>

namespace power {
namespace {
// Waveshare 2.16: PWR is wired to AXP2101 PWRON, no MCU IRQ pin.
// The PMIC latches short presses until acknowledged (write one to clear).
constexpr uint8_t chip_id = 0x03;
constexpr uint8_t common_config = 0x10;
constexpr uint8_t key_timing = 0x27;
constexpr uint8_t irq_enable = 0x41;
constexpr uint8_t irq_status = 0x49;
constexpr uint8_t short_press = 1u << 3;
i2c_master_dev_handle_t pmic;
std::mutex pmic_mutex;

bool read(uint8_t reg, uint8_t &value)
{
	return i2c_master_transmit_receive(pmic, &reg, 1, &value, 1, 100) == ESP_OK;
}

bool write(uint8_t reg, uint8_t value)
{
	const uint8_t data[] = {reg, value};
	return i2c_master_transmit(pmic, data, sizeof data, 100) == ESP_OK;
}

bool configure()
{
	auto bus = bsp_i2c_get_handle();
	if (!bus)
		return false;
	i2c_device_config_t cfg{};
	cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
	cfg.device_address = 0x34;
	cfg.scl_speed_hz = 100000;
	if (i2c_master_bus_add_device(bus, &cfg, &pmic) != ESP_OK)
		return false;
	uint8_t id, timing, mask;
	// Select 128 ms for power-on. Leave the long-press hardware action intact.
	return read(chip_id, id) && id == 0x4a
		&& read(key_timing, timing) && write(key_timing, timing & 0xfc)
		&& read(irq_enable, mask) && write(irq_enable, mask | short_press)
		&& write(irq_status, short_press);
}

void check_button()
{
	uint8_t flags, config;
	{
		std::lock_guard pmic_guard(pmic_mutex);
		if (!pmic || !read(irq_status, flags) || !(flags & short_press))
			return;
		if (!read(common_config, config) || !write(irq_status, short_press))
			return;
	}
	// Serialize shutdown with credential and Wi-Fi configuration commits.
	std::lock_guard guard(network::config_write);
	launcher::power_message(false);
	vTaskDelay(pdMS_TO_TICKS(3000));
	{
		std::lock_guard guard(pmic_mutex);
		write(common_config, config | 1);
	}
	vTaskDelay(pdMS_TO_TICKS(1500));
	// If the board still has power, resume monitoring instead of hanging.
	ESP_LOGW("power", "AXP2101 did not cut power");
	launcher::power_message(true);
}
} // namespace

Battery battery()
{
	std::lock_guard guard(pmic_mutex);
	Battery result;
	uint8_t status, direction, level;
	if (!pmic || !read(0x00, status) || !read(0x01, direction))
		return result;
	result.usb = status & (1u << 5);
	if (status & (1u << 3)) {
		if (read(0xa4, level) && level <= 100)
			result.percent = level;
		result.charging = result.usb && ((direction >> 5) & 3u) == 1;
	}
	return result;
}

bool start()
{
	if (!configure()) {
		ESP_LOGW("power", "AXP2101 unavailable, PWR software control disabled");
		pmic = nullptr;
		return false;
	}
	return true;
}

void poll()
{
	check_button();
}

bool wait(uint32_t ms, EventGroupHandle_t events, EventBits_t until)
{
	const auto start = xTaskGetTickCount();
	const auto duration = pdMS_TO_TICKS(ms);
	for (;;) {
		if (!launcher::wait_codex())
			return false;
		const auto elapsed = xTaskGetTickCount() - start;
		if (elapsed >= duration)
			return true;
		const auto remaining = duration - elapsed;
		const auto step = pdMS_TO_TICKS(200);
		const auto timeout = remaining > step ? step : remaining;
		if (!events)
			vTaskDelay(timeout);
		else if (xEventGroupWaitBits(events, until, pdFALSE, pdTRUE, timeout) & until)
			return true;
	}
}
} // namespace power
