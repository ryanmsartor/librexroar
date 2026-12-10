/* SPDX-License-Identifier: GPL-3.0-only */
/* Exports the libretro API and coordinates XRoar lifecycle and content loading. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "libretro_internal.h"
#include "src/crc32.h"
#include "src/events.h"
#include "src/fs.h"
#include "src/joystick.h"
#include "src/machine.h"
#include "src/module.h"
#include "src/rom.h"
#include "src/ui.h"
#include "src/xroar.h"

static bool initialized;
static retro_environment_t environ_cb;

static void notify_auto_machine_selection(bool automatic, bool determined) {
	if (!automatic)
		return;

	const char *option = libretro_options_get("xroar_auto_machine_selection_popups");
	if (!option)
		option = "Only on failure";

	bool show = false;
	if (strcmp(option, "Off") == 0 ||
	    strcmp(option, "off") == 0) {
		return;
	} else if (strcmp(option, "Always") == 0 ||
		   strcmp(option, "always") == 0) {
		show = true;
	} else if (strcmp(option, "Only on failure") == 0 ||
		   strcmp(option, "only on failure") == 0) {
		show = !determined;
	} else {
		fprintf(stderr,
			"[xroar-libretro] Unknown Auto machine selection pop-ups option '%s'; using Only on failure.\n",
			option);
		show = !determined;
	}
	if (!show)
		return;

	const char *machine = xroar.machine_config ?
		xroar.machine_config->description : NULL;
	if (!machine || !*machine) {
		fprintf(stderr,
			"[xroar-libretro] Cannot report automatic machine selection: machine description is unavailable.\n");
		return;
	}

	char message[192];
	int length;
	if (determined) {
		length = snprintf(message, sizeof(message),
				  "Auto-selected machine: %s.", machine);
	} else {
		length = snprintf(message, sizeof(message),
				  "Machine could not be determined; falling back to %s.",
				  machine);
	}
	if (length < 0 || (size_t)length >= sizeof(message)) {
		fprintf(stderr,
			"[xroar-libretro] Cannot report automatic machine selection: message is too long.\n");
		return;
	}

	if (!environ_cb)
		return;
	struct retro_message_ext extended_message = {
		.msg = message,
		.duration = 5000,
		.priority = 1,
		.level = RETRO_LOG_INFO,
		.target = RETRO_MESSAGE_TARGET_OSD,
		.type = RETRO_MESSAGE_TYPE_NOTIFICATION,
	};
	if (environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE_EXT, &extended_message))
		return;

	struct retro_message legacy_message = {
		.msg = message,
		.frames = 250,
	};
	if (!environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &legacy_message))
		fprintf(stderr,
			"[xroar-libretro] Frontend does not support on-screen machine-selection notifications: %s\n",
			message);
}

static bool detect_machine(const char *path, char *machine, size_t machine_size) {
	FILE *file = fopen(path, "rb");
	if (!file)
		return false;

	off_t file_size = fs_file_size(file);
	uint32_t crc32 = CRC32_RESET;
	if (file_size > 0) {
		crc32 = fs_file_crc32(file);
		unsigned padding_size = (unsigned)((0x1000 -
			((uint64_t)file_size & 0xfff)) & 0xfff);
		if (padding_size != 0) {
			uint8_t padding[0xfff];
			memset(padding, 0xff, padding_size);
			crc32 = crc32_block(crc32, padding, padding_size);
			file_size += padding_size;
		}
	}
	fclose(file);

	if (file_size < 0 || (uint64_t)file_size > UINT32_MAX)
		return false;
	struct rom_meta *meta = rom_meta_by_crc32(crc32, (uint32_t)file_size);
	if (!meta || !meta->machine)
		return false;

	const char *separator = strchr(meta->machine, ',');
	size_t name_length = separator ? (size_t)(separator - meta->machine) :
		strlen(meta->machine);
	if (name_length == 0 || name_length >= machine_size) {
		fprintf(stderr, "[xroar-libretro] Invalid machine metadata for '%s'.\n", path);
		return false;
	}
	memcpy(machine, meta->machine, name_length);
	machine[name_length] = '\0';
	return true;
}

static bool libretro_file_exists(const char *directory, const char *filename) {
	if (!directory || !*directory || !filename)
		return false;
	char path[4096];
	int length = snprintf(path, sizeof(path), "%s/%s", directory, filename);
	if (length < 0 || (size_t)length >= sizeof(path))
		return false;
	struct stat status;
	return stat(path, &status) == 0 && S_ISREG(status.st_mode);
}

static const char *dos_candidate_machine(const char *dos_option,
					 const char *system_directory) {
	if (!dos_option || !system_directory || !*system_directory)
		return NULL;
	if (strcmp(dos_option, "DragonDOS") == 0 ||
	    strcmp(dos_option, "DeltaDOS") == 0) {
		if ((libretro_file_exists(system_directory, "d64_1.rom") ||
		     libretro_file_exists(system_directory, "d64_2.rom") ||
		     libretro_file_exists(system_directory, "d64rom1") ||
		     libretro_file_exists(system_directory, "d64rom2")))
			return "dragon64";
		if (libretro_file_exists(system_directory, "d32.rom"))
			return "dragon32";
	}
	if (strcmp(dos_option, "RS-DOS") == 0 ||
	    strcmp(dos_option, "Becker RS-DOS") == 0) {
		if (libretro_file_exists(system_directory, "bas13.rom") &&
		    libretro_file_exists(system_directory, "extbas11.rom"))
			return "coco";
	}
	return NULL;
}

void retro_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	libretro_options_set_environment(cb);
	libretro_input_set_environment(cb);
	libretro_video_set_environment(cb);
	libretro_disk_set_environment(cb);
}

void retro_set_video_refresh(retro_video_refresh_t cb) {
	libretro_video_set_refresh(cb);
}

void retro_set_audio_sample(retro_audio_sample_t cb) {
	libretro_audio_set_sample(cb);
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) {
	libretro_audio_set_batch(cb);
}

void retro_set_input_poll(retro_input_poll_t cb) {
	libretro_input_set_poll(cb);
}

void retro_set_input_state(retro_input_state_t cb) {
	libretro_input_set_state(cb);
}

void retro_set_controller_port_device(unsigned port, unsigned device) {
	libretro_input_set_controller_port_device(port, device);
}

void retro_init(void) {
	ui_module_list = libretro_video_ui_modules();
	libretro_video_init();
	libretro_input_init();
	libretro_disk_init();
}

void retro_deinit(void) {
	if (initialized) {
		libretro_input_release_all();
		libretro_input_set_active(false);
		libretro_disk_save_patches();
		xroar_shutdown();
		initialized = false;
	}
	libretro_audio_attach(NULL);
	libretro_video_reset();
	libretro_disk_reset();
}

unsigned retro_api_version(void) {
	return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info *info) {
	*info = (struct retro_system_info){
		.library_name = "LibReXRoar",
		.library_version = "v0.3.0 (1.14.0.dev)",
		.valid_extensions = "cas|wav|vdk|dsk|os9|dmk|bin|dgn|cco|hex|s19|k7|sn|ram|rom|ccc|bas|asc|vhd|ide|img|m3u|m3u8",
		.need_fullpath = true,
		.block_extract = false,
	};
}

void retro_get_system_av_info(struct retro_system_av_info *info) {
	libretro_video_get_av_info(info);
}

void retro_reset(void) {
	if (initialized)
		xroar_hard_reset();
}

static bool start_xroar(const char *machine, bool no_game,
			const char *load_path, const char *dos_cart,
			const char *disk_base_path) {
	ui_module_list = libretro_video_ui_modules();
	ao_module_list = libretro_audio_modules();
	const char *ram_size = libretro_options_ram_size(machine);
	const char *cpu = libretro_options_cpu(machine);
	const char *bas_rom = libretro_options_bas_rom(machine);
	const char *extbas_rom = libretro_options_extbas_rom(machine);
	const char *altbas_rom = libretro_options_altbas_rom(machine);
	const char *system_dir = libretro_options_system_directory();
	char tape_pan_argument[16];
	char tape_hysteresis_argument[16];
	char tape_rewrite_gap_argument[16];
	char tape_rewrite_leader_argument[16];

	char *argv[64];
	int argc = 0;
	argv[argc++] = "xroar-libretro";
	argv[argc++] = "-no-c";
	argv[argc++] = "-ui";
	argv[argc++] = "libretro";
	argv[argc++] = "-ao";
	argv[argc++] = "libretro";
	if (!libretro_options_fast_tape_loading())
		argv[argc++] = "-no-tape-fast";
	snprintf(tape_pan_argument, sizeof(tape_pan_argument),
		 "%.2f", libretro_options_tape_pan());
	argv[argc++] = "-tape-pan";
	argv[argc++] = tape_pan_argument;
	snprintf(tape_hysteresis_argument, sizeof(tape_hysteresis_argument),
		 "%.0f", libretro_options_tape_hysteresis());
	argv[argc++] = "-tape-hysteresis";
	argv[argc++] = tape_hysteresis_argument;
	if (!libretro_options_tape_pad_auto())
		argv[argc++] = "-no-tape-pad-auto";
	if (libretro_options_tape_rewrite())
		argv[argc++] = "-tape-rewrite";
	snprintf(tape_rewrite_gap_argument, sizeof(tape_rewrite_gap_argument),
		 "%u", libretro_options_tape_rewrite_gap_ms());
	argv[argc++] = "-tape-rewrite-gap-ms";
	argv[argc++] = tape_rewrite_gap_argument;
	snprintf(tape_rewrite_leader_argument,
		 sizeof(tape_rewrite_leader_argument),
		 "%u", libretro_options_tape_rewrite_leader());
	argv[argc++] = "-tape-rewrite-leader";
	argv[argc++] = tape_rewrite_leader_argument;
	if (!libretro_options_disk_write_back())
		argv[argc++] = "-no-disk-write-back";
	if (!libretro_options_disk_auto_os9())
		argv[argc++] = "-no-disk-auto-os9";
	if (!libretro_options_disk_auto_sd())
		argv[argc++] = "-no-disk-auto-sd";
	if (machine) {
		argv[argc++] = "-machine";
		argv[argc++] = (char *)machine;
	}
	if (cpu) {
		argv[argc++] = "-machine-cpu";
		argv[argc++] = (char *)cpu;
	}
	if (ram_size) {
		argv[argc++] = "-ram";
		argv[argc++] = (char *)ram_size;
	}
	if (bas_rom) {
		argv[argc++] = "-bas";
		argv[argc++] = (char *)bas_rom;
	}
	if (extbas_rom) {
		argv[argc++] = "-extbas";
		argv[argc++] = (char *)extbas_rom;
	}
	if (altbas_rom) {
		argv[argc++] = "-altbas";
		argv[argc++] = (char *)altbas_rom;
	}
	if (dos_cart) {
		if (strcmp(dos_cart, "none") == 0) {
			argv[argc++] = "-nodos";
		} else {
			argv[argc++] = "-cart";
			argv[argc++] = (char *)dos_cart;
		}
	}
	argv[argc++] = "-joy";
	argv[argc++] = "joy0";
	argv[argc++] = "-joy-axis";
	argv[argc++] = "X=libretro:0";
	argv[argc++] = "-joy-axis";
	argv[argc++] = "Y=libretro:0";
	argv[argc++] = "-joy-button";
	argv[argc++] = "0=libretro:0";
	argv[argc++] = "-joy-button";
	argv[argc++] = "1=libretro:0";
	argv[argc++] = "-joy";
	argv[argc++] = "joy1";
	argv[argc++] = "-joy-axis";
	argv[argc++] = "X=libretro:1";
	argv[argc++] = "-joy-axis";
	argv[argc++] = "Y=libretro:1";
	argv[argc++] = "-joy-button";
	argv[argc++] = "0=libretro:1";
	argv[argc++] = "-joy-button";
	argv[argc++] = "1=libretro:1";
	argv[argc++] = "-joy";
	argv[argc++] = "joy0";
	if (system_dir && *system_dir) {
		argv[argc++] = "-rompath";
		argv[argc++] = (char *)system_dir;
	}
	if (load_path)
		argv[argc++] = (char *)load_path;
	argv[argc] = NULL;

	struct ui_interface *ui = xroar_init(argc, argv);
	if (!ui)
		return false;
	xroar_init_finish();
	initialized = true;
	libretro_input_set_active(true);
	libretro_video_content_loaded();
	if (!no_game && disk_base_path)
		libretro_disk_content_loaded(disk_base_path);
	libretro_audio_attach(xroar.ao_interface);
	return true;
}

bool retro_load_game(const struct retro_game_info *game) {
	if (initialized)
		retro_deinit();
	bool no_game = !game || !game->path;

	ui_module_list = libretro_video_ui_modules();
	ao_module_list = libretro_audio_modules();
	libretro_input_read_options();
	char playlist_disk_path[4096];
	char base_disk_path[4096];
	const char *load_path = NULL;
	if (!no_game) {
		if (snprintf(base_disk_path, sizeof(base_disk_path),
			     "%s", game->path) < 0)
			return false;
		load_path = base_disk_path;
		if (libretro_disk_prepare_playlist(game->path, playlist_disk_path,
						   sizeof(playlist_disk_path))) {
			if (snprintf(base_disk_path, sizeof(base_disk_path),
				     "%s", playlist_disk_path) < 0)
				return false;
		}
		libretro_disk_prepare_content(base_disk_path);
		const char *mounted_path = libretro_disk_mounted_path();
		if (mounted_path)
			load_path = mounted_path;
	}
	char detected_machine[32];
	const char *machine = libretro_options_selected_machine();
	bool automatic_machine = machine == NULL;
	if (!no_game && !machine &&
	    detect_machine(load_path, detected_machine, sizeof(detected_machine)))
		machine = detected_machine;
	bool machine_determined = machine != NULL;

	if (no_game && !machine) {
		const char *dos_option = libretro_options_get("xroar_dos_cart");
		const char *system_directory =
			libretro_options_system_directory();
		const char *candidate =
			dos_candidate_machine(dos_option, system_directory);
		if (candidate) {
			machine = candidate;
			machine_determined = true;
			automatic_machine = true;
		}
	}

	const char *dos_cart = no_game ?
		libretro_options_dos_cart(machine) : NULL;
	if (!start_xroar(machine, no_game, load_path, dos_cart,
			  no_game ? NULL : base_disk_path))
		return false;
	if (!no_game)
		notify_auto_machine_selection(automatic_machine, machine_determined);
	return true;
}

bool retro_load_game_special(unsigned game_type, const struct retro_game_info *info,
			     size_t num_info) {
	(void)game_type;
	(void)info;
	(void)num_info;
	return false;
}

void retro_unload_game(void) {
	retro_deinit();
}

void retro_run(void) {
	if (!initialized)
		return;
	if (libretro_options_updated()) {
		libretro_input_read_options();
		libretro_video_apply_options();
		libretro_disk_apply_options();
		ui_update_state(-1, ui_tag_tape_flag_pad_auto,
				libretro_options_tape_pad_auto(), NULL);
		ui_update_state(-1, ui_tag_tape_flag_rewrite,
				libretro_options_tape_rewrite(), NULL);
	}
	libretro_input_run();
	unsigned frame_rate = libretro_video_frame_rate();
	xroar_run((int)(EVENT_TICK_RATE / frame_rate));
	libretro_video_present();
	libretro_audio_run(frame_rate);
	libretro_video_update_system_av_info();
}

void retro_cheat_reset(void) {
}

void retro_cheat_set(unsigned index, bool enabled, const char *code) {
	(void)index;
	(void)enabled;
	(void)code;
}

unsigned retro_get_region(void) {
	return RETRO_REGION_PAL;
}

void *retro_get_memory_data(unsigned id) {
	(void)id;
	return NULL;
}

size_t retro_get_memory_size(unsigned id) {
	(void)id;
	return 0;
}
