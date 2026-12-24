#pragma once
#include "FreeRTOS.h"
#include <cassert>
using EventGroupHandle_t = EventBits_t *;
inline EventGroupHandle_t xEventGroupCreate() { return new EventBits_t{}; }
inline EventBits_t xEventGroupGetBits(EventGroupHandle_t e) { return *e; }
inline EventBits_t xEventGroupSetBits(EventGroupHandle_t e, EventBits_t b) { return *e |= b; }
inline EventBits_t xEventGroupClearBits(EventGroupHandle_t e, EventBits_t b) { return *e &= ~b; }
inline EventBits_t xEventGroupWaitBits(EventGroupHandle_t e, EventBits_t b, bool, bool all, uint32_t)
{
	assert(all ? (*e & b) == b : (*e & b) != 0);
	return *e;
}
