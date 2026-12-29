#pragma once
#include <stddef.h>
#include <stdint.h>

#define CST92XX_MAX_POINTS 5
typedef struct {
	uint16_t x, y;
	uint8_t id;
} cst92xx_point_t;

// CST9217/CST9220: first record at byte 0, later records after count/ACK at 5/6.
// Return -1 for malformed reports; compact active records while retaining hardware IDs.
static inline int cst92xx_decode(const uint8_t *data, size_t size, cst92xx_point_t *points)
{
	if (size < 7)
		return -1;
	if ((data[0] == 0 && data[5] == 0) || data[0] == 0xab)
		return 0;
	if (data[6] != 0xab)
		return -1;
	const unsigned count = data[5] & 0x7f;
	if (count > CST92XX_MAX_POINTS || (count && size < (count == 1 ? 7 : count * 5 + 2)))
		return -1;
	if (data[4] & 0x80)
		return 0; // Palm/cover-screen gesture.
	unsigned active = 0, ids = 0;
	for (unsigned i = 0; i < count; ++i) {
		const uint8_t *p = data + i * 5 + (i ? 2 : 0);
		if ((p[0] & 15) != 6)
			continue;
		const uint8_t id = p[0] >> 4;
		if (ids & (1u << id))
			return -1;
		ids |= 1u << id;
		points[active].x = (p[1] << 4) | (p[3] >> 4);
		points[active].y = (p[2] << 4) | (p[3] & 15);
		points[active++].id = id;
	}
	return active;
}
