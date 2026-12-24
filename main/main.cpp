#include "power.hpp"
#include "display.hpp"
#include "launcher.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern "C" void app_main()
{
	if (!display::start())
		return;
	const bool power_ok = power::start();
	if (!launcher::start(power_ok))
		return;
	unsigned ticks = 0;
	for (;;) {
		launcher::poll();
		if (++ticks == 10) {
			power::poll();
			ticks = 0;
		}
		vTaskDelay(pdMS_TO_TICKS(20));
	}
}
