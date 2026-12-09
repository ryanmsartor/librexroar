/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio_queue.h"

#define CHANNELS 2
#define CAPACITY 4

struct guarded_samples {
	int16_t before;
	int16_t samples[CAPACITY * CHANNELS];
	int16_t after;
};

int main(void) {
	int16_t queue[CAPACITY * CHANNELS] = {0};
	unsigned head = 0;
	unsigned queued = 0;
	const int16_t initial[] = {1, 2, 3, 4, 5, 6};
	const int16_t overflow[] = {7, 8, 9, 10, 11, 12, 13, 14};
	const int16_t expected[] = {7, 8, 9, 10, 11, 12, 13, 14};
	struct guarded_samples output = {
		.before = 101,
		.after = 202,
	};

	libretro_audio_queue_push(queue, CAPACITY, CHANNELS, &head, &queued,
				  initial, 3);
	if (libretro_audio_queue_pop(queue, CAPACITY, CHANNELS, &head, &queued,
				     output.samples, 2) != 2 ||
	    memcmp(output.samples, initial, 2 * CHANNELS * sizeof(int16_t)) != 0) {
		fprintf(stderr, "audio queue partial pop mismatch\n");
		return 1;
	}

	libretro_audio_queue_push(queue, CAPACITY, CHANNELS, &head, &queued,
				  overflow, 4);
	if (queued != CAPACITY ||
	    libretro_audio_queue_pop(queue, CAPACITY, CHANNELS, &head, &queued,
				     output.samples, CAPACITY) != CAPACITY ||
	    memcmp(output.samples, expected, sizeof(expected)) != 0 ||
	    output.before != 101 || output.after != 202 ||
	    queued != 0) {
		fprintf(stderr, "audio queue wrap or overflow mismatch\n");
		return 1;
	}
	return 0;
}
