/* SPDX-License-Identifier: GPL-3.0-only */
#include <dlfcn.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "libretro.h"
#include "src/keyboard.h"
#include "src/vo.h"
#include "src/vo_render.h"
#include "src/xroar.h"

typedef void (*retro_set_environment_fn)(retro_environment_t);
typedef void (*retro_set_video_refresh_fn)(retro_video_refresh_t);
typedef void (*retro_set_audio_sample_fn)(retro_audio_sample_t);
typedef void (*retro_set_audio_sample_batch_fn)(retro_audio_sample_batch_t);
typedef void (*retro_set_input_poll_fn)(retro_input_poll_t);
typedef void (*retro_set_input_state_fn)(retro_input_state_t);
typedef void (*retro_set_controller_port_device_fn)(unsigned, unsigned);
typedef void (*retro_init_fn)(void);
typedef void (*retro_deinit_fn)(void);
typedef unsigned (*retro_api_version_fn)(void);
typedef void (*retro_get_system_info_fn)(struct retro_system_info *);
typedef void (*retro_get_system_av_info_fn)(struct retro_system_av_info *);
typedef void (*retro_reset_fn)(void);
typedef void (*retro_run_fn)(void);
typedef size_t (*retro_serialize_size_fn)(void);
typedef bool (*retro_serialize_fn)(void *, size_t);
typedef bool (*retro_unserialize_fn)(const void *, size_t);
typedef bool (*retro_load_game_fn)(const struct retro_game_info *);
typedef bool (*retro_load_game_special_fn)(unsigned,
					   const struct retro_game_info *, size_t);
typedef void (*retro_unload_game_fn)(void);
typedef unsigned (*retro_get_region_fn)(void);
typedef void *(*retro_get_memory_data_fn)(unsigned);
typedef size_t (*retro_get_memory_size_fn)(unsigned);

static struct retro_disk_control_ext_callback *smoke_disk_control;
static char smoke_system_directory[4096];
static char smoke_d64_1_path[4096];
static char smoke_d64_2_path[4096];
static bool smoke_auto_machine = false;
static const char *smoke_dos_cart = "BASIC";
static const char *smoke_osk_opacity;
static const char *smoke_frameskip = "1";
static unsigned smoke_video_frames;
static unsigned smoke_video_duplicates;
static bool smoke_options_updated;
static bool smoke_composite_override;
static bool smoke_show_advanced;
static bool smoke_visibility[6] = { true, true, true, true, true, true };
static retro_core_options_update_display_callback_t smoke_visibility_callback;
static const char * const smoke_visibility_keys[] = {
	"xroar_composite_system", "xroar_composite_sample_rate", "xroar_composite_subcarrier",
	"xroar_paddle_speed", "xroar_tape_rewrite_gap_ms", "xroar_tape_rewrite_leader",
};
static bool smoke_toggle_osk;
static unsigned smoke_joypad_buttons;
static bool smoke_tape_output;
static bool smoke_tape_output_attached;
static char smoke_tape_output_path[4096];
static char smoke_tape_base_path[4096];
static char smoke_tape_changed_path[4096];
static char smoke_tape_patch_path[4096];

static void smoke_cleanup(void) {
	if (smoke_tape_output_path[0])
		unlink(smoke_tape_output_path);
	if (smoke_tape_base_path[0]) unlink(smoke_tape_base_path);
	if (smoke_tape_changed_path[0]) unlink(smoke_tape_changed_path);
	if (smoke_tape_patch_path[0]) unlink(smoke_tape_patch_path);
	if (smoke_d64_1_path[0]) {
		unlink(smoke_d64_1_path);
		smoke_d64_1_path[0] = '\0';
	}
	if (smoke_d64_2_path[0]) {
		unlink(smoke_d64_2_path);
		smoke_d64_2_path[0] = '\0';
	}
	if (smoke_system_directory[0]) {
		rmdir(smoke_system_directory);
		smoke_system_directory[0] = '\0';
	}
}

