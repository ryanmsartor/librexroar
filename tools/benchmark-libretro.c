/* SPDX-License-Identifier: GPL-3.0-only
 * Unthrottled fixed-frame libretro benchmark; see libretro/README.md.
 */
#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "libretro.h"

static const char *system_dir;
static uint64_t hash = UINT64_C(1469598103934665603);

static bool environment(unsigned command, void *data) {
	switch (command) {
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
		*(const char **)data = system_dir;
		return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char **)data = "/tmp";
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *variable = data;
		if (!strcmp(variable->key, "xroar_machine")) variable->value = "Auto";
		else if (!strcmp(variable->key, "xroar_auto_machine_selection_popups")) variable->value = "Always";
		else if (!strcmp(variable->key, "xroar_frameskip")) variable->value = "0";
		else variable->value = NULL;
		return variable->value != NULL;
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool *)data = false;
		return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:
		*(bool *)data = true;
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
	case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
	case RETRO_ENVIRONMENT_SET_VARIABLES:
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE:
		fprintf(stderr, "MESSAGE %s\n", ((const struct retro_message *)data)->msg);
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
		fprintf(stderr, "MESSAGE %s\n", ((const struct retro_message_ext *)data)->msg);
		return true;
	default:
		return false;
	}
}

static void video(const void *pixels, unsigned width, unsigned height, size_t pitch) {
	if (!pixels) return;
	const uint32_t *frame = pixels;
	hash ^= frame[((height / 2) * pitch) / 4 + width / 2];
	hash *= UINT64_C(1099511628211);
}
static void sample(int16_t left, int16_t right) { (void)left; (void)right; }
static size_t batch(const int16_t *data, size_t frames) { (void)data; return frames; }
static void poll_input(void) {}
static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
	(void)port; (void)device; (void)index; (void)id;
	return 0;
}
static double elapsed(struct timespec start, struct timespec end) {
	return end.tv_sec - start.tv_sec + (end.tv_nsec - start.tv_nsec) * 1e-9;
}
#define LOAD(name) \
	__typeof__(&name) fn_##name = dlsym(handle, #name); \
	if (!fn_##name) { fprintf(stderr, "Missing %s\n", #name); return 2; }

int main(int argc, char **argv) {
	if (argc < 4 || argc > 6) {
		fprintf(stderr, "Usage: %s CORE CONTENT SYSTEM_DIR [WARMUP_FRAMES [TIMED_FRAMES]]\n", argv[0]);
		return 2;
	}
	system_dir = argv[3];
	char *end;
	unsigned long warmup = 150, frames = 1800;
	if (argc > 4) {
		warmup = strtoul(argv[4], &end, 10);
		if (!*argv[4] || *end || warmup > 10000000) return 2;
	}
	if (argc > 5) {
		frames = strtoul(argv[5], &end, 10);
		if (!*argv[5] || *end || frames == 0 || frames > 10000000) return 2;
	}
	void *handle = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
	if (!handle) { fprintf(stderr, "%s\n", dlerror()); return 2; }
	LOAD(retro_set_environment); LOAD(retro_set_video_refresh);
	LOAD(retro_set_audio_sample); LOAD(retro_set_audio_sample_batch);
	LOAD(retro_set_input_poll); LOAD(retro_set_input_state);
	LOAD(retro_init); LOAD(retro_load_game); LOAD(retro_run);
	LOAD(retro_unload_game); LOAD(retro_deinit);
	fn_retro_set_environment(environment);
	fn_retro_set_video_refresh(video);
	fn_retro_set_audio_sample(sample);
	fn_retro_set_audio_sample_batch(batch);
	fn_retro_set_input_poll(poll_input);
	fn_retro_set_input_state(input_state);
	fn_retro_init();
	struct retro_game_info game = { .path = argv[2] };
	if (!fn_retro_load_game(&game)) { fprintf(stderr, "Content load failed\n"); return 3; }
	for (unsigned long i = 0; i < warmup; ++i) fn_retro_run();
	hash = UINT64_C(1469598103934665603);
	struct timespec cpu_start, cpu_end, wall_start, wall_end;
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_start);
	clock_gettime(CLOCK_MONOTONIC, &wall_start);
	for (unsigned long i = 0; i < frames; ++i) fn_retro_run();
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_end);
	clock_gettime(CLOCK_MONOTONIC, &wall_end);
	printf("RESULT cpu=%.6f wall=%.6f hash=%016llx\n", elapsed(cpu_start, cpu_end),
	       elapsed(wall_start, wall_end), (unsigned long long)hash);
	fn_retro_unload_game();
	fn_retro_deinit();
	dlclose(handle);
	return 0;
}
