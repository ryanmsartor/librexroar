/* SPDX-License-Identifier: GPL-3.0-only */
/* Exports the libretro API and coordinates XRoar lifecycle and content loading. */
#include <stddef.h>
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "disk_patch.h"
#include "libretro_internal.h"
#include "src/crc32.h"
#include "src/events.h"
#include "src/fs.h"
#include "src/joystick.h"
#include "src/machine.h"
#include "src/module.h"
#include "src/tape.h"
#include "src/rom.h"
#include "src/ui.h"
#include "src/xroar.h"

#define AUTO_FRAMESKIP_ENTER_PERCENT 95
#define AUTO_FRAMESKIP_EXIT_PERCENT 80
#define AUTO_FRAMESKIP_ENTER_FRAMES 30
#define AUTO_FRAMESKIP_EXIT_FRAMES 180

static bool initialized;
static retro_environment_t environ_cb;
static struct retro_perf_callback perf_cb;
static bool perf_timer_available;
static bool perf_timer_warning_reported;
static bool frameskip_configured;
static int configured_frameskip;
static unsigned adaptive_frameskip;
static uint64_t frame_time_average_us;
static bool frame_time_average_initialized;
static unsigned overload_frame_count;
static unsigned headroom_frame_count;
static char tape_output_path[4096];
static char tape_base_path[4096];
static char tape_mount_path[4096];
static bool tape_patch_dirty;
static char auto_run_command[32];
static unsigned auto_run_delay_frames;

void libretro_cancel_disk_auto_run(void) {
	auto_run_command[0] = '\0';
	auto_run_delay_frames = 0;
	libretro_input_clear_type_text();
}

static void schedule_disk_auto_run(const char *path, int selection) {
	bool binary = selection >= 10 && selection < 20;
	unsigned file_index = selection == 0 || selection == 10 ?
		0 : (unsigned)(binary ? selection - 10 : selection);
	char program[sizeof(auto_run_command)];
	bool found = false;

	if (selection == LIBRETRO_DISK_AUTO_RUN_PREFER_BASIC) {
		unsigned basic_count = libretro_disk_count_programs(path, false);
		if (basic_count == 1) {
			found = libretro_disk_find_program(
				path, false, 0, program, sizeof(program));
		} else if (basic_count == 0 &&
			   libretro_disk_count_programs(path, true) == 1) {
			binary = true;
			found = libretro_disk_find_program(
				path, true, 0, program, sizeof(program));
		}
	} else {
		found = libretro_disk_find_program(
			path, binary, file_index, program, sizeof(program));
	}

	char command[sizeof(auto_run_command) + 16];
	int length = found ?
		snprintf(command, sizeof(command),
			 binary ? "LOADM\"%s\":EXEC\n" : "RUN\"%s\"\n",
			 program) :
		snprintf(command, sizeof(command), "DIR\n");
	if (length > 0 && (size_t)length < sizeof(command)) {
		memcpy(auto_run_command, command, (size_t)length + 1);
		auto_run_delay_frames = 300;
	} else {
		auto_run_command[0] = '\0';
		auto_run_delay_frames = 0;
	}
}

static void configure_frameskip(void) {
	int selected_frameskip = libretro_options_frameskip();
	if (frameskip_configured && selected_frameskip == configured_frameskip)
		return;
	configured_frameskip = selected_frameskip;
	frameskip_configured = true;
	adaptive_frameskip = configured_frameskip > 0 ?
		(unsigned)configured_frameskip : 0;
	frame_time_average_us = 0;
	frame_time_average_initialized = false;
	overload_frame_count = 0;
	headroom_frame_count = 0;
	ui_update_state(-1, ui_tag_frameskip, (int)adaptive_frameskip, NULL);
	if (configured_frameskip < 0 && !perf_timer_available &&
	    !perf_timer_warning_reported) {
		fprintf(stderr,
			"[xroar-libretro] Auto frameskip requires frontend performance timing; using 0.\n");
		perf_timer_warning_reported = true;
	}
}

