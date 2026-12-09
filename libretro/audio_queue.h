/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef LIBRETRO_AUDIO_QUEUE_H
#define LIBRETRO_AUDIO_QUEUE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static inline void libretro_audio_queue_push(int16_t *queue, unsigned capacity,
					     unsigned channels, unsigned *head,
					     unsigned *queued_frames,
					     const int16_t *samples,
					     unsigned frames) {
	if (frames > capacity) {
		samples += (size_t)(frames - capacity) * channels;
		frames = capacity;
		*head = 0;
		*queued_frames = 0;
	}
	unsigned available = capacity - *queued_frames;
	if (frames > available) {
		unsigned drop = frames - available;
		*head = (*head + drop) % capacity;
		*queued_frames -= drop;
	}

	unsigned tail = (*head + *queued_frames) % capacity;
	unsigned first_frames = capacity - tail;
	if (first_frames > frames)
		first_frames = frames;
	memcpy(queue + (size_t)tail * channels, samples,
	       (size_t)first_frames * channels * sizeof(*queue));
	if (first_frames < frames) {
		memcpy(queue, samples + (size_t)first_frames * channels,
		       (size_t)(frames - first_frames) * channels * sizeof(*queue));
	}
	*queued_frames += frames;
}

static inline unsigned libretro_audio_queue_pop(int16_t *queue,
						unsigned capacity,
						unsigned channels,
						unsigned *head,
						unsigned *queued_frames,
						int16_t *destination,
						unsigned frames) {
	unsigned count = *queued_frames < frames ? *queued_frames : frames;
	unsigned first_frames = capacity - *head;
	if (first_frames > count)
		first_frames = count;
	memcpy(destination, queue + (size_t)*head * channels,
	       (size_t)first_frames * channels * sizeof(*queue));
	if (first_frames < count) {
		memcpy(destination + (size_t)first_frames * channels, queue,
		       (size_t)(count - first_frames) * channels * sizeof(*queue));
	}
	*head = (*head + count) % capacity;
	*queued_frames -= count;
	return count;
}

#endif
