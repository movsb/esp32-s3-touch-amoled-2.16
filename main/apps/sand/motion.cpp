#include "motion.hpp"
#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <cstdint>
#include <initializer_list>

// Register definitions: https://files.waveshare.com/wiki/common/QMI8658C_datasheet_rev_0.9.pdf
namespace sand_motion {
namespace {
i2c_master_dev_handle_t device;
bool write(uint8_t reg, uint8_t value)
{
	const uint8_t data[] = {reg, value};
	return i2c_master_transmit(device, data, sizeof data, 20) == ESP_OK;
}
bool read_register(uint8_t reg, uint8_t *data, size_t size)
{
	return i2c_master_transmit_receive(device, &reg, 1, data, size, 20) == ESP_OK;
}
}
bool load_level(Gravity &level)
{
	// Share existing NVS initialization without erasing credentials on any error.
	if (nvs_flash_init() != ESP_OK)
		return false;
	nvs_handle_t handle;
	if (nvs_open("sand", NVS_READONLY, &handle) != ESP_OK)
		return false;
	size_t size = sizeof(level);
	const auto result = nvs_get_blob(handle, "level_v1", &level, &size);
	nvs_close(handle);
	return result == ESP_OK && size == sizeof(level);
}
bool save_level(const Gravity &level)
{
	if (nvs_flash_init() != ESP_OK)
		return false;
	nvs_handle_t handle;
	if (nvs_open("sand", NVS_READWRITE, &handle) != ESP_OK)
		return false;
	const bool saved = nvs_set_blob(handle, "level_v1", &level, sizeof(level)) == ESP_OK && nvs_commit(handle) == ESP_OK;
	nvs_close(handle);
	return saved;
}

bool start()
{
	stop();
	auto bus = bsp_i2c_get_handle();
	if (!bus)
		return false;
	for (const uint8_t address : {0x6b, 0x6a}) {
		i2c_device_config_t config{};
		config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
		config.device_address = address;
		config.scl_speed_hz = 100000;
		if (i2c_master_bus_add_device(bus, &config, &device) != ESP_OK)
			continue;
		uint8_t id = 0;
		// QMI8658: auto increment, little endian, +/-4g, 125 Hz, accel only.
		if (read_register(0x00, &id, 1) && id == 0x05 && write(0x08, 0)
			&& write(0x02, 0x40) && write(0x03, 0x16) && write(0x08, 0x01))
			return true;
		stop();
	}
	return false;
}
bool read(Sample &sample)
{
	uint8_t status = 0, data[6];
	if (!device || !read_register(0x2e, &status, 1) || !(status & 1) || !read_register(0x35, data, sizeof data))
		return false;
	auto axis = [&](int offset) {
		return static_cast<int16_t>(data[offset] | (static_cast<uint16_t>(data[offset + 1]) << 8)) / 8192.0f;
	};
	sample = {axis(0), axis(2), axis(4)};
	return true;
}
void stop()
{
	if (device) {
		write(0x08, 0);
		i2c_master_bus_rm_device(device);
		device = nullptr;
	}
}
}
