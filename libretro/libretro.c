/* Minimal libretro frontend for XRoar.
 *
 * This file is intended to be linked with XRoar's core sources, excluding
 * main_unix.c.  It deliberately leaves input and audio adaptation for later.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <libretro.h>

#include "xroar/src/events.h"
#include "xroar/src/xroar.h"

static retro_video_refresh_t video_cb;
static retro_audio_sample_t audio_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_environment_t environ_cb;

static uint32_t frame[640 * 480];
static int16_t silence[882 * 2];
static bool initialized;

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
	argv[argc++] = "null";
	if (system_dir && *system_dir) {
		argv[argc++] = "-rompath";
		argv[argc++] = (char *)system_dir;
	}
	argv[argc++] = (char *)game->path;
	argv[argc] = NULL;
	struct ui_interface *ui = xroar_init(argc, argv);
	if (!ui)
		return false;
	xroar_init_finish();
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
	if (audio_batch_cb)
		(void)audio_batch_cb(silence, 882);
	else if (audio_cb)
		for (unsigned i = 0; i < 882; ++i) audio_cb(0, 0);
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