static void auto_frameskip_observe(uint64_t elapsed_us, unsigned frame_rate) {
	if (configured_frameskip >= 0 || !perf_timer_available || frame_rate == 0)
		return;
	if (!frame_time_average_initialized) {
		frame_time_average_us = elapsed_us;
		frame_time_average_initialized = true;
	} else {
		int64_t difference = (int64_t)elapsed_us - (int64_t)frame_time_average_us;
		frame_time_average_us = (uint64_t)((int64_t)frame_time_average_us + difference / 8);
	}
	uint64_t frame_budget_us = 1000000u / frame_rate;
	if (frame_time_average_us * 100 >=
	    frame_budget_us * AUTO_FRAMESKIP_ENTER_PERCENT) {
		overload_frame_count++;
		headroom_frame_count = 0;
	} else if (frame_time_average_us * 100 <=
		   frame_budget_us * AUTO_FRAMESKIP_EXIT_PERCENT) {
		headroom_frame_count++;
		overload_frame_count = 0;
	} else {
		overload_frame_count = 0;
		headroom_frame_count = 0;
	}
	if (overload_frame_count >= AUTO_FRAMESKIP_ENTER_FRAMES &&
	    adaptive_frameskip < 5) {
		adaptive_frameskip++;
		overload_frame_count = 0;
		headroom_frame_count = 0;
		ui_update_state(-1, ui_tag_frameskip, (int)adaptive_frameskip, NULL);
	} else if (headroom_frame_count >= AUTO_FRAMESKIP_EXIT_FRAMES &&
		   adaptive_frameskip > 0) {
		adaptive_frameskip--;
		overload_frame_count = 0;
		headroom_frame_count = 0;
		ui_update_state(-1, ui_tag_frameskip, (int)adaptive_frameskip, NULL);
	}
}

static void tape_output_message(const char *message, bool error) {
	fprintf(stderr, "[xroar-libretro] %s\n", message);
	if (!environ_cb)
		return;
	struct retro_message_ext ext = {
		.msg = message, .duration = 5000, .priority = 2,
		.level = error ? RETRO_LOG_ERROR : RETRO_LOG_INFO,
		.target = RETRO_MESSAGE_TARGET_OSD, .type = RETRO_MESSAGE_TYPE_NOTIFICATION,
	};
	if (!environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE_EXT, &ext)) {
		struct retro_message legacy = { .msg = message, .frames = 250 };
		(void)environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &legacy);
	}
}

static bool tape_output_attach(void) {
	if (!xroar.tape_interface || !tape_output_path[0])
		return false;
	/* Check read/write access before XRoar's CAS opener can fall back to "wb". */
	FILE *file = fopen(tape_output_path, "r+b");
	if (!file && errno == ENOENT)
		file = fopen(tape_output_path, "wbx");
	if (!file)
		return false;
	if (fclose(file) != 0)
		return false;
	return tape_open_writing(xroar.tape_interface, tape_output_path) == 0;
}

static bool tape_patch_save(void) {
	if (!tape_patch_dirty)
		return true;
	const char *directory = libretro_options_save_directory();
	if (!directory || !disk_patch_write(tape_base_path, directory, tape_mount_path)) {
		char message[sizeof(tape_mount_path) + 96];
		snprintf(message, sizeof(message),
			 "Could not save tape patch; recovered tape retained at %s", tape_mount_path);
		tape_output_message(message, true);
		return false;
	}
	tape_patch_dirty = false;
	return true;
}

static bool tape_prepare_content(const char *path) {
	if (!path || xroar_filetype_by_ext(path) != FILETYPE_CAS)
		return false;
	const char *directory = libretro_options_save_directory();
	char patch_path[4096];
	struct stat patch_stat;
	if (!directory || !*directory ||
	    !disk_patch_save_path(directory, path, patch_path, sizeof(patch_path)))
		return false;
	if (stat(patch_path, &patch_stat) == 0) {
		FILE *patch = fopen(patch_path, "rb");
		if (!patch)
			return false;
		fclose(patch);
	} else if (errno != ENOENT) {
		return false;
	}
	int length = snprintf(tape_base_path, sizeof(tape_base_path), "%s", path);
	if (length < 0 || (size_t)length >= sizeof(tape_base_path) ||
	    !disk_patch_apply(path, directory, tape_mount_path, sizeof(tape_mount_path))) {
		tape_base_path[0] = '\0';
		return false;
	}
	return true;
}