#define REQUIRE_SYMBOL(handle, name, symbol) \
	do { \
		void *address = dlsym(handle, #name); \
		const char *error = dlerror(); \
		if (error) { \
			fprintf(stderr, "missing libretro symbol %s: %s\n", #name, error); \
			return 1; \
		} \
		memcpy(&(symbol), &address, sizeof(symbol)); \
	} while (0)

static bool smoke_environment(unsigned command, void *data) {
	switch (command) {
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
		smoke_visibility_callback = data ?
			((const struct retro_core_options_update_display_callback *)data)->callback : NULL;
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY: {
		const struct retro_core_option_display *display = data;
		if (!display) return true;
		for (unsigned i = 0; i < sizeof(smoke_visibility_keys) / sizeof(smoke_visibility_keys[0]); ++i)
			if (strcmp(display->key, smoke_visibility_keys[i]) == 0)
				smoke_visibility[i] = display->visible;
		return true;
	}
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
	case RETRO_ENVIRONMENT_SET_VARIABLES:
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
	case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
	case RETRO_ENVIRONMENT_SET_MESSAGE:
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
		if (data && (strstr(((struct retro_message_ext *)data)->msg, "Tape output: ") ||
			     strstr(((struct retro_message_ext *)data)->msg, "Tape changes: ")))
			smoke_tape_output_attached = true;
		return true;
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
		smoke_disk_control = data;
		return true;
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE:
		if (!data)
			return false;
		struct retro_variable *variable = data;
		if (strcmp(variable->key, "xroar_composite_renderer") == 0)
			variable->value = smoke_show_advanced ? "Simulated" : "Default (5-bit)";
		else if (strcmp(variable->key, "xroar_paddle_controls") == 0)
			variable->value = smoke_show_advanced ? "On" : "Off";
		else if (strcmp(variable->key, "xroar_composite_system") == 0)
			variable->value = smoke_composite_override ? "NTSC" : "Auto";
		else if (strcmp(variable->key, "xroar_composite_sample_rate") == 0)
			variable->value = smoke_composite_override ? "14.23753 MHz" : "Auto";
		else if (strcmp(variable->key, "xroar_composite_subcarrier") == 0)
			variable->value = smoke_composite_override ? "3.579545 MHz" : "Auto";
		else if (strcmp(variable->key, "xroar_colour_killer") == 0)
			variable->value = smoke_composite_override ? "On" : "Off";
		else if (strcmp(variable->key, "xroar_tape_output") == 0)
			variable->value = smoke_tape_output ? "On" : "Off";
		else if (strcmp(variable->key, "xroar_osk_opacity") == 0)
			variable->value = smoke_osk_opacity;
		else if (strcmp(variable->key, "xroar_frameskip") == 0)
			variable->value = smoke_frameskip;
		else if (strcmp(variable->key, "xroar_machine") == 0)
			variable->value = smoke_auto_machine ? "Auto" : "Dragon 64";
		else if (strcmp(variable->key, "xroar_ram_size") == 0)
			variable->value = "Auto";
		else if (strcmp(variable->key, "xroar_cpu") == 0)
			variable->value = "Auto";
		else if (strcmp(variable->key, "xroar_bas_rom") == 0)
			variable->value = "Auto";
		else if (strcmp(variable->key, "xroar_extbas_rom") == 0)
			variable->value = "d64_1";
		else if (strcmp(variable->key, "xroar_altbas_rom") == 0)
			variable->value = "d64_2";
		else if (strcmp(variable->key, "xroar_dos_cart") == 0)
			variable->value = smoke_dos_cart;
		else if (strcmp(variable->key, "xroar_fast_tape_loading") == 0)
			variable->value = "On";
		else if (strcmp(variable->key, "xroar_tape_pan") == 0)
			variable->value = "50%";
		else if (strcmp(variable->key, "xroar_tape_hysteresis") == 0)
			variable->value = "1%";
		else if (strcmp(variable->key, "xroar_tape_pad_auto") == 0)
			variable->value = "On";
		else if (strcmp(variable->key, "xroar_tape_rewrite") == 0)
			variable->value = smoke_show_advanced ? "On" : "Off";
		else if (strcmp(variable->key, "xroar_tape_rewrite_gap_ms") == 0)
			variable->value = "500 ms";
		else if (strcmp(variable->key, "xroar_tape_rewrite_leader") == 0)
			variable->value = "256 bytes";
		else if (strcmp(variable->key, "xroar_disk_write_back") == 0)
			variable->value = "On";
		else if (strcmp(variable->key, "xroar_disk_write_protect") == 0)
			variable->value = "Off";
		else if (strcmp(variable->key, "xroar_disk_auto_os9") == 0)
			variable->value = "On";
		else if (strcmp(variable->key, "xroar_disk_auto_sd") == 0)
			variable->value = "On";
		else if (strcmp(variable->key, "xroar_audio_channels") == 0)
				variable->value = "Mono";
		else if (strcmp(variable->key, "xroar_audio_latency") == 0)
				variable->value = "High";
		else
			variable->value = NULL;
		return variable->value != NULL;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		if (data) {
			*(bool *)data = smoke_options_updated;
			smoke_options_updated = false;
		}
		return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
		if (data)
			*(const char **)data = smoke_system_directory;
		return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		if (data)
			*(const char **)data = smoke_system_directory;
		return true;
	default:
		return false;
	}
}

static void smoke_video_refresh(const void *data, unsigned width,
				unsigned height, size_t pitch) {
	if (data)
		smoke_video_frames++;
	else
		smoke_video_duplicates++;
	(void)width;
	(void)height;
	(void)pitch;
}

static void smoke_audio_sample(int16_t left, int16_t right) {
	(void)left;
	(void)right;
}

static size_t smoke_audio_sample_batch(const int16_t *data, size_t frames) {
	(void)data;
	return frames;
}

static void smoke_input_poll(void) {
}

static int16_t smoke_input_state(unsigned port, unsigned device,
				 unsigned index, unsigned id) {
	(void)index;
	return port == 0 && device == RETRO_DEVICE_JOYPAD && id < 16 &&
		((smoke_joypad_buttons & (1u << id)) ||
		 (smoke_toggle_osk && id == RETRO_DEVICE_ID_JOYPAD_SELECT));
}

static void smoke_osk_tap(void (*input_run)(void), unsigned button) {
	smoke_joypad_buttons = 1u << button;
	input_run();
	smoke_joypad_buttons = 0;
	input_run();
}

static bool smoke_key_pressed(struct keyboard_interface *keyboard, unsigned key) {
	struct dkbd_matrix_point point = keyboard->keymap.point[key];
	return (keyboard->keyboard_column[point.col] & (1u << point.row)) == 0;
}

static bool smoke_check_osk_cache(void (*draw)(uint32_t *, unsigned, unsigned),
				  void (*read_options)(void), unsigned width, unsigned height) {
	size_t count = (size_t)width * height;
	uint32_t *opaque = malloc(count * sizeof(*opaque));
	uint32_t *actual = malloc(count * sizeof(*actual));
	if (!opaque || !actual) {
		free(opaque);
		free(actual);
		return false;
	}
	const uint32_t background = 0xff6496c8;
	for (size_t i = 0; i < count; ++i)
		opaque[i] = actual[i] = background;
	smoke_osk_opacity = "100%";
	read_options();
	draw(opaque, width, height);
	smoke_osk_opacity = "60%";
	read_options();
	draw(actual, width, height);
	bool correct = true;
	for (size_t i = 0; i < count; ++i) {
		uint32_t expected = 0xff000000;
		for (unsigned shift = 0; shift < 24; shift += 8)
			expected |= ((((opaque[i] >> shift) & 255) * 3 +
				      ((background >> shift) & 255) * 2) / 5) << shift;
		if (actual[i] != expected) {
			fprintf(stderr, "cached OSK mismatch at %ux%u pixel %zu\n", width, height, i);
			correct = false;
			break;
		}
	}
	free(opaque);
	free(actual);
	return correct;
}

int main(int argc, char **argv) {
	if (argc != 2) {
		fprintf(stderr, "usage: %s /path/to/librexroar_libretro.so\n", argv[0]);
		return 1;
	}

	char system_directory_template[] =
		"/tmp/librexroar-smoke-system-XXXXXX";
	char *system_directory = mkdtemp(system_directory_template);
	if (!system_directory) {
		fprintf(stderr, "could not create smoke firmware directory\n");
		return 1;
	}
	if (snprintf(smoke_system_directory, sizeof(smoke_system_directory),
		     "%s", system_directory) < 0 ||
	    (size_t)snprintf(smoke_system_directory,
			     sizeof(smoke_system_directory),
			     "%s", system_directory) >=
		    sizeof(smoke_system_directory)) {
		rmdir(system_directory);
		fprintf(stderr, "smoke firmware directory path is too long\n");
		return 1;
	}
	if (snprintf(smoke_d64_1_path, sizeof(smoke_d64_1_path),
		     "%s/d64_1.rom", system_directory) < 0 ||
	    (size_t)snprintf(smoke_d64_1_path,
			     sizeof(smoke_d64_1_path),
			     "%s/d64_1.rom", system_directory) >=
		    sizeof(smoke_d64_1_path) ||
	    snprintf(smoke_d64_2_path, sizeof(smoke_d64_2_path),
		     "%s/d64_2.rom", system_directory) < 0 ||
	    (size_t)snprintf(smoke_d64_2_path,
			     sizeof(smoke_d64_2_path),
			     "%s/d64_2.rom", system_directory) >=
		    sizeof(smoke_d64_2_path)) {
		rmdir(system_directory);
		fprintf(stderr, "smoke firmware path is too long\n");
		return 1;
	}
	atexit(smoke_cleanup);
	FILE *firmware1 = fopen(smoke_d64_1_path, "wb");
	FILE *firmware2 = fopen(smoke_d64_2_path, "wb");
	uint8_t d64_rom[16384] = {0};
	if (!firmware1 || !firmware2 ||
	    fwrite(d64_rom, 1, sizeof(d64_rom), firmware1) !=
		    sizeof(d64_rom) ||
	    fclose(firmware1) != 0 ||
	    fwrite(d64_rom, 1, sizeof(d64_rom), firmware2) !=
		    sizeof(d64_rom) ||
	    fclose(firmware2) != 0) {
		if (firmware1)
			fclose(firmware1);
		if (firmware2)
			fclose(firmware2);
		fprintf(stderr, "could not create smoke Dragon 64 firmware\n");
		return 1;
	}

	dlerror();
	void *handle = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
	if (!handle) {
		fprintf(stderr, "could not load %s: %s\n", argv[1], dlerror());
		return 1;
	}

	retro_set_environment_fn set_environment;
	retro_set_video_refresh_fn set_video_refresh;
	retro_set_audio_sample_fn set_audio_sample;
	retro_set_audio_sample_batch_fn set_audio_sample_batch;
	retro_set_input_poll_fn set_input_poll;
	retro_set_input_state_fn set_input_state;
	retro_set_controller_port_device_fn set_controller_port_device;
	retro_init_fn init;
	retro_deinit_fn deinit;
	retro_api_version_fn api_version;
	retro_get_system_info_fn get_system_info;
	retro_get_system_av_info_fn get_system_av_info;
	retro_reset_fn reset;
	retro_run_fn run;
	retro_serialize_size_fn serialize_size;
	retro_serialize_fn serialize;
	retro_unserialize_fn unserialize;
	retro_load_game_fn load_game;
	retro_load_game_special_fn load_game_special;
	retro_unload_game_fn unload_game;
	retro_get_region_fn get_region;
	retro_get_memory_data_fn get_memory_data;
	retro_get_memory_size_fn get_memory_size;
	void (*draw_overlay)(uint32_t *, unsigned, unsigned);
	void (*read_input_options)(void);
	void (*input_run)(void);
	bool (*write_patch)(const char *, const char *, const char *);
	bool (*apply_patch)(const char *, const char *, char *, size_t);

	REQUIRE_SYMBOL(handle, retro_set_environment, set_environment);
	REQUIRE_SYMBOL(handle, retro_set_video_refresh, set_video_refresh);
	REQUIRE_SYMBOL(handle, retro_set_audio_sample, set_audio_sample);
	REQUIRE_SYMBOL(handle, retro_set_audio_sample_batch, set_audio_sample_batch);
	REQUIRE_SYMBOL(handle, retro_set_input_poll, set_input_poll);
	REQUIRE_SYMBOL(handle, retro_set_input_state, set_input_state);
	REQUIRE_SYMBOL(handle, retro_set_controller_port_device, set_controller_port_device);
	REQUIRE_SYMBOL(handle, retro_init, init);
	REQUIRE_SYMBOL(handle, retro_deinit, deinit);
	REQUIRE_SYMBOL(handle, retro_api_version, api_version);
	REQUIRE_SYMBOL(handle, retro_get_system_info, get_system_info);
	REQUIRE_SYMBOL(handle, retro_get_system_av_info, get_system_av_info);
	REQUIRE_SYMBOL(handle, retro_reset, reset);
	REQUIRE_SYMBOL(handle, retro_run, run);
	REQUIRE_SYMBOL(handle, retro_serialize_size, serialize_size);
	REQUIRE_SYMBOL(handle, retro_serialize, serialize);
	REQUIRE_SYMBOL(handle, retro_unserialize, unserialize);
	REQUIRE_SYMBOL(handle, retro_load_game, load_game);
	REQUIRE_SYMBOL(handle, retro_load_game_special, load_game_special);
	REQUIRE_SYMBOL(handle, retro_unload_game, unload_game);
	REQUIRE_SYMBOL(handle, retro_get_region, get_region);
	REQUIRE_SYMBOL(handle, retro_get_memory_data, get_memory_data);
	REQUIRE_SYMBOL(handle, retro_get_memory_size, get_memory_size);
	REQUIRE_SYMBOL(handle, libretro_input_draw_overlay, draw_overlay);
	REQUIRE_SYMBOL(handle, libretro_input_read_options, read_input_options);
	REQUIRE_SYMBOL(handle, libretro_input_run, input_run);
	REQUIRE_SYMBOL(handle, disk_patch_write, write_patch);
	REQUIRE_SYMBOL(handle, disk_patch_apply, apply_patch);

	set_environment(smoke_environment);
	if (!smoke_visibility_callback || !smoke_visibility_callback()) {
		fprintf(stderr, "core option visibility callback did not hide dependent options\n");
		return 1;
	}
	for (unsigned i = 0; i < 6; ++i) {
		if (smoke_visibility[i]) {
			fprintf(stderr, "dependent option %s should be hidden\n", smoke_visibility_keys[i]);
			return 1;
		}
	}
	smoke_show_advanced = true;
	if (!smoke_visibility_callback() || smoke_visibility_callback()) {
		fprintf(stderr, "core option visibility change detection failed\n");
		return 1;
	}
	for (unsigned i = 0; i < 6; ++i) {
		if (!smoke_visibility[i]) {
			fprintf(stderr, "dependent option %s should be visible\n", smoke_visibility_keys[i]);
			return 1;
		}
	}
	smoke_show_advanced = false;
	(void)smoke_visibility_callback();
	set_video_refresh(smoke_video_refresh);
	set_audio_sample(smoke_audio_sample);
	set_audio_sample_batch(smoke_audio_sample_batch);
	set_input_poll(smoke_input_poll);
	set_input_state(smoke_input_state);
	set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
	set_controller_port_device(1, RETRO_DEVICE_JOYPAD);

	if (api_version() != RETRO_API_VERSION) {
		fprintf(stderr, "unexpected libretro API version\n");
		dlclose(handle);
		return 1;
	}

	struct retro_system_info system_info = {0};
	get_system_info(&system_info);
	if (!system_info.library_name || strcmp(system_info.library_name, "LibReXRoar") != 0 ||
	    !system_info.valid_extensions || system_info.need_fullpath != true) {
		fprintf(stderr, "unexpected retro_get_system_info result\n");
		dlclose(handle);
		return 1;
	}

	init();
	if (!smoke_disk_control || smoke_disk_control->get_num_images() != 0 ||
	    !smoke_disk_control->add_image_index()) {
		fprintf(stderr, "disk-control interface did not initialize correctly\n");
		deinit();
		dlclose(handle);
		return 1;
	}
	struct retro_game_info disk_info = {
		.path = "/tmp/librexroar-smoke.dsk",
	};
	if (smoke_disk_control->get_num_images() != 1)
		fprintf(stderr, "disk-control image count did not become 1\n");
	else if (!smoke_disk_control->set_eject_state(true))
		fprintf(stderr, "disk-control eject callback failed\n");
	else if (!smoke_disk_control->replace_image_index(0, &disk_info))
		fprintf(stderr, "disk-control replace-image callback failed\n");
	else if (!smoke_disk_control->set_image_index(0))
		fprintf(stderr, "disk-control set-image-index callback failed\n");
	else if (!smoke_disk_control->set_eject_state(false))
		fprintf(stderr, "disk-control close callback failed\n");
	else if (smoke_disk_control->get_image_index() != 0)
		fprintf(stderr, "disk-control image index did not become 0\n");
	else if (!smoke_disk_control->set_eject_state(true))
		fprintf(stderr, "disk-control second eject callback failed\n");
	else if (!smoke_disk_control->replace_image_index(0, NULL))
		fprintf(stderr, "disk-control remove-image callback failed\n");
	else if (smoke_disk_control->get_num_images() != 0)
		fprintf(stderr, "disk-control image count did not return to 0\n");
	else
		goto disk_smoke_complete;
	deinit();
	dlclose(handle);
	return 1;
disk_smoke_complete:
	struct retro_system_av_info av_info = {0};
	get_system_av_info(&av_info);
	if (av_info.geometry.base_width == 0 || av_info.geometry.base_height == 0 ||
	    av_info.geometry.max_width == 0 || av_info.geometry.max_height == 0 ||
	    av_info.timing.sample_rate == 0.0 || av_info.timing.fps == 0.0) {
		fprintf(stderr, "invalid retro_get_system_av_info result\n");
		deinit();
		dlclose(handle);
		return 1;
	}
	for (unsigned frame = 0; frame < 10; ++frame)
		run();
	reset();

	if (serialize_size() == 0) {
		fprintf(stderr, "retro_serialize_size returned zero\n");
		deinit();
		dlclose(handle);
		return 1;
	}
	if (snprintf(smoke_tape_output_path, sizeof(smoke_tape_output_path),
		     "%s/no-content.save.cas", smoke_system_directory) >= (int)sizeof(smoke_tape_output_path)) {
		fprintf(stderr, "tape output path is too long\n");
		return 1;
	}
	static const unsigned char tape_fixture[] = { 0x55, 0x55, 0x3c, 0x00 };
	FILE *tape_file = fopen(smoke_tape_output_path, "wb");
	if (!tape_file || fwrite(tape_fixture, 1, sizeof(tape_fixture), tape_file) != sizeof(tape_fixture) ||
	    fclose(tape_file) != 0) {
		fprintf(stderr, "could not create tape fixture\n");
		return 1;
	}
	smoke_tape_output = true;
	if (!load_game(NULL)) {
		fprintf(stderr, "retro_load_game(NULL) did not start no-game mode\n");
		deinit();
		dlclose(handle);
		return 1;
	}
	for (unsigned i = 0; i < 10; ++i)
		run();
	if (smoke_video_duplicates < 4 || smoke_video_duplicates > 6 ||
	    smoke_video_frames < 4) {
		fprintf(stderr, "frameskip 1 produced %u rendered and %u duplicate frames\n",
			smoke_video_frames, smoke_video_duplicates);
		return 1;
	}
	smoke_frameskip = "5";
	smoke_options_updated = true;
	smoke_video_duplicates = 0;
	smoke_video_frames = 0;
	for (unsigned i = 0; i < 30; ++i)
		run();
	if (smoke_video_duplicates < 24 || smoke_video_duplicates > 26 ||
	    smoke_video_frames < 4) {
		fprintf(stderr, "frameskip 5 produced %u rendered and %u duplicate frames\n",
			smoke_video_frames, smoke_video_duplicates);
		return 1;
	}
	smoke_frameskip = "0";
	smoke_options_updated = true;
	smoke_video_duplicates = 0;
	smoke_video_frames = 0;
	run();
	if (smoke_video_duplicates != 0 || smoke_video_frames != 1) {
		fprintf(stderr, "live frameskip update did not render the next frame\n");
		return 1;
	}
	struct xroar *core = dlsym(handle, "xroar");
	if (!core || !core->keyboard_interface) {
		fprintf(stderr, "keyboard interface unavailable\n");
		return 1;
	}
	struct vo_render *renderer = core->vo_interface->renderer;
	int default_fs = renderer->cmp.fs;
	int default_fsc = renderer->cmp.fsc;
	int default_system = renderer->cmp.system;
	smoke_composite_override = true;
	smoke_options_updated = true;
	run();
	if (renderer->cmp.fs != VO_RENDER_FS_14_23753 ||
	    renderer->cmp.fsc != VO_RENDER_FSC_3_579545 ||
	    renderer->cmp.system != VO_RENDER_SYSTEM_NTSC || !renderer->cmp.colour_killer) {
		fprintf(stderr, "composite option overrides were not applied\n");
		return 1;
	}
	smoke_composite_override = false;
	smoke_options_updated = true;
	run();
	if (renderer->cmp.fs != default_fs || renderer->cmp.fsc != default_fsc ||
	    renderer->cmp.system != default_system || renderer->cmp.colour_killer) {
		fprintf(stderr, "composite machine defaults were not restored\n");
		return 1;
	}
	struct keyboard_interface *keyboard = core->keyboard_interface;
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_SELECT);
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_B);
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_DOWN);
	smoke_joypad_buttons = 1u << RETRO_DEVICE_ID_JOYPAD_A;
	input_run();
	if (!smoke_key_pressed(keyboard, DSCAN_1) || !smoke_key_pressed(keyboard, DSCAN_SHIFT)) {
		fprintf(stderr, "OSK symbol did not press the expected chord\n");
		return 1;
	}
	smoke_joypad_buttons = 0;
	input_run();
	if (smoke_key_pressed(keyboard, DSCAN_1) || smoke_key_pressed(keyboard, DSCAN_SHIFT)) {
		fprintf(stderr, "OSK symbol chord did not release: key=%d shift=%d\n",
			smoke_key_pressed(keyboard, DSCAN_1), smoke_key_pressed(keyboard, DSCAN_SHIFT));
		return 1;
	}
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_UP);
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_UP);
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_A);
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_DOWN);
	smoke_joypad_buttons = 1u << RETRO_DEVICE_ID_JOYPAD_A;
	input_run();
	if (!smoke_key_pressed(keyboard, DSCAN_1) || !smoke_key_pressed(keyboard, DSCAN_SHIFT)) {
		fprintf(stderr, "OSK sticky Shift did not modify the next key\n");
		return 1;
	}
	smoke_joypad_buttons = 0;
	input_run();
	if (smoke_key_pressed(keyboard, DSCAN_1) || smoke_key_pressed(keyboard, DSCAN_SHIFT)) {
		fprintf(stderr, "OSK sticky Shift did not release\n");
		return 1;
	}
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_B);
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_SELECT);
	if (!smoke_tape_output_attached) {
		fprintf(stderr, "tape output was not attached\n");
		return 1;
	}
	reset();
	keyboard = core->keyboard_interface;
	tape_file = fopen(smoke_tape_output_path, "rb");
	unsigned char tape_readback[sizeof(tape_fixture)];
	if (!tape_file || fread(tape_readback, 1, sizeof(tape_readback), tape_file) != sizeof(tape_readback) ||
	    memcmp(tape_fixture, tape_readback, sizeof(tape_fixture)) != 0 || fclose(tape_file) != 0) {
		fprintf(stderr, "reset did not preserve existing tape output\n");
		return 1;
	}
	/* Composite onto a known background, including the overlapping key and panel. */
	enum { test_width = 200, test_height = 200 };
	uint32_t opaque[test_width * test_height];
	uint32_t blended[test_width * test_height];
	const uint32_t background = 0xff6496c8;
	const char *opacity_options[] = { "20%", "40%", "60%", "80%", "100%" };
	smoke_toggle_osk = true;
	run();
	smoke_toggle_osk = false;
	run();
	for (unsigned i = 0; i < test_width * test_height; ++i)
		opaque[i] = background;
	draw_overlay(opaque, test_width, test_height);
	if (opaque[0] != background || opaque[45 * test_width] != 0xff101820 ||
	    opaque[70 * test_width + 7] != 0xffd08030) {
		fprintf(stderr, "opaque on-screen keyboard did not render as expected\n");
		return 1;
	}
	for (unsigned option = 0; option < 5; ++option) {
		smoke_osk_opacity = opacity_options[option];
		read_input_options();
		for (unsigned i = 0; i < test_width * test_height; ++i)
			blended[i] = background;
		draw_overlay(blended, test_width, test_height);
		unsigned alpha = (option + 1) * 20;
		for (unsigned i = 0; i < test_width * test_height; ++i) {
			uint32_t expected = 0xff000000;
			for (unsigned shift = 0; shift < 24; shift += 8)
				expected |= ((((opaque[i] >> shift) & 255) * alpha +
					      ((background >> shift) & 255) * (100 - alpha)) / 100) << shift;
			if (blended[i] != expected) {
				fprintf(stderr, "OSK %s mismatch at pixel %u: %08x != %08x\n",
					opacity_options[option], i, blended[i], expected);
				return 1;
			}
		}
	}
	if (!smoke_check_osk_cache(draw_overlay, read_input_options, 200, 200)) return 1;
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_B);
	if (!smoke_check_osk_cache(draw_overlay, read_input_options, 200, 200)) return 1;
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_RIGHT);
	if (!smoke_check_osk_cache(draw_overlay, read_input_options, 200, 200)) return 1;
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_UP);
	for (unsigned i = 0; i < 3; ++i)
		smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_RIGHT);
	smoke_osk_tap(input_run, RETRO_DEVICE_ID_JOYPAD_A);
	if (!smoke_check_osk_cache(draw_overlay, read_input_options, 200, 200) ||
	    !smoke_check_osk_cache(draw_overlay, read_input_options, 220, 150) ||
	    !smoke_check_osk_cache(draw_overlay, read_input_options, 200, 200)) return 1;
	struct dkey_chord saved_chord = keyboard->keymap.unicode_to_dkey['!'];
	keyboard->keymap.unicode_to_dkey['!'] = (struct dkey_chord){ DSCAN_INVALID, 0 };
	if (!smoke_check_osk_cache(draw_overlay, read_input_options, 200, 200)) return 1;
	keyboard->keymap.unicode_to_dkey['!'] = saved_chord;
	if (!smoke_check_osk_cache(draw_overlay, read_input_options, 200, 200)) return 1;
	smoke_osk_opacity = NULL;
	read_input_options();
	smoke_toggle_osk = true;
	run();
	smoke_toggle_osk = false;
	run();
	for (unsigned frame = 0; frame < 120; ++frame)
		run();

	size_t state_size = serialize_size();
	if (state_size < 20) {
		fprintf(stderr, "save-state size is too small\n");
		deinit();
		dlclose(handle);
		return 1;
	}
	uint8_t *state_before = calloc(1, state_size);
	uint8_t *state_repeat = calloc(1, state_size);
	uint8_t *state_changed = calloc(1, state_size);
	uint8_t *state_restored = calloc(1, state_size);
	uint8_t *state_restored_repeat = calloc(1, state_size);
	uint8_t *state_corrupt = calloc(1, state_size);
	if (!state_before || !state_repeat || !state_changed ||
	    !state_restored || !state_restored_repeat || !state_corrupt) {
		fprintf(stderr, "could not allocate save-state buffers\n");
		free(state_before);
		free(state_repeat);
		free(state_changed);
		free(state_restored);
		free(state_restored_repeat);
		free(state_corrupt);
		deinit();
		dlclose(handle);
		return 1;
	}
	if (!serialize(state_before, state_size) ||
	    !serialize(state_repeat, state_size)) {
		fprintf(stderr, "could not serialize no-game state\n");
		goto save_state_failure;
	}
	if (memcmp(state_before, state_repeat, state_size) != 0) {
		fprintf(stderr, "unchanged state serialization is not determinate\n");
		goto save_state_failure;
	}

	for (unsigned frame = 0; frame < 10; ++frame)
		run();
	if (!serialize(state_changed, state_size)) {
		fprintf(stderr, "could not serialize changed state\n");
		goto save_state_failure;
	}
	if (memcmp(state_before, state_changed, state_size) == 0) {
		fprintf(stderr, "different emulation states produced identical save-state data\n");
		goto save_state_failure;
	}

	if (!unserialize(state_before, state_size)) {
		fprintf(stderr, "could not restore serialized no-game state\n");
		goto save_state_failure;
	}
	if (!serialize(state_restored, state_size)) {
		fprintf(stderr, "could not reserialize restored no-game state\n");
		goto save_state_failure;
	}
	if (!serialize(state_restored_repeat, state_size)) {
		fprintf(stderr, "could not repeat serialization after restore\n");
		goto save_state_failure;
	}
	if (memcmp(state_restored, state_restored_repeat, state_size) != 0) {
		fprintf(stderr, "state serialization is not determinate after restore\n");
		goto save_state_failure;
	}

	memcpy(state_corrupt, state_before, state_size);
	state_corrupt[20] ^= 0x80;
	if (unserialize(state_corrupt, state_size)) {
		fprintf(stderr, "corrupt save state unexpectedly passed CRC validation\n");
		goto save_state_failure;
	}

	free(state_before);
	free(state_repeat);
	free(state_changed);
	free(state_restored);
	free(state_restored_repeat);
	free(state_corrupt);

	goto save_state_success;

