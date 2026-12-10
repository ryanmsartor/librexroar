/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "osk_blend.h"

enum { PAIRS = 65536 };
static uint32_t source[PAIRS + 2];
static uint32_t actual[PAIRS + 2];
static uint32_t expected[PAIRS + 2];

static uint32_t reference(uint32_t src, uint32_t dst, unsigned alpha) {
	uint32_t result = 0xff000000;
	for (unsigned shift = 0; shift < 24; shift += 8) {
		unsigned foreground = (src >> shift) & 255;
		unsigned background = (dst >> shift) & 255;
		result |= ((foreground * alpha + background * (100 - alpha)) / 100) << shift;
	}
	return result;
}

int main(void) {
	static const unsigned widths[] = { 0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 17,
		179, 180, 199, 200, 201, 639, 640, 641, 735, 736, PAIRS };
	for (unsigned alpha = 20; alpha < 100; alpha += 20) {
		for (unsigned i = 0; i < PAIRS; ++i) {
			unsigned f = i >> 8, b = i & 255;
			source[i + 1] = (b << 24) | (f << 16) | (b << 8) | (f ^ b);
			expected[i + 1] = (f << 24) | (b << 16) | (f << 8) | (255 - b);
		}
		expected[0] = expected[PAIRS + 1] = 0x13579bdf;
		for (unsigned w = 0; w < sizeof(widths) / sizeof(widths[0]); ++w) {
			unsigned count = widths[w];
			memcpy(actual, expected, sizeof(actual));
			libretro_osk_blend(actual + 1, source + 1, count, alpha);
			for (unsigned i = 0; i < PAIRS + 2; ++i) {
				uint32_t value = i > 0 && i <= count ?
					reference(source[i], expected[i], alpha) : expected[i];
				if (actual[i] != value) {
					fprintf(stderr, "opacity %u width %u pixel %u: %08x != %08x\n",
						alpha, count, i, actual[i], value);
					return 1;
				}
			}
		}
	}
	return 0;
}