static void tape_output_start(const char *content_path) {
	tape_output_path[0] = '\0';
	const char *enabled = libretro_options_get("xroar_tape_output");
	if (!enabled || strcmp(enabled, "On") != 0)
		return;
	const char *directory = libretro_options_save_directory();
	if (content_path && xroar_filetype_by_ext(content_path) == FILETYPE_CAS) {
		if (!tape_mount_path[0]) {
			tape_output_message("Tape output disabled: could not safely apply the tape patch.", true);
			return;
		}
		snprintf(tape_output_path, sizeof(tape_output_path), "%s", tape_mount_path);
		if (!tape_output_attach()) {
			tape_output_path[0] = '\0';
			tape_output_message("Could not attach tape output.", true);
			return;
		}
		tape_patch_dirty = true;
		char patch_path[4096];
		char message[sizeof(patch_path) + 64];
		if (disk_patch_save_path(directory, tape_base_path, patch_path, sizeof(patch_path))) {
			snprintf(message, sizeof(message), "Tape changes: %s", patch_path);
			tape_output_message(message, false);
		}
		return;
	}
	const char *name = content_path;
	if (name) {
		const char *slash = strrchr(name, '/');
		const char *backslash = strrchr(name, '\\');
		if (slash || backslash) {
			const char *last = !slash ? backslash : !backslash ? slash :
				(slash > backslash ? slash : backslash);
			name = last + 1;
		}
	}
	if (!name || !*name)
		name = "no-content";
	int path_length = directory && *directory ?
		snprintf(tape_output_path, sizeof(tape_output_path), "%s/%s.save.cas",
			 directory, name) : -1;
	if (path_length < 0 || (size_t)path_length >= sizeof(tape_output_path)) {
		tape_output_path[0] = '\0';
		tape_output_message("Tape output unavailable: no usable save directory or filename.", true);
		return;
	}
	char message[sizeof(tape_output_path) + 64];
	if (!tape_output_attach()) {
		snprintf(message, sizeof(message), "Could not open tape output: %s", tape_output_path);
		tape_output_path[0] = '\0';
		tape_output_message(message, true);
		return;
	}
	snprintf(message, sizeof(message), "Tape output: %s", tape_output_path);
	tape_output_message(message, false);
}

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

static bool firmware_exists(const char *directory, const char *filename) {
	char subdirectory[4096];
	int length = snprintf(subdirectory, sizeof(subdirectory), "%s/xroar", directory);
	return (length >= 0 && (size_t)length < sizeof(subdirectory) &&
		libretro_file_exists(subdirectory, filename)) ||
		libretro_file_exists(directory, filename);
}

