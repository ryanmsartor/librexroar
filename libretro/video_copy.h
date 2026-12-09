/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef LIBRETRO_VIDEO_COPY_H
#define LIBRETRO_VIDEO_COPY_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static inline void libretro_video_copy_scanlines(uint32_t *destination,
						 const uint32_t *source,
						 unsigned width,
						 unsigned height) {
	size_t row_bytes = (size_t)width * sizeof(*source);
	for (unsigned y = 0; y < height; ++y) {
		const uint32_t *source_row = source + (size_t)y * width;
		uint32_t *destination_row = destination + (size_t)y * 2 * width;
		memcpy(destination_row, source_row, row_bytes);
		memcpy(destination_row + width, source_row, row_bytes);
	}
}

#endif
