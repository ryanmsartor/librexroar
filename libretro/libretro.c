/* Minimal libretro frontend for XRoar.
 *
 * This file is intended to be linked with XRoar's core sources, excluding
 * main_unix.c.  It currently leaves input mapping and video rendering for later.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <libretro.h>

#include "xroar/src/ao.h"
#include "xroar/src/events.h"
#include "xroar/src/module.h"
#include "xroar/src/sound.h"
#include "xroar/src/xroar.h"

static retro_video_refresh_t video_cb;
static retro_audio_sample_t audio_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_environment_t environ_cb;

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

static uint32_t frame[640 * 480];
static int16_t audio_frame[AUDIO_FRAME_FRAMES * AUDIO_CHANNELS];
static bool initialized;

static void *libretro_ao_new(void *cfg);
static void libretro_ao_free(void *sptr);
static void *libretro_ao_write_buffer(void *sptr, void *buffer);

static struct module libretro_ao_module = {
	.name = "libretro",
	.description = "Libretro audio output",
	.new = libretro_ao_new,
};

static struct module * const libretro_ao_module_list[] = {
	&libretro_ao_module,
	NULL,
};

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

static unsigned libretro_audio_pop(struct libretro_ao *ao, int16_t *dst, unsigned frames) {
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

static struct libretro_ao *active_audio;

void retro_set_environment(retro_environment_t cb) { environ_cb = cb; }
void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { audio_cb = cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { (void)cb; }
void retro_set_controller_port_device(unsigned port, unsigned device) {
	(void)port;
	(void)device;
}

void retro_init(void) {
	if (environ_cb) {
		struct retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
		(void)environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format);
	}
}

void retro_deinit(void) {
	if (initialized) {
		xroar_shutdown();
		initialized = false;
		active_audio = NULL;
	}
}

unsigned retro_api_version(void) { return RETRO_API_VERSION; }

void retro_get_system_info(struct retro_system_info *info) {
	*info = (struct retro_system_info){
		.library_name = "XRoar",
		.library_version = "1.14.0.dev (LR v0.1.0)",
		.valid_extensions = "cas|wav|vdk|dsk|os9|dmk|bin|dgn|cco|hex|s19|k7|sn|ram|rom|ccc|bas|asc|vhd|ide|img",
		.need_fullpath = true,
		.block_extract = false,
	};
}


void retro_get_system_av_info(struct retro_system_av_info *info) {
	*info = (struct retro_system_av_info){
		.geometry = { 640, 480, 640, 480, 4.0f / 3.0f },
		.timing = { 50.0, 44100.0 },
	};
}

void retro_reset(void) {
	if (initialized)
		xroar_hard_reset();
}

bool retro_load_game(const struct retro_game_info *game) {
	if (initialized)
		retro_deinit();
	if (!game || !game->path)
		return false;

	const char *system_dir = NULL;
	if (environ_cb)
		(void)environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_dir);

	char *argv[10];
	int argc = 0;
	argv[argc++] = "xroar-libretro";
	argv[argc++] = "-no-c";
	argv[argc++] = "-ui";
	argv[argc++] = "null";
	argv[argc++] = "-ao";
	argv[argc++] = "libretro";
	if (system_dir && *system_dir) {
		argv[argc++] = "-rompath";
		argv[argc++] = (char *)system_dir;
	}
	argv[argc++] = (char *)game->path;
	argv[argc] = NULL;
	ao_module_list = libretro_ao_module_list;
	struct ui_interface *ui = xroar_init(argc, argv);
	if (!ui)
		return false;
	xroar_init_finish();
	active_audio = (struct libretro_ao *)xroar.ao_interface;
	initialized = true;
	return true;
}

bool retro_load_game_special(unsigned game_type, const struct retro_game_info *info,
			     size_t num_info) {
	(void)game_type;
	(void)info;
	(void)num_info;
	return false;
}

void retro_unload_game(void) { retro_deinit(); }

void retro_run(void) {
	if (!initialized)
		return;
	if (input_poll_cb)
		input_poll_cb();
	xroar_run(EVENT_MS(20));
	if (video_cb)
		video_cb(frame, 640, 480, 640 * sizeof(frame[0]));
	unsigned available = active_audio ? libretro_audio_pop(active_audio, audio_frame,
								 AUDIO_FRAME_FRAMES) : 0;
	for (unsigned i = available * AUDIO_CHANNELS; i < AUDIO_FRAME_FRAMES * AUDIO_CHANNELS; ++i)
		audio_frame[i] = 0;
	if (audio_batch_cb)
		(void)audio_batch_cb(audio_frame, AUDIO_FRAME_FRAMES);
	else if (audio_cb)
		for (unsigned i = 0; i < AUDIO_FRAME_FRAMES; ++i)
			audio_cb(audio_frame[i * AUDIO_CHANNELS], audio_frame[i * AUDIO_CHANNELS + 1]);
}

size_t retro_serialize_size(void) { return 0; }
bool retro_serialize(void *data, size_t size) { (void)data; (void)size; return false; }
bool retro_unserialize(const void *data, size_t size) { (void)data; (void)size; return false; }
void retro_cheat_reset(void) { }
void retro_cheat_set(unsigned index, bool enabled, const char *code) {
	(void)index;
	(void)enabled;
	(void)code;
}
unsigned retro_get_region(void) { return RETRO_REGION_PAL; }
void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
