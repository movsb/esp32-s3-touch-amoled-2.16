#pragma once
#include <cstdint>
constexpr int GPIO_NUM_18 = 18;
constexpr int GPIO_MODE_INPUT = 0;
constexpr int GPIO_PULLUP_ENABLE = 1;
constexpr int GPIO_INTR_DISABLE = 0;
struct gpio_config_t {
	uint64_t pin_bit_mask;
	int mode;
	int pull_up_en;
	int intr_type;
};
inline int button_level = 1;
inline int gpio_config(const gpio_config_t *config)
{
	return config->pin_bit_mask == (1ULL << 18) ? 0 : -1;
}
inline int gpio_get_level(int) { return button_level; }
