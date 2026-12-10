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

enum { MAX_WIDTH = 736, MAX_HEIGHT = 276 };
static uint32_t source_frame[MAX_WIDTH * MAX_HEIGHT];
static uint32_t output_frame[MAX_WIDTH * MAX_HEIGHT * 2 + 2];

static int check_frame(unsigned width, unsigned height) {
	size_t count = (size_t)width * height;
	for (size_t i = 0; i < count; ++i)
		source_frame[i] = (uint32_t)(i * 2654435761u + width);
	output_frame[0] = 0xdeadbeef;
	output_frame[count * 2 + 1] = 0xcafefeed;
	libretro_video_copy_scanlines(output_frame + 1, source_frame, width, height);
	if (output_frame[0] != 0xdeadbeef || output_frame[count * 2 + 1] != 0xcafefeed)
		return 1;
	for (unsigned y = 0; y < height; ++y)
		for (unsigned x = 0; x < width; ++x) {
			uint32_t pixel = source_frame[(size_t)y * width + x];
			if (output_frame[1 + (size_t)(2 * y) * width + x] != pixel ||
			    output_frame[1 + (size_t)(2 * y + 1) * width + x] != pixel)
				return 1;
		}
	return 0;
}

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
	for (unsigned width = 0; width <= MAX_WIDTH; ++width) {
		if (check_frame(width, 3)) {
			fprintf(stderr, "video scanline expansion mismatch at width %u\n", width);
			return 1;
		}
	}
	static const unsigned sizes[] = { 180, 512, 640, 720, 736 };
	for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
		if (check_frame(sizes[i], 0) || check_frame(sizes[i], 240) ||
		    check_frame(sizes[i], MAX_HEIGHT)) {
			fprintf(stderr, "video frame expansion mismatch at width %u\n", sizes[i]);
			return 1;
		}
	}
	return 0;
}
