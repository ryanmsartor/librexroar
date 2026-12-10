/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns the libretro audio module and output sample queue. */
#include <stdlib.h>

#include "audio_queue.h"
#include "libretro_internal.h"
#include "src/sound.h"

#define AUDIO_RATE 44100
#define AUDIO_BLOCK_FRAMES 1024
#define AUDIO_MAX_FRAME_FRAMES 882

struct libretro_ao {
	struct ao_interface public;
	int16_t *output_buffer;
	int16_t *queue;
	unsigned queue_capacity_frames;
	unsigned channels;
	unsigned queue_head;
	unsigned queue_frames;
};

static retro_audio_sample_t audio_sample_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static int16_t audio_frame[AUDIO_MAX_FRAME_FRAMES * 2];
static struct libretro_ao *active_audio;

static void libretro_ao_free(void *sptr);
static void *libretro_ao_write_buffer(void *sptr, void *buffer);

static void *libretro_ao_new(void *cfg) {
	(void)cfg;
	struct libretro_ao *ao = calloc(1, sizeof(*ao));
	if (!ao)
		return NULL;
	ao->channels = libretro_options_audio_channels();
	ao->queue_capacity_frames = libretro_options_audio_latency_frames();
	ao->queue = calloc(ao->queue_capacity_frames * ao->channels,
			   sizeof(*ao->queue));
	if (!ao->queue) {
		free(ao);
		return NULL;
	}
	ao->output_buffer = calloc(AUDIO_BLOCK_FRAMES * ao->channels,
				   sizeof(*ao->output_buffer));
	if (!ao->output_buffer) {
		free(ao->queue);
		free(ao);
		return NULL;
	}
	ao->public.free = DELEGATE_AS0(void, libretro_ao_free, ao);
	ao->public.sound_interface = sound_interface_new(
		ao->output_buffer, SOUND_FMT_S16_HE, AUDIO_RATE, ao->channels,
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
	free(ao->queue);
	free(ao);
}

static void *libretro_ao_write_buffer(void *sptr, void *buffer) {
	struct libretro_ao *ao = sptr;
	libretro_audio_queue_push(ao->queue, ao->queue_capacity_frames, ao->channels,
				  &ao->queue_head, &ao->queue_frames, buffer,
				  AUDIO_BLOCK_FRAMES);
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
	return libretro_audio_queue_pop(ao->queue, ao->queue_capacity_frames,
					ao->channels, &ao->queue_head,
					&ao->queue_frames, dst, frames);
}

void libretro_audio_run(unsigned frame_rate) {
	unsigned frame_count = AUDIO_RATE / frame_rate;
	unsigned available = active_audio ?
		audio_pop(active_audio, audio_frame, frame_count) : 0;
	if (active_audio && active_audio->channels == 1) {
		for (int i = (int)available - 1; i >= 0; --i) {
			int16_t sample = audio_frame[i];
			audio_frame[i * 2] = sample;
			audio_frame[i * 2 + 1] = sample;
		}
		for (unsigned i = available * 2; i < frame_count * 2; ++i)
			audio_frame[i] = 0;
	} else {
		for (unsigned i = available * 2;
		     i < frame_count * 2; ++i)
			audio_frame[i] = 0;
	}
	if (audio_batch_cb)
		(void)audio_batch_cb(audio_frame, frame_count);
	else if (audio_sample_cb)
		for (unsigned i = 0; i < frame_count; ++i)
			audio_sample_cb(audio_frame[i * 2],
					audio_frame[i * 2 + 1]);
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
