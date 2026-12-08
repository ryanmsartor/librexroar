/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns the libretro audio module and output sample queue. */
#include <stdlib.h>

#include "libretro_internal.h"
#include "src/sound.h"

#define AUDIO_RATE 44100
#define AUDIO_CHANNELS 2
#define AUDIO_BLOCK_FRAMES 1024
#define AUDIO_QUEUE_FRAMES 16384
#define AUDIO_FRAME_FRAMES 882

struct libretro_ao {
	struct ao_interface public;
	int16_t *output_buffer;
	int16_t queue[AUDIO_QUEUE_FRAMES * AUDIO_CHANNELS];
	unsigned queue_head;
	unsigned queue_frames;
};

static retro_audio_sample_t audio_sample_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static int16_t audio_frame[AUDIO_FRAME_FRAMES * AUDIO_CHANNELS];
static struct libretro_ao *active_audio;

static void libretro_ao_free(void *sptr);
static void *libretro_ao_write_buffer(void *sptr, void *buffer);

static void *libretro_ao_new(void *cfg) {
	(void)cfg;
	struct libretro_ao *ao = calloc(1, sizeof(*ao));
	if (!ao)
		return NULL;
	ao->output_buffer = calloc(AUDIO_BLOCK_FRAMES * AUDIO_CHANNELS, sizeof(int16_t));
	if (!ao->output_buffer) {
		free(ao);
		return NULL;
	}
	ao->public.free = DELEGATE_AS0(void, libretro_ao_free, ao);
	ao->public.sound_interface = sound_interface_new(
		ao->output_buffer, SOUND_FMT_S16_HE, AUDIO_RATE, AUDIO_CHANNELS,
		AUDIO_BLOCK_FRAMES);
	if (!ao->public.sound_interface) {
		free(ao->output_buffer);
		free(ao);
		return NULL;
	}
	ao->public.sound_interface->write_buffer =
		DELEGATE_AS1(voidp, voidp, libretro_ao_write_buffer, ao);
	return ao;
}

static void libretro_ao_free(void *sptr) {
	struct libretro_ao *ao = sptr;
	if (active_audio == ao)
		active_audio = NULL;
	sound_interface_free(ao->public.sound_interface);
	free(ao->output_buffer);
	free(ao);
}

static void *libretro_ao_write_buffer(void *sptr, void *buffer) {
	struct libretro_ao *ao = sptr;
	const int16_t *samples = buffer;
	for (unsigned i = 0; i < AUDIO_BLOCK_FRAMES; ++i) {
		if (ao->queue_frames == AUDIO_QUEUE_FRAMES) {
			ao->queue_head = (ao->queue_head + 1) % AUDIO_QUEUE_FRAMES;
			ao->queue_frames--;
		}
		unsigned tail = (ao->queue_head + ao->queue_frames) % AUDIO_QUEUE_FRAMES;
		ao->queue[tail * AUDIO_CHANNELS] = samples[i * AUDIO_CHANNELS];
		ao->queue[tail * AUDIO_CHANNELS + 1] = samples[i * AUDIO_CHANNELS + 1];
		ao->queue_frames++;
	}
	return buffer;
}

void libretro_audio_set_sample(retro_audio_sample_t cb) {
	audio_sample_cb = cb;
}

void libretro_audio_set_batch(retro_audio_sample_batch_t cb) {
	audio_batch_cb = cb;
}

void libretro_audio_attach(struct ao_interface *interface) {
	active_audio = (struct libretro_ao *)interface;
}

void libretro_audio_clear(void) {
	if (!active_audio)
		return;
	active_audio->queue_head = 0;
	active_audio->queue_frames = 0;
}

static unsigned audio_pop(struct libretro_ao *ao, int16_t *dst, unsigned frames) {
	unsigned count = ao->queue_frames < frames ? ao->queue_frames : frames;
	for (unsigned i = 0; i < count; ++i) {
		unsigned head = (ao->queue_head + i) % AUDIO_QUEUE_FRAMES;
		dst[i * AUDIO_CHANNELS] = ao->queue[head * AUDIO_CHANNELS];
		dst[i * AUDIO_CHANNELS + 1] = ao->queue[head * AUDIO_CHANNELS + 1];
	}
	ao->queue_head = (ao->queue_head + count) % AUDIO_QUEUE_FRAMES;
	ao->queue_frames -= count;
	return count;
}

void libretro_audio_run(void) {
	unsigned available = active_audio ?
		audio_pop(active_audio, audio_frame, AUDIO_FRAME_FRAMES) : 0;
	for (unsigned i = available * AUDIO_CHANNELS;
	     i < AUDIO_FRAME_FRAMES * AUDIO_CHANNELS; ++i)
		audio_frame[i] = 0;
	if (audio_batch_cb)
		(void)audio_batch_cb(audio_frame, AUDIO_FRAME_FRAMES);
	else if (audio_sample_cb)
		for (unsigned i = 0; i < AUDIO_FRAME_FRAMES; ++i)
			audio_sample_cb(audio_frame[i * AUDIO_CHANNELS],
					audio_frame[i * AUDIO_CHANNELS + 1]);
}

static struct module libretro_ao_module = {
	.name = "libretro",
	.description = "Libretro audio output",
	.new = libretro_ao_new,
};
static struct module * const audio_modules[] = {
	&libretro_ao_module,
	NULL,
};

struct module * const *libretro_audio_modules(void) {
	return audio_modules;
}