static const char *dos_candidate_machine(const char *dos_option,
					 const char *system_directory) {
	if (!dos_option || !system_directory || !*system_directory)
		return NULL;
	if (strcmp(dos_option, "DragonDOS") == 0 ||
	    strcmp(dos_option, "DeltaDOS") == 0) {
		if ((firmware_exists(system_directory, "d64_1.rom") ||
		     firmware_exists(system_directory, "d64_2.rom") ||
		     firmware_exists(system_directory, "d64rom1") ||
		     firmware_exists(system_directory, "d64rom2")))
			return "dragon64";
		if (firmware_exists(system_directory, "d32.rom"))
			return "dragon32";
	}
	if (strcmp(dos_option, "RS-DOS") == 0 ||
	    strcmp(dos_option, "Becker RS-DOS") == 0) {
		if (firmware_exists(system_directory, "bas13.rom") &&
		    firmware_exists(system_directory, "extbas11.rom"))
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
	perf_timer_available = environ_cb &&
		environ_cb(RETRO_ENVIRONMENT_GET_PERF_INTERFACE, &perf_cb) &&
		perf_cb.get_time_usec;
	libretro_video_init();
	libretro_input_init();
	libretro_disk_init();
}

void retro_deinit(void) {
	if (initialized) {
		libretro_input_release_all();
		libretro_cancel_disk_auto_run();
		libretro_input_set_active(false);
		libretro_disk_save_patches();
		if (tape_patch_dirty && xroar.tape_interface)
			tape_close_writing(xroar.tape_interface);
		bool tape_saved = tape_patch_save();
		xroar_shutdown();
		if (tape_mount_path[0] && tape_saved)
			unlink(tape_mount_path);
		initialized = false;
	}
	libretro_audio_attach(NULL);
	libretro_video_reset();
	libretro_disk_reset();
	configured_frameskip = 0;
	frameskip_configured = false;
	adaptive_frameskip = 0;
	frame_time_average_us = 0;
	frame_time_average_initialized = false;
	overload_frame_count = 0;
	headroom_frame_count = 0;
	tape_output_path[0] = '\0';
	tape_base_path[0] = '\0';
	tape_mount_path[0] = '\0';
	tape_patch_dirty = false;
	auto_run_command[0] = '\0';
	auto_run_delay_frames = 0;
}

unsigned retro_api_version(void) {
	return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info *info) {
	*info = (struct retro_system_info){
		.library_name = "LibReXRoar",
		.library_version = "v0.5.0 (1.14.0.dev)",
		.valid_extensions = "cas|wav|vdk|dsk|os9|dmk|bin|dgn|cco|hex|s19|k7|sn|ram|rom|ccc|bas|asc|vhd|ide|img|m3u|m3u8",
		.need_fullpath = true,
		.block_extract = false,
	};
}

void retro_get_system_av_info(struct retro_system_av_info *info) {
	libretro_video_get_av_info(info);
}

void retro_reset(void) {
	if (initialized) {
		libretro_input_clear_type_text();
		auto_run_delay_frames = auto_run_command[0] ? 300 : 0;
		if (tape_output_path[0] && xroar.tape_interface)
			tape_close_writing(xroar.tape_interface);
		(void)tape_patch_save();
		xroar_hard_reset();
		if (tape_output_path[0] && !tape_output_attach()) {
			tape_output_message("Could not reopen tape output after reset.", true);
			tape_output_path[0] = '\0';
		}
		else if (tape_output_path[0] && tape_mount_path[0])
			tape_patch_dirty = true;
	}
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
	const char *ram_org = libretro_options_ram_org();
	const char *ram_init = libretro_options_ram_init();
	const char *vdg_type = libretro_options_vdg_type();
	char rompath[8192];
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
	if (ram_org) {
		argv[argc++] = "-ram-org";
		argv[argc++] = (char *)ram_org;
	}
	if (ram_init) {
		argv[argc++] = "-ram-init";
		argv[argc++] = (char *)ram_init;
	}
	if (vdg_type) {
		argv[argc++] = "-vdg-type";
		argv[argc++] = (char *)vdg_type;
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
		int length = snprintf(rompath, sizeof(rompath), "%s/xroar:%s", system_dir, system_dir);
		if (length < 0 || (size_t)length >= sizeof(rompath)) {
			fprintf(stderr, "[xroar-libretro] System directory path is too long.\n");
			return false;
		}
		argv[argc++] = "-rompath";
		argv[argc++] = rompath;
	}
	if (load_path)
		argv[argc++] = (char *)load_path;
	argv[argc] = NULL;

	struct ui_interface *ui = xroar_init(argc, argv);
	if (!ui)
		return false;
	xroar_init_finish();
	initialized = true;
	configure_frameskip();
	libretro_input_set_active(true);
	libretro_video_content_loaded();
	if (!no_game && disk_base_path)
		libretro_disk_content_loaded(disk_base_path);
	libretro_audio_attach(xroar.ao_interface);
	return true;
}

bool retro_load_game(const struct retro_game_info *game) {
	libretro_cancel_disk_auto_run();
	if (initialized)
		retro_deinit();
	bool no_game = !game || !game->path;

	ui_module_list = libretro_video_ui_modules();
	ao_module_list = libretro_audio_modules();
	(void)libretro_options_update_visibility();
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
		bool disk_content = libretro_disk_prepare_content(base_disk_path);
		if (disk_content) {
			const char *mounted_path = libretro_disk_mounted_path();
			if (mounted_path)
				load_path = mounted_path;
		}
		if (xroar_filetype_by_ext(game->path) == FILETYPE_CAS) {
			if (tape_prepare_content(game->path))
				load_path = tape_mount_path;
			else
				tape_output_message("Could not apply tape patch; loading original tape without output.", true);
		} else if (disk_content &&
			   (xroar_filetype_by_ext(base_disk_path) == FILETYPE_VDK ||
			    xroar_filetype_by_ext(base_disk_path) == FILETYPE_JVC)) {
			int selection = libretro_options_disk_auto_run_program();
			if (selection >= 0)
				schedule_disk_auto_run(load_path, selection);
		}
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
			  no_game ? NULL : base_disk_path)) {
		libretro_cancel_disk_auto_run();
		if (tape_mount_path[0])
			unlink(tape_mount_path);
		tape_mount_path[0] = '\0';
		tape_base_path[0] = '\0';
		return false;
	}
	tape_output_start(no_game ? NULL : game->path);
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
		(void)libretro_options_update_visibility();
		libretro_input_read_options();
		libretro_video_apply_options();
		libretro_disk_apply_options();
		configure_frameskip();
		ui_update_state(-1, ui_tag_tape_flag_pad_auto,
				libretro_options_tape_pad_auto(), NULL);
		ui_update_state(-1, ui_tag_tape_flag_rewrite,
				libretro_options_tape_rewrite(), NULL);
	}
	if (auto_run_delay_frames > 0 && --auto_run_delay_frames == 0) {
		if (!libretro_input_type_text(auto_run_command))
			fprintf(stderr, "[xroar-libretro] Could not queue the disk auto-run command.\n");
	}
	libretro_input_run();
	unsigned frame_rate = libretro_video_frame_rate();
	libretro_video_begin_frame();
	retro_time_t frame_start_us = 0;
	bool measure_frame = configured_frameskip < 0 && perf_timer_available;
	if (measure_frame)
		frame_start_us = perf_cb.get_time_usec();
	xroar_run((int)(EVENT_TICK_RATE / frame_rate));
	if (measure_frame) {
		retro_time_t frame_end_us = perf_cb.get_time_usec();
		if (frame_end_us > frame_start_us)
			auto_frameskip_observe((uint64_t)(frame_end_us - frame_start_us),
					       frame_rate);
	}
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
