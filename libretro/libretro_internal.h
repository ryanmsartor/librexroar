/* SPDX-License-Identifier: GPL-3.0-only */
/* Declares private interfaces shared by the adapter modules. */
#ifndef LIBRETRO_INTERNAL_H
#define LIBRETRO_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

#include <libretro.h>

#include "src/ao.h"
#include "src/joystick.h"
#include "src/module.h"
#include "src/ui.h"

#define LIBRETRO_VIDEO_MAX_WIDTH 736
#define LIBRETRO_VIDEO_MAX_HEIGHT 552
#define LIBRETRO_INPUT_TARGET_COUNT 16
#define LIBRETRO_ANALOG_STICK_COUNT 2
#define LIBRETRO_DISK_AUTO_RUN_PREFER_BASIC 20

void libretro_options_set_environment(retro_environment_t cb);
bool libretro_options_update_visibility(void);
const char *libretro_options_get(const char *key);
const char *libretro_options_selected_machine(void);
const char *libretro_options_ram_size(const char *machine);
bool libretro_options_machine_supports_ram(const char *machine, unsigned ram_kb);
const char *libretro_options_ram_org(void);
const char *libretro_options_ram_init(void);
const char *libretro_options_vdg_type(void);
const char *libretro_options_cpu(const char *machine);
const char *libretro_options_bas_rom(const char *machine);
const char *libretro_options_extbas_rom(const char *machine);
const char *libretro_options_altbas_rom(const char *machine);
const char *libretro_options_dos_cart(const char *machine);
bool libretro_options_fast_tape_loading(void);
double libretro_options_tape_pan(void);
double libretro_options_tape_hysteresis(void);
bool libretro_options_tape_pad_auto(void);
bool libretro_options_tape_rewrite(void);
unsigned libretro_options_tape_rewrite_gap_ms(void);
unsigned libretro_options_tape_rewrite_leader(void);
bool libretro_options_disk_write_back(void);
bool libretro_options_disk_write_protect(void);
bool libretro_options_disk_auto_os9(void);
bool libretro_options_disk_auto_sd(void);
int libretro_options_disk_auto_run_program(void);
void libretro_cancel_disk_auto_run(void);
unsigned libretro_options_audio_channels(void);
unsigned libretro_options_audio_latency_frames(void);
bool libretro_options_suppress_break_on_escape(void);
int libretro_options_frameskip(void);
const char *libretro_options_system_directory(void);
const char *libretro_options_save_directory(void);
bool libretro_options_updated(void);
void libretro_options_read_paddle(bool *enabled, int32_t *speed);
const char *libretro_options_input_action(unsigned target);
const char *libretro_options_input_stick(unsigned stick);

void libretro_input_set_environment(retro_environment_t cb);
void libretro_input_set_poll(retro_input_poll_t cb);
void libretro_input_set_state(retro_input_state_t cb);
void libretro_input_set_active(bool active);
void libretro_input_set_controller_port_device(unsigned port, unsigned device);
void libretro_input_init(void);
void libretro_input_read_options(void);
const struct retro_core_option_value *libretro_input_action_values(void);
void libretro_input_release_all(void);
void libretro_input_clear_type_text(void);
void libretro_input_run(void);
bool libretro_input_type_text(const char *text);
void libretro_input_draw_overlay(uint32_t *frame, unsigned width, unsigned height);
struct joystick_module * const *libretro_input_joystick_modules(void);

void libretro_video_set_environment(retro_environment_t cb);
void libretro_video_set_refresh(retro_video_refresh_t cb);
void libretro_video_init(void);
void libretro_video_reset(void);
void libretro_video_content_loaded(void);
void libretro_video_apply_options(void);
void libretro_video_present(void);
void libretro_video_begin_frame(void);
void libretro_video_get_av_info(struct retro_system_av_info *info);
unsigned libretro_video_frame_rate(void);
void libretro_video_update_system_av_info(void);
struct ui_module * const *libretro_video_ui_modules(void);

void libretro_audio_set_sample(retro_audio_sample_t cb);
void libretro_audio_set_batch(retro_audio_sample_batch_t cb);
void libretro_audio_attach(struct ao_interface *interface);
void libretro_audio_run(unsigned frame_rate);
void libretro_audio_clear(void);
struct module * const *libretro_audio_modules(void);

void libretro_disk_set_environment(retro_environment_t cb);
void libretro_disk_init(void);
void libretro_disk_reset(void);
bool libretro_disk_prepare_playlist(const char *path,
				    char *disk_path, size_t disk_path_size);
bool libretro_disk_prepare_content(const char *path);
void libretro_disk_content_loaded(const char *path);
void libretro_disk_apply_options(void);
const char *libretro_disk_mounted_path(void);
bool libretro_disk_find_program(const char *path, bool binary,
				unsigned file_index, char *name,
				size_t name_size);
unsigned libretro_disk_count_programs(const char *path, bool binary);
void libretro_disk_save_patches(void);

#endif