save_state_failure:
	free(state_before);
	free(state_repeat);
	free(state_changed);
	free(state_restored);
	free(state_restored_repeat);
	free(state_corrupt);
	deinit();
	dlclose(handle);
	return 1;

save_state_success:
	if (load_game_special(0, NULL, 0)) {
		fprintf(stderr, "retro_load_game_special unexpectedly succeeded\n");
		deinit();
		dlclose(handle);
		return 1;
	}
	if (get_region() != RETRO_REGION_PAL) {
		fprintf(stderr, "unexpected region\n");
		deinit();
		dlclose(handle);
		return 1;
	}
	if (get_memory_data(0) != NULL || get_memory_size(0) != 0) {
		fprintf(stderr, "unexpected memory interface result\n");
		deinit();
		dlclose(handle);
		return 1;
	}

	unserialize(NULL, 0);
	serialize(NULL, 0);
	unload_game();
	if (snprintf(smoke_tape_base_path, sizeof(smoke_tape_base_path), "%s/game.cas", smoke_system_directory) >= (int)sizeof(smoke_tape_base_path) ||
	    snprintf(smoke_tape_changed_path, sizeof(smoke_tape_changed_path), "%s/changed.cas", smoke_system_directory) >= (int)sizeof(smoke_tape_changed_path) ||
	    snprintf(smoke_tape_patch_path, sizeof(smoke_tape_patch_path), "%s/game.cas.lrxpatch", smoke_system_directory) >= (int)sizeof(smoke_tape_patch_path)) {
		fprintf(stderr, "tape fixture path is too long\n");
		return 1;
	}
	static const uint8_t original_cas[] = { 0x55, 0x55, 0x3c, 0, 0 };
	static const uint8_t changed_cas[] = { 0x55, 0x55, 0x3c, 0, 0, 0x55, 0x55, 0x3c };
	FILE *original = fopen(smoke_tape_base_path, "wb");
	FILE *changed = fopen(smoke_tape_changed_path, "wb");
	if (!original || !changed ||
	    fwrite(original_cas, 1, sizeof(original_cas), original) != sizeof(original_cas) ||
	    fwrite(changed_cas, 1, sizeof(changed_cas), changed) != sizeof(changed_cas) ||
	    fclose(original) != 0 || fclose(changed) != 0 ||
	    !write_patch(smoke_tape_base_path, smoke_system_directory, smoke_tape_changed_path)) {
		fprintf(stderr, "could not prepare patched tape fixture\n");
		return 1;
	}
	struct retro_game_info cassette = { .path = smoke_tape_base_path };
	smoke_tape_output_attached = false;
	if (!load_game(&cassette)) {
		fprintf(stderr, "could not load patched cassette\n");
		return 1;
	}
	if (!smoke_tape_output_attached) {
		fprintf(stderr, "patched cassette output was not attached\n");
		return 1;
	}
	reset();
	unload_game();
	char restored_path[4096];
	if (!apply_patch(smoke_tape_base_path, smoke_system_directory, restored_path, sizeof(restored_path))) {
		fprintf(stderr, "could not reapply cassette patch\n");
		return 1;
	}
	uint8_t restored[sizeof(changed_cas)];
	FILE *restored_file = fopen(restored_path, "rb");
	original = fopen(smoke_tape_base_path, "rb");
	uint8_t original_read[sizeof(original_cas)];
	bool tape_ok = restored_file && original &&
		fread(restored, 1, sizeof(restored), restored_file) == sizeof(restored) &&
		memcmp(restored, changed_cas, sizeof(restored)) == 0 &&
		fread(original_read, 1, sizeof(original_read), original) == sizeof(original_read) &&
		memcmp(original_read, original_cas, sizeof(original_read)) == 0;
	if (restored_file) fclose(restored_file);
	if (original) fclose(original);
	unlink(restored_path);
	if (!tape_ok) {
		fprintf(stderr, "cassette patch or original was not preserved\n");
		return 1;
	}
	deinit();

	if (dlclose(handle) != 0) {
		fprintf(stderr, "could not close libretro core: %s\n", dlerror());
		return 1;
	}
	return 0;
}
