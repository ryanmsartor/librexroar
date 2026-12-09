/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "video_copy.h"

struct guarded_frame {
	uint32_t before;
	uint32_t pixels[12];
	uint32_t after;
};

int main(void) {
	const uint32_t source[] = {
		0x10203040, 0x50607080, 0x90a0b0c0,
		0xd0e0f001, 0x23456789, 0xabcdef01,
	};
	const uint32_t expected[] = {
		0x10203040, 0x50607080, 0x90a0b0c0,
		0x10203040, 0x50607080, 0x90a0b0c0,
		0xd0e0f001, 0x23456789, 0xabcdef01,
		0xd0e0f001, 0x23456789, 0xabcdef01,
	};
	struct guarded_frame frame = {
		.before = 0xdeadbeef,
		.after = 0xcafefeed,
	};

	libretro_video_copy_scanlines(frame.pixels, source, 3, 2);
	if (memcmp(frame.pixels, expected, sizeof(expected)) != 0 ||
	    frame.before != 0xdeadbeef || frame.after != 0xcafefeed) {
		fprintf(stderr, "video scanline expansion mismatch\n");
		return 1;
	}
	return 0;
}
