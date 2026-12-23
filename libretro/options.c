/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns frontend core-option definitions, registration, and lookup. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libretro_internal.h"

#define CORE_BASE_OPTION_COUNT 42
#define CORE_OPTION_COUNT (CORE_BASE_OPTION_COUNT + LIBRETRO_INPUT_TARGET_COUNT + \
			   LIBRETRO_ANALOG_STICK_COUNT)
#define TUNING_VALUE_COUNT 21
#define HUE_VALUE_COUNT 72
#define TAPE_PAN_VALUE_COUNT 21
#define TAPE_HYSTERESIS_VALUE_COUNT 21
#define LEGACY_OPTION_BUFFER_SIZE 4096

static retro_environment_t environ_cb;

static struct retro_core_option_v2_category core_option_categories[] = {
	{ "machine", "Machine", "Configure the emulated computer hardware." },
	{ "controls", "Controls", "Configure how RetroPad inputs control the emulated machine." },
	{ "media", "Media", "Configure tape and disk image loading behavior." },
	{ "tv_picture", "TV & Picture", "Configure XRoar's video signal and image." },
	{ "performance", "Performance", "Configure video rendering workload." },
	{ NULL, NULL, NULL },
};

static struct retro_core_option_v2_definition core_options_v2_definitions[] = {
	{
		.key = "xroar_machine",
		.desc = "Machine",
		.desc_categorized = "Machine",
		.info = "Auto selects a machine from recognized ROM metadata. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_auto_machine_selection_popups",
		.desc = "Auto machine selection pop-ups",
		.info = "Only on failure reports when the machine cannot be determined and the fallback; Always also reports successful automatic selections. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Only on failure",
	},
	{
		.key = "xroar_ram_size",
		.desc = "RAM Size",
		.info = "Auto uses the machine profile's default. Only supported sizes are applied. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_ram_org",
		.desc = "RAM Organization",
		.info = "Selects the fitted RAM chip organization; Auto uses the machine profile. Some choices only affect compatible machine configurations. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_ram_init",
		.desc = "RAM Initialization",
		.info = "Selects initial RAM contents at power-on; Auto uses the machine profile. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_vdg_type",
		.desc = "VDG / GIME Type",
		.info = "6847 and 6847T1 apply to Dragon and classic CoCo; MC-10 always uses 6847. GIME 1986 and 1987 apply to CoCo 3. Auto uses the machine profile. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_cpu",
		.desc = "CPU Type",
		.info = "Auto uses the machine profile's CPU. XRoar's 6309 emulation is unverified; CPU overrides do not apply to MC-10. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_dos_cart",
		.desc = "DOS Cartridge",
		.info = "Overrides DOS cartridge startup; BASIC disables DOS, Auto preserves XRoar's disk/tape logic, and named choices try compatible machines before Auto fallback.",
		.category_key = "machine",
		.default_value = "BASIC",
	},
	{
		.key = "xroar_bas_rom",
		.desc = "BASIC ROM",
		.info = "Selects the primary BASIC ROM alias for CoCo or MC-10 profiles. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_extbas_rom",
		.desc = "Extended BASIC ROM",
		.info = "Selects the Extended BASIC ROM alias for CoCo, Dragon, or CoCo 3 profiles. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_altbas_rom",
		.desc = "64K BASIC ROM",
		.info = "Selects the 64K BASIC ROM alias for Dragon 64 profiles. Reload content to apply.",
		.category_key = "machine",
		.default_value = "Auto",
	},
	{
		.key = "xroar_fast_tape_loading",
		.desc = "Fast Tape Loading",
		.info = "Disable if cassette software is incompatible with XRoar's fast loader. Reload content to apply.",
		.category_key = "media",
		.default_value = "On",
	},
	{
		.key = "xroar_tape_pan",
		.desc = "Tape Pan",
		.info = "Balances cassette signal between the left and right audio channels. Reload content to apply.",
		.category_key = "media",
		.default_value = "50%",
	},
	{
		.key = "xroar_tape_hysteresis",
		.desc = "Tape Read Hysteresis",
		.info = "Sets cassette read hysteresis as a percent of full scale. Reload content to apply.",
		.category_key = "media",
		.default_value = "1%",
	},
	{
		.key = "xroar_tape_pad_auto",
		.desc = "Automatic Tape Leader Padding",
		.info = "Adds a short leader workaround for cassette files with abbreviated leaders.",
		.category_key = "media",
		.default_value = "On",
	},
	{
		.key = "xroar_tape_output",
		.desc = "Tape Output",
		.info = "Save changes as a patch for CAS content, or to a separate CAS file otherwise. Reload content to apply.",
		.category_key = "media",
		.default_value = "Off",
	},
	{
		.key = "xroar_tape_rewrite",
		.desc = "Tape Rewrite",
		.info = "Enables cassette rewrite mode; applies when cassette content is loaded.",
		.category_key = "media",
		.default_value = "Off",
	},
	{
		.key = "xroar_tape_rewrite_gap_ms",
		.desc = "Tape Rewrite Gap",
		.info = "Sets the silence gap used by cassette rewrite mode. Reload content to apply.",
		.category_key = "media",
		.default_value = "500 ms",
	},
	{
		.key = "xroar_tape_rewrite_leader",
		.desc = "Tape Rewrite Leader",
		.info = "Sets the leader length used by cassette rewrite mode. Reload content to apply.",
		.category_key = "media",
		.default_value = "256 bytes",
	},
	{
		.key = "xroar_disk_write_back",
		.desc = "Disk Write Back",
		.info = "Save emulated disk writes as differences against the original content in the frontend save directory.",
		.category_key = "media",
		.default_value = "On",
	},
	{
		.key = "xroar_disk_write_protect",
		.desc = "Disk Write Protect",
		.info = "Prevent the emulated disk controller from writing to mounted disk images.",
		.category_key = "media",
		.default_value = "Off",
	},
	{
		.key = "xroar_disk_auto_os9",
		.desc = "Auto-detect OS-9 Disks",
		.info = "Detect headerless OS-9 JVC disk images when loading disk content. Reload content to apply.",
		.category_key = "media",
		.default_value = "On",
	},
	{
		.key = "xroar_disk_auto_sd",
		.desc = "Auto-detect Single-density Disks",
		.info = "Detect single-density 10-sector-per-track disk images when loading disk content. Reload content to apply.",
		.category_key = "media",
		.default_value = "On",
	},
	{
		.key = "xroar_disk_auto_run_program",
		.desc = "Auto-run disk program",
		.info = "Auto prefers a single BASIC file and falls back to a single BIN file only when no BASIC files exist. Multiple files or an unavailable numbered choice show DIR. Reload content to apply.",
		.category_key = "media",
		.default_value = "Auto (BASIC, then BIN)",
	},
	{
		.key = "xroar_audio_channels",
		.desc = "Audio Channel",
		.info = "Stereo preserves left/right output; Mono downmixes to identical left/right channels. Reload content to apply.",
		.category_key = "media",
		.default_value = "Stereo",
	},
	{
		.key = "xroar_audio_latency",
		.desc = "Audio Latency",
		.info = "Controls libretro output queue depth. Reload content to apply.",
		.category_key = "media",
		.default_value = "Normal",
	},
	{
		.key = "xroar_osk_opacity",
		.desc = "On-Screen Keyboard Opacity",
		.info = "Set the opacity of the on-screen keyboard.",
		.category_key = "controls",
		.default_value = "100%",
	},
	{
		.key = "xroar_suppress_break_on_escape",
		.desc = "Suppress BREAK on Escape",
		.info = "Ignore the Escape key instead of sending BREAK to the emulated computer.",
		.category_key = "controls",
		.default_value = "On",
	},
	{
		.key = "xroar_paddle_controls",
		.desc = "Paddle Controls",
		.info = "Use incremental D-pad and analog-stick paddle controls for both joysticks.",
		.category_key = "controls",
		.default_value = "Off",
	},
	{
		.key = "xroar_paddle_speed",
		.desc = "Paddle Speed",
		.info = "Sets the maximum paddle nudge speed.",
		.category_key = "controls",
		.default_value = "Normal",
	},
	{
		.key = "xroar_tv_input",
		.desc = "TV Input",
		.desc_categorized = "TV Input",
		.info = "Auto uses the selected machine's default. RGB is only supported by CoCo 3.",
		.category_key = "tv_picture",
		.default_value = "Auto",
	},
	{
		.key = "xroar_composite_renderer",
		.desc = "Composite Renderer",
		.desc_categorized = "Composite Renderer",
		.info = "Selects how composite video is decoded; it does not affect RGB or S-Video.",
		.category_key = "tv_picture",
		.default_value = "Default (5-bit)",
	},
	{
		.key = "xroar_composite_system",
		.desc = "Composite System",
		.info = "Selects the colour system for simulated composite video. Auto uses the machine default.",
		.category_key = "tv_picture",
		.default_value = "Auto",
	},
	{
		.key = "xroar_composite_sample_rate",
		.desc = "Composite Sample Frequency",
		.info = "Selects the video sample frequency for simulated composite video. Auto uses the machine default.",
		.category_key = "tv_picture",
		.default_value = "Auto",
	},
	{
		.key = "xroar_composite_subcarrier",
		.desc = "Composite Subcarrier Frequency",
		.info = "Selects the colour subcarrier frequency for simulated composite video. Auto uses the machine default.",
		.category_key = "tv_picture",
		.default_value = "Auto",
	},
	{
		.key = "xroar_colour_killer",
		.desc = "Colour Killer",
		.info = "Suppresses colour decoding when a composite signal has no colourburst.",
		.category_key = "tv_picture",
		.default_value = "Off",
	},
	{
		.key = "xroar_picture_area",
		.desc = "Picture Area",
		.desc_categorized = "Picture Area",
		.info = "Selects the visible picture crop. Auto uses the machine's default.",
		.category_key = "tv_picture",
		.default_value = "Auto",
	},
	{
		.key = "xroar_brightness",
		.desc = "Brightness",
		.desc_categorized = "Brightness",
		.info = "Adjusts picture brightness.",
		.category_key = "tv_picture",
		.default_value = "50",
	},
	{
		.key = "xroar_contrast",
		.desc = "Contrast",
		.desc_categorized = "Contrast",
		.info = "Adjusts picture contrast.",
		.category_key = "tv_picture",
		.default_value = "50",
	},
	{
		.key = "xroar_saturation",
		.desc = "Saturation",
		.desc_categorized = "Saturation",
		.info = "Adjusts colour saturation; most visible with composite video.",
		.category_key = "tv_picture",
		.default_value = "50",
	},
	{
		.key = "xroar_hue",
		.desc = "Hue",
		.desc_categorized = "Hue",
		.info = "Adjusts composite colour phase in 5-degree steps.",
		.category_key = "tv_picture",
		.default_value = "0",
	},
	{
		.key = "xroar_frameskip",
		.desc = "Frameskip",
		.info = "0 renders every frame; 1-5 skip that many frames between rendered frames. Auto starts at 0, increases up to 5 near the frame-time limit, and decreases after sustained headroom. Auto requires frontend timing support.",
		.category_key = "performance",
		.default_value = "0",
	},
#define INPUT_OPTION(button, label, default_action) \
	{ \
		.key = "xroar_input_" #button, \
		.desc = "RetroPad " label, \
		.desc_categorized = label, \
		.info = "Selects an emulated keyboard key, joystick action, fast-forward control, or on-screen keyboard toggle.", \
		.category_key = "controls", \
		.default_value = default_action, \
	},
	INPUT_OPTION(a, "A Action", "Joystick 1 Fire")
	INPUT_OPTION(b, "B Action", "Joystick 1 Fire 2")
	INPUT_OPTION(x, "X Action", "Keyboard: N")
	INPUT_OPTION(y, "Y Action", "Keyboard: Y")
	INPUT_OPTION(up, "D-pad Up Action", "Joystick 1 Up")
	INPUT_OPTION(down, "D-pad Down Action", "Joystick 1 Down")
	INPUT_OPTION(left, "D-pad Left Action", "Joystick 1 Left")
	INPUT_OPTION(right, "D-pad Right Action", "Joystick 1 Right")
	INPUT_OPTION(l, "L1 Action", "Keyboard: 1")
	INPUT_OPTION(l2, "L2 Action", "Keyboard: 2")
	INPUT_OPTION(l3, "L3 Action", "Disabled")
	INPUT_OPTION(r, "R1 Action", "Disabled")
	INPUT_OPTION(r2, "R2 Action", "Fast Forward (hold)")
	INPUT_OPTION(r3, "R3 Action", "Disabled")
	{
		.key = "xroar_left_stick",
		.desc = "Left Stick",
		.info = "Routes the left stick to an emulated joystick or keyboard arrow keys.",
		.category_key = "controls",
		.default_value = "Joystick 1 (analog)",
	},
	{
		.key = "xroar_right_stick",
		.desc = "Right Stick",
		.info = "Routes the right stick to an emulated joystick or keyboard arrow keys.",
		.category_key = "controls",
		.default_value = "Disabled",
	},
	INPUT_OPTION(select, "Select Action", "Toggle on-screen keyboard")
	INPUT_OPTION(start, "Start Action", "Keyboard: Enter")
#undef INPUT_OPTION
	{ 0 },
};

static struct retro_core_options_v2 core_options_v2 = {
	.categories = core_option_categories,
	.definitions = core_options_v2_definitions,
};
static struct retro_core_option_definition core_options_v1[CORE_OPTION_COUNT + 1];
static struct retro_variable core_options_legacy[CORE_OPTION_COUNT + 1];
static char core_option_legacy_values[CORE_OPTION_COUNT][LEGACY_OPTION_BUFFER_SIZE];
static bool core_options_initialized;
static bool core_options_legacy_valid = true;

static const struct retro_core_option_value machine_option_values[] = {
	{ "Auto", NULL },
	{ "Dragon 32", NULL },
	{ "Dragon 64", NULL },
	{ "CoCo (PAL)", NULL },
	{ "CoCo (NTSC)", NULL },
	{ "CoCo 2B (PAL)", NULL },
	{ "CoCo 2B (NTSC)", NULL },
	{ "CoCo 3 (NTSC)", NULL },
	{ "CoCo 3 (PAL)", NULL },
	{ "MC-10", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value machine_popup_option_values[] = {
	{ "Only on failure", NULL },
	{ "Off", NULL },
	{ "Always", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value ram_size_option_values[] = {
	{ "Auto", NULL },
	{ "2 KB (MC-10)", NULL },
	{ "4 KB", NULL },
	{ "8 KB", NULL },
	{ "16 KB", NULL },
	{ "20 KB (MC-10)", NULL },
	{ "32 KB", NULL },
	{ "64 KB", NULL },
	{ "128 KB (CoCo 3)", NULL },
	{ "512 KB (CoCo 3 / Dragon / CoCo)", NULL },
	{ "1 MB (CoCo 3)", NULL },
	{ "2 MB (CoCo 3 / Dragon / CoCo)", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value ram_org_option_values[] = {
	{ "Auto", NULL },
	{ "4K x 1", NULL },
	{ "16K x 1", NULL },
	{ "16K x 4", NULL },
	{ "32K x 1", NULL },
	{ "64K x 1", NULL },
	{ "256K x 1", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value ram_init_option_values[] = {
	{ "Auto", NULL },
	{ "Pattern", NULL },
	{ "Clear (all bits 0)", NULL },
	{ "Set (all bits 1)", NULL },
	{ "Random", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value vdg_type_option_values[] = {
	{ "Auto", NULL },
	{ "MC6847 (Dragon / CoCo / MC-10)", NULL },
	{ "MC6847T1 (Dragon / CoCo)", NULL },
	{ "GIME 1986 (CoCo 3)", NULL },
	{ "GIME 1987 (CoCo 3)", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value cpu_option_values[] = {
	{ "Auto", NULL },
	{ "6809", NULL },
	{ "6309", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value dos_cart_option_values[] = {
	{ "BASIC", NULL },
	{ "Auto", NULL },
	{ "DragonDOS", NULL },
	{ "RS-DOS", NULL },
	{ "DeltaDOS", NULL },
	{ "Becker RS-DOS", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value bas_rom_option_values[] = {
	{ "Auto", NULL },
	{ "bas10", NULL },
	{ "bas11", NULL },
	{ "bas12", NULL },
	{ "bas13", NULL },
	{ "mc10", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value extbas_rom_option_values[] = {
	{ "Auto", NULL },
	{ "extbas10", NULL },
	{ "extbas11", NULL },
	{ "d32", NULL },
	{ "d64_1", NULL },
	{ "d64_2", NULL },
	{ "coco3", NULL },
	{ "coco3p", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value altbas_rom_option_values[] = {
	{ "Auto", NULL },
	{ "d64_1", NULL },
	{ "d64_2", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value tape_loading_option_values[] = {
	{ "On", NULL },
	{ "Off", NULL },
	{ NULL, NULL },
};
static struct retro_core_option_value tape_pan_option_values[TAPE_PAN_VALUE_COUNT + 1];
static struct retro_core_option_value tape_hysteresis_option_values[TAPE_HYSTERESIS_VALUE_COUNT + 1];
static char tape_pan_option_strings[TAPE_PAN_VALUE_COUNT][5];
static char tape_hysteresis_option_strings[TAPE_HYSTERESIS_VALUE_COUNT][5];
static const struct retro_core_option_value tape_pad_auto_option_values[] = {
	{ "On", NULL },
	{ "Off", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value tape_rewrite_option_values[] = {
	{ "On", NULL },
	{ "Off", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value tape_output_option_values[] = {
	{ "Off", NULL }, { "On", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value tape_rewrite_gap_option_values[] = {
	{ "100 ms", NULL },
	{ "250 ms", NULL },
	{ "500 ms", NULL },
	{ "750 ms", NULL },
	{ "1000 ms", NULL },
	{ "1500 ms", NULL },
	{ "2000 ms", NULL },
	{ "3000 ms", NULL },
	{ "5000 ms", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value tape_rewrite_leader_option_values[] = {
	{ "64 bytes", NULL },
	{ "128 bytes", NULL },
	{ "256 bytes", NULL },
	{ "512 bytes", NULL },
	{ "1024 bytes", NULL },
	{ "2048 bytes", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value disk_write_back_option_values[] = {
	{ "On", NULL },
	{ "Off", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value disk_write_protect_option_values[] = {
	{ "On", NULL },
	{ "Off", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value disk_auto_os9_option_values[] = {
	{ "On", NULL },
	{ "Off", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value disk_auto_sd_option_values[] = {
	{ "On", NULL },
	{ "Off", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value disk_auto_run_program_option_values[] = {
	{ "Off", NULL },
	{ "Auto (BASIC, then BIN)", NULL },
	{ "Auto BASIC (only if one)", NULL },
	{ "BASIC File 1", NULL },
	{ "BASIC File 2", NULL },
	{ "BASIC File 3", NULL },
	{ "BASIC File 4", NULL },
	{ "BASIC File 5", NULL },
	{ "BASIC File 6", NULL },
	{ "BASIC File 7", NULL },
	{ "BASIC File 8", NULL },
	{ "BASIC File 9", NULL },
	{ "Auto BIN (only if one)", NULL },
	{ "BIN File 1", NULL },
	{ "BIN File 2", NULL },
	{ "BIN File 3", NULL },
	{ "BIN File 4", NULL },
	{ "BIN File 5", NULL },
	{ "BIN File 6", NULL },
	{ "BIN File 7", NULL },
	{ "BIN File 8", NULL },
	{ "BIN File 9", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value audio_channels_option_values[] = {
	{ "Stereo", NULL },
	{ "Mono", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value audio_latency_option_values[] = {
	{ "Low", NULL },
	{ "Normal", NULL },
	{ "High", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value suppress_break_on_escape_option_values[] = {
	{ "On", NULL }, { "Off", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value frameskip_option_values[] = {
	{ "0", NULL }, { "1", NULL }, { "2", NULL },
	{ "3", NULL }, { "4", NULL }, { "5", NULL }, { "Auto", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value osk_opacity_option_values[] = {
	{ "20%", NULL }, { "40%", NULL }, { "60%", NULL },
	{ "80%", NULL }, { "100%", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value paddle_controls_option_values[] = {
	{ "Off", NULL }, { "On", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value paddle_speed_option_values[] = {
	{ "Slow", NULL }, { "Normal", NULL }, { "Fast", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value analog_stick_option_values[] = {
	{ "Joystick 1 (analog)", NULL },
	{ "Joystick 2 (analog)", NULL },
	{ "Keyboard: Arrow Keys", NULL },
	{ "Disabled", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value tv_input_option_values[] = {
	{ "Auto", NULL },
	{ "S-Video / no cross-colour", NULL },
	{ "Composite (blue-red)", NULL },
	{ "Composite (red-blue)", NULL },
	{ "RGB (CoCo 3 only)", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value composite_renderer_option_values[] = {
	{ "Default (5-bit)", NULL },
	{ "None", NULL },
	{ "Simple", NULL },
	{ "Partial NTSC", NULL },
	{ "Simulated", NULL },
	{ NULL, NULL },
};
static const struct retro_core_option_value composite_system_option_values[] = {
	{ "Auto", NULL }, { "PAL-I", NULL }, { "PAL-M", NULL }, { "NTSC", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value composite_sample_option_values[] = {
	{ "Auto", NULL }, { "14.31818 MHz", NULL }, { "14.218 MHz", NULL },
	{ "14.23753 MHz", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value composite_subcarrier_option_values[] = {
	{ "Auto", NULL }, { "4.43361875 MHz", NULL }, { "3.579545 MHz", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value picture_area_option_values[] = {
	{ "Auto", NULL },
	{ "Zoomed (512x384)", NULL },
	{ "Title (640x480)", NULL },
	{ "Action (720x540)", NULL },
	{ "Underscan (736x552)", NULL },
	{ NULL, NULL },
};
static struct retro_core_option_value tuning_option_values[TUNING_VALUE_COUNT + 1];
static struct retro_core_option_value hue_option_values[HUE_VALUE_COUNT + 1];
static char tuning_option_strings[TUNING_VALUE_COUNT][4];
static char hue_option_strings[HUE_VALUE_COUNT][6];
static const char * const input_option_keys[] = {
	"xroar_input_b",
	"xroar_input_y",
	"xroar_input_select",
	"xroar_input_start",
	"xroar_input_up",
	"xroar_input_down",
	"xroar_input_left",
	"xroar_input_right",
	"xroar_input_a",
	"xroar_input_x",
	"xroar_input_l",
	"xroar_input_r",
	"xroar_input_l2",
	"xroar_input_r2",
	"xroar_input_l3",
	"xroar_input_r3",
};
static const char * const input_stick_option_keys[] = {
	"xroar_left_stick",
	"xroar_right_stick",
};

static bool append_legacy_option_value(char *buffer, size_t capacity, size_t *used,
				       const char *value) {
	int written = snprintf(buffer + *used, capacity - *used, "%s%s",
			       *used ? "|" : "", value ? value : "");
	if (written < 0 || (size_t)written >= capacity - *used)
		return false;
	*used += (size_t)written;
	return true;
}

static bool build_legacy_option(unsigned index) {
	const struct retro_core_option_v2_definition *definition =
		&core_options_v2_definitions[index];
	char *buffer = core_option_legacy_values[index];
	int written = snprintf(buffer, LEGACY_OPTION_BUFFER_SIZE, "%s; ", definition->desc);
	if (written < 0 || (size_t)written >= LEGACY_OPTION_BUFFER_SIZE)
		return false;
	size_t used = (size_t)written;
	if (!append_legacy_option_value(buffer, LEGACY_OPTION_BUFFER_SIZE, &used,
					definition->default_value))
		return false;
	for (unsigned i = 0; i < RETRO_NUM_CORE_OPTION_VALUES_MAX; ++i) {
		const char *value = definition->values[i].value;
		if (!value)
			break;
		if (strcmp(value, definition->default_value) != 0 &&
		    !append_legacy_option_value(buffer, LEGACY_OPTION_BUFFER_SIZE, &used, value))
			return false;
	}
	core_options_legacy[index] = (struct retro_variable){
		.key = (char *)definition->key,
		.value = buffer,
	};
	return true;
}

static void copy_option_values(struct retro_core_option_value *destination,
			       const struct retro_core_option_value *source) {
	for (unsigned i = 0; i < RETRO_NUM_CORE_OPTION_VALUES_MAX && source[i].value; ++i)
		destination[i] = source[i];
}

static void initialize_core_options(void) {
	if (core_options_initialized)
		return;

	for (unsigned i = 0; i < TAPE_PAN_VALUE_COUNT; ++i) {
		snprintf(tape_pan_option_strings[i],
			 sizeof(tape_pan_option_strings[i]),
			 "%u%%", i * 5);
		tape_pan_option_values[i] = (struct retro_core_option_value){
			.value = tape_pan_option_strings[i],
		};
	}
	for (unsigned i = 0; i < TAPE_HYSTERESIS_VALUE_COUNT; ++i) {
		snprintf(tape_hysteresis_option_strings[i],
			 sizeof(tape_hysteresis_option_strings[i]),
			 "%u%%", i);
		tape_hysteresis_option_values[i] = (struct retro_core_option_value){
			.value = tape_hysteresis_option_strings[i],
		};
	}
	for (unsigned i = 0; i < TUNING_VALUE_COUNT; ++i) {
		snprintf(tuning_option_strings[i], sizeof(tuning_option_strings[i]), "%u", i * 5);
		tuning_option_values[i] = (struct retro_core_option_value){
			.value = tuning_option_strings[i],
		};
	}
	for (unsigned i = 0; i < HUE_VALUE_COUNT; ++i) {
		int value = -175 + (int)i * 5;
		snprintf(hue_option_strings[i], sizeof(hue_option_strings[i]), "%d", value);
		hue_option_values[i] = (struct retro_core_option_value){
			.value = hue_option_strings[i],
		};
	}

	const struct retro_core_option_value *option_values[CORE_OPTION_COUNT] = {
		machine_option_values,
		machine_popup_option_values,
		ram_size_option_values,
		ram_org_option_values,
		ram_init_option_values,
		vdg_type_option_values,
		cpu_option_values,
		dos_cart_option_values,
		bas_rom_option_values,
		extbas_rom_option_values,
		altbas_rom_option_values,
		tape_loading_option_values,
		tape_pan_option_values,
		tape_hysteresis_option_values,
		tape_pad_auto_option_values,
		tape_output_option_values,
		tape_rewrite_option_values,
		tape_rewrite_gap_option_values,
		tape_rewrite_leader_option_values,
		disk_write_back_option_values,
		disk_write_protect_option_values,
		disk_auto_os9_option_values,
		disk_auto_sd_option_values,
		disk_auto_run_program_option_values,
		audio_channels_option_values,
		audio_latency_option_values,
		osk_opacity_option_values,
		suppress_break_on_escape_option_values,
		paddle_controls_option_values,
		paddle_speed_option_values,
		tv_input_option_values,
		composite_renderer_option_values,
		composite_system_option_values,
		composite_sample_option_values,
		composite_subcarrier_option_values,
		paddle_controls_option_values,
		picture_area_option_values,
		tuning_option_values,
		tuning_option_values,
		tuning_option_values,
		hue_option_values,
		frameskip_option_values,
	};
	const struct retro_core_option_value *input_action_values =
		libretro_input_action_values();
	for (unsigned i = 0; i < CORE_OPTION_COUNT; ++i) {
		struct retro_core_option_v2_definition *v2 = &core_options_v2_definitions[i];
		const struct retro_core_option_value *values;
		if (i < CORE_BASE_OPTION_COUNT)
			values = option_values[i];
		else if (i < CORE_BASE_OPTION_COUNT + LIBRETRO_INPUT_TARGET_COUNT - 2)
			values = input_action_values;
		else if (i < CORE_BASE_OPTION_COUNT + LIBRETRO_INPUT_TARGET_COUNT - 2 +
				 LIBRETRO_ANALOG_STICK_COUNT)
			values = analog_stick_option_values;
		else if (i < CORE_BASE_OPTION_COUNT + LIBRETRO_INPUT_TARGET_COUNT +
				 LIBRETRO_ANALOG_STICK_COUNT)
			values = input_action_values;
		copy_option_values(v2->values, values);
		core_options_v1[i] = (struct retro_core_option_definition){
			.key = v2->key,
			.desc = v2->desc,
			.info = v2->info,
			.default_value = v2->default_value,
		};
		copy_option_values(core_options_v1[i].values, values);
		if (!build_legacy_option(i))
			core_options_legacy_valid = false;
	}
	core_options_initialized = true;
}

static void register_core_options(void) {
	initialize_core_options();
	if (!environ_cb)
		return;
	if (environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &core_options_v2))
		return;
	if (environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS, core_options_v1))
		return;
	if (!core_options_legacy_valid) {
		fprintf(stderr, "[xroar-libretro] Unable to construct legacy core options.\n");
		return;
	}
	(void)environ_cb(RETRO_ENVIRONMENT_SET_VARIABLES, core_options_legacy);
}

struct option_visibility {
	const char *key;
	bool visible;
};

static struct option_visibility dependent_options[] = {
	{ "xroar_composite_system", true },
	{ "xroar_composite_sample_rate", true },
	{ "xroar_composite_subcarrier", true },
	{ "xroar_paddle_speed", true },
	{ "xroar_tape_rewrite_gap_ms", true },
	{ "xroar_tape_rewrite_leader", true },
};

bool libretro_options_update_visibility(void) {
	if (!environ_cb)
		return false;
	const char *renderer = libretro_options_get("xroar_composite_renderer");
	bool simulated = renderer && strcmp(renderer, "Simulated") == 0;
	const char *paddle = libretro_options_get("xroar_paddle_controls");
	bool paddle_enabled = paddle && strcmp(paddle, "On") == 0;
	const char *rewrite = libretro_options_get("xroar_tape_rewrite");
	bool rewrite_enabled = rewrite && strcmp(rewrite, "On") == 0;
	bool desired[] = { simulated, simulated, simulated, paddle_enabled,
			   rewrite_enabled, rewrite_enabled };
	bool changed = false;
	for (unsigned i = 0; i < sizeof(dependent_options) / sizeof(dependent_options[0]); ++i) {
		if (dependent_options[i].visible == desired[i])
			continue;
		struct retro_core_option_display display = {
			.key = dependent_options[i].key, .visible = desired[i],
		};
		if (environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display)) {
			dependent_options[i].visible = desired[i];
			changed = true;
		}
	}
	return changed;
}

void libretro_options_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	for (unsigned i = 0; i < sizeof(dependent_options) / sizeof(dependent_options[0]); ++i)
		dependent_options[i].visible = true;
	register_core_options();
	if (environ_cb) {
		struct retro_core_options_update_display_callback callback = {
			.callback = libretro_options_update_visibility,
		};
		(void)environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK, &callback);
	}
}

const char *libretro_options_get(const char *key) {
	struct retro_variable option = { .key = key };
	if (!environ_cb ||
	    !environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &option) ||
	    !option.value)
		return NULL;
	return option.value;
}

const char *libretro_options_system_directory(void) {
	const char *system_directory = NULL;
	if (environ_cb)
		(void)environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_directory);
	return system_directory;
}

const char *libretro_options_save_directory(void) {
	const char *save_directory = NULL;
	if (environ_cb)
		(void)environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &save_directory);
	return save_directory;
}

bool libretro_options_updated(void) {
	bool updated = false;
	return environ_cb &&
		environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated;
}

const char *libretro_options_input_action(unsigned target) {
	if (target >= sizeof(input_option_keys) / sizeof(input_option_keys[0]))
		return NULL;
	return libretro_options_get(input_option_keys[target]);
}

const char *libretro_options_input_stick(unsigned stick) {
	if (stick >= LIBRETRO_ANALOG_STICK_COUNT)
		return NULL;
	return libretro_options_get(input_stick_option_keys[stick]);
}

const char *libretro_options_selected_machine(void) {
	const char *value = libretro_options_get("xroar_machine");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;
	if (strcmp(value, "Dragon 32") == 0)
		return "dragon32";
	if (strcmp(value, "Dragon 64") == 0)
		return "dragon64";
	if (strcmp(value, "CoCo (PAL)") == 0)
		return "coco";
	if (strcmp(value, "CoCo (NTSC)") == 0)
		return "cocous";
	if (strcmp(value, "CoCo 2B (PAL)") == 0)
		return "coco2b";
	if (strcmp(value, "CoCo 2B (NTSC)") == 0)
		return "coco2bus";
	if (strcmp(value, "CoCo 3 (NTSC)") == 0)
		return "coco3";
	if (strcmp(value, "CoCo 3 (PAL)") == 0)
		return "coco3p";
	if (strcmp(value, "MC-10") == 0)
		return "mc10";

	fprintf(stderr, "[xroar-libretro] Unknown machine option '%s'; using Auto.\n", value);
	return NULL;
}

bool libretro_options_machine_supports_ram(const char *machine, unsigned ram_kb) {
	if (!machine)
		return false;
	if (strcmp(machine, "mc10") == 0)
		return ram_kb == 2 || ram_kb == 4 || ram_kb == 20;
	if (strcmp(machine, "coco3") == 0 || strcmp(machine, "coco3p") == 0)
		return ram_kb == 128 || ram_kb == 512 ||
		       ram_kb == 1024 || ram_kb == 2048;
	if (strcmp(machine, "dragon64") == 0)
		return ram_kb == 16 || ram_kb == 32 || ram_kb == 64 ||
		       ram_kb == 512 || ram_kb == 2048;
	if (strcmp(machine, "dragon32") == 0)
		return ram_kb == 4 || ram_kb == 8 || ram_kb == 16 ||
		       ram_kb == 32 || ram_kb == 64 ||
		       ram_kb == 512 || ram_kb == 2048;
	if (strcmp(machine, "coco") == 0 || strcmp(machine, "cocous") == 0 ||
	    strcmp(machine, "coco2b") == 0 || strcmp(machine, "coco2bus") == 0)
		return ram_kb == 4 || ram_kb == 8 || ram_kb == 16 ||
		       ram_kb == 32 || ram_kb == 64 ||
		       ram_kb == 512 || ram_kb == 2048;
	return false;
}

const char *libretro_options_ram_size(const char *machine) {
	const char *value = libretro_options_get("xroar_ram_size");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;

	static const struct {
		const char *option;
		unsigned ram_kb;
		const char *argument;
	} ram_sizes[] = {
		{ "2 KB (MC-10)", 2, "2" },
		{ "4 KB", 4, "4" },
		{ "8 KB", 8, "8" },
		{ "16 KB", 16, "16" },
		{ "20 KB (MC-10)", 20, "20" },
		{ "32 KB", 32, "32" },
		{ "64 KB", 64, "64" },
		{ "128 KB (CoCo 3)", 128, "128" },
		{ "512 KB (CoCo 3 / Dragon / CoCo)", 512, "512" },
		{ "1 MB (CoCo 3)", 1024, "1024" },
		{ "2 MB (CoCo 3 / Dragon / CoCo)", 2048, "2048" },
	};
	for (unsigned i = 0; i < sizeof(ram_sizes) / sizeof(ram_sizes[0]); ++i) {
		if (strcmp(value, ram_sizes[i].option) != 0)
			continue;
		if (libretro_options_machine_supports_ram(machine, ram_sizes[i].ram_kb))
			return ram_sizes[i].argument;
		fprintf(stderr,
			"[xroar-libretro] RAM size '%s' is not supported by machine '%s'; using the profile default.\n",
			value, machine ? machine : "Auto");
		return NULL;
	}

	fprintf(stderr, "[xroar-libretro] Unknown RAM size option '%s'; using Auto.\n", value);
	return NULL;
}

const char *libretro_options_ram_org(void) {
	const char *value = libretro_options_get("xroar_ram_org");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;
	static const struct {
		const char *option;
		const char *argument;
	} organizations[] = {
		{ "4K x 1", "4kx1" },
		{ "16K x 1", "16kx1" },
		{ "16K x 4", "16kx4" },
		{ "32K x 1", "32kx1" },
		{ "64K x 1", "64kx1" },
		{ "256K x 1", "256kx1" },
	};
	for (unsigned i = 0; i < sizeof(organizations) / sizeof(organizations[0]); ++i) {
		if (strcmp(value, organizations[i].option) == 0)
			return organizations[i].argument;
	}
	fprintf(stderr, "[xroar-libretro] Unknown RAM Organization '%s'; using Auto.\n", value);
	return NULL;
}

const char *libretro_options_ram_init(void) {
	const char *value = libretro_options_get("xroar_ram_init");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;
	static const struct {
		const char *option;
		const char *argument;
	} methods[] = {
		{ "Pattern", "pattern" },
		{ "Clear (all bits 0)", "clear" },
		{ "Set (all bits 1)", "set" },
		{ "Random", "random" },
	};
	for (unsigned i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i) {
		if (strcmp(value, methods[i].option) == 0)
			return methods[i].argument;
	}
	fprintf(stderr, "[xroar-libretro] Unknown RAM Initialization '%s'; using Auto.\n", value);
	return NULL;
}

const char *libretro_options_vdg_type(void) {
	const char *value = libretro_options_get("xroar_vdg_type");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;
	static const struct {
		const char *option;
		const char *argument;
	} types[] = {
		{ "MC6847 (Dragon / CoCo / MC-10)", "6847" },
		{ "MC6847T1 (Dragon / CoCo)", "6847t1" },
		{ "GIME 1986 (CoCo 3)", "gime1986" },
		{ "GIME 1987 (CoCo 3)", "gime1987" },
	};
	for (unsigned i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
		if (strcmp(value, types[i].option) == 0)
			return types[i].argument;
	}
	fprintf(stderr, "[xroar-libretro] Unknown VDG / GIME Type '%s'; using Auto.\n", value);
	return NULL;
}

const char *libretro_options_cpu(const char *machine) {
	const char *value = libretro_options_get("xroar_cpu");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;
	if (!machine) {
		fprintf(stderr,
			"[xroar-libretro] CPU override requires a known machine; using the profile default.\n");
		return NULL;
	}
	if (strcmp(machine, "mc10") == 0) {
		fprintf(stderr,
			"[xroar-libretro] CPU overrides do not apply to MC-10; using the profile default.\n");
		return NULL;
	}
	if (strcmp(value, "6809") == 0)
		return "6809";
	if (strcmp(value, "6309") == 0)
		return "6309";
	fprintf(stderr, "[xroar-libretro] Unknown CPU option '%s'; using Auto.\n", value);
	return NULL;
}

static bool is_coco_profile(const char *machine) {
	return machine && (strcmp(machine, "coco") == 0 ||
			   strcmp(machine, "cocous") == 0 ||
			   strcmp(machine, "coco2b") == 0 ||
			   strcmp(machine, "coco2bus") == 0);
}

static bool is_dragon_profile(const char *machine) {
	return machine && (strcmp(machine, "dragon32") == 0 ||
			   strcmp(machine, "dragon64") == 0);
}

static bool is_coco3_profile(const char *machine) {
	return machine && (strcmp(machine, "coco3") == 0 ||
			   strcmp(machine, "coco3p") == 0);
}

const char *libretro_options_bas_rom(const char *machine) {
	const char *value = libretro_options_get("xroar_bas_rom");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;

	bool cocobasic = strcmp(value, "bas10") == 0 ||
			 strcmp(value, "bas11") == 0 ||
			 strcmp(value, "bas12") == 0 ||
			 strcmp(value, "bas13") == 0;
	if (machine && is_coco_profile(machine) && cocobasic)
		return value;
	if (machine && strcmp(machine, "mc10") == 0 &&
	    strcmp(value, "mc10") == 0)
		return value;
	if (!machine)
		return value;

	fprintf(stderr,
		"[xroar-libretro] BASIC ROM '%s' is not supported by machine '%s'; using the profile default.\n",
		value, machine);
	return NULL;
}

const char *libretro_options_extbas_rom(const char *machine) {
	const char *value = libretro_options_get("xroar_extbas_rom");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;

	bool cocobasic = strcmp(value, "extbas10") == 0 ||
			 strcmp(value, "extbas11") == 0;
	bool dragonbasic = strcmp(value, "d32") == 0 ||
			   strcmp(value, "d64_1") == 0 ||
			   strcmp(value, "d64_2") == 0;
	bool coco3basic = strcmp(value, "coco3") == 0 ||
			  strcmp(value, "coco3p") == 0;
	if (machine && is_coco_profile(machine) && cocobasic)
		return value;
	if (machine && is_dragon_profile(machine) && dragonbasic)
		return value;
	if (machine && is_coco3_profile(machine) && coco3basic)
		return value;
	if (!machine)
		return value;

	fprintf(stderr,
		"[xroar-libretro] Extended BASIC ROM '%s' is not supported by machine '%s'; using the profile default.\n",
		value, machine);
	return NULL;
}

const char *libretro_options_altbas_rom(const char *machine) {
	const char *value = libretro_options_get("xroar_altbas_rom");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;
	if (machine && strcmp(machine, "dragon64") == 0 &&
	    (strcmp(value, "d64_1") == 0 || strcmp(value, "d64_2") == 0))
		return value;
	if (!machine &&
	    (strcmp(value, "d64_1") == 0 || strcmp(value, "d64_2") == 0))
		return value;

	fprintf(stderr,
		"[xroar-libretro] 64K BASIC ROM '%s' is not supported by machine '%s'; using the profile default.\n",
		value, machine ? machine : "Auto");
	return NULL;
}

const char *libretro_options_dos_cart(const char *machine) {
	const char *value = libretro_options_get("xroar_dos_cart");
	if (!value || strcmp(value, "Auto") == 0)
		return NULL;
	if (strcmp(value, "BASIC") == 0)
		return "none";
	if (strcmp(value, "DragonDOS") == 0) {
		if (machine && strcmp(machine, "dragon32") != 0 &&
		    strcmp(machine, "dragon64") != 0 &&
		    strcmp(machine, "dragonpro") != 0 &&
		    strcmp(machine, "tano") != 0) {
			fprintf(stderr,
				"[xroar-libretro] DragonDOS is not supported by machine '%s'; using Auto.\n",
				machine);
			return NULL;
		}
		return "dragondos";
	}
	if (strcmp(value, "RS-DOS") == 0) {
		if (machine && strcmp(machine, "coco") != 0 &&
		    strcmp(machine, "cocous") != 0 &&
		    strcmp(machine, "coco2b") != 0 &&
		    strcmp(machine, "coco2bus") != 0 &&
		    strcmp(machine, "coco3") != 0 &&
		    strcmp(machine, "coco3p") != 0 &&
		    strcmp(machine, "deluxecoco") != 0) {
			fprintf(stderr,
				"[xroar-libretro] RS-DOS is not supported by machine '%s'; using Auto.\n",
				machine);
			return NULL;
		}
		return "rsdos";
	}
	if (strcmp(value, "DeltaDOS") == 0)
		return "delta";
	if (strcmp(value, "Becker RS-DOS") == 0) {
		if (machine && strcmp(machine, "coco") != 0 &&
		    strcmp(machine, "cocous") != 0 &&
		    strcmp(machine, "coco2b") != 0 &&
		    strcmp(machine, "coco2bus") != 0 &&
		    strcmp(machine, "coco3") != 0 &&
		    strcmp(machine, "coco3p") != 0 &&
		    strcmp(machine, "deluxecoco") != 0) {
			fprintf(stderr,
				"[xroar-libretro] Becker RS-DOS is not supported by machine '%s'; using Auto.\n",
				machine);
			return NULL;
		}
		return "becker";
	}

	fprintf(stderr,
		"[xroar-libretro] Unknown DOS Cartridge option '%s'; using Auto.\n",
		value);
	return NULL;
}

bool libretro_options_fast_tape_loading(void) {
	const char *value = libretro_options_get("xroar_fast_tape_loading");
	if (!value || strcmp(value, "On") == 0)
		return true;
	if (strcmp(value, "Off") == 0)
		return false;
	fprintf(stderr, "[xroar-libretro] Unknown Fast Tape Loading option '%s'; using On.\n",
		value);
	return true;
}

static bool on_off_option(const char *key, bool default_value);

double libretro_options_tape_pan(void) {
	const char *value = libretro_options_get("xroar_tape_pan");
	if (!value)
		return 0.5;
	errno = 0;
	char *end = NULL;
	long parsed = strtol(value, &end, 10);
	if (errno == ERANGE || end == value ||
	    parsed < 0 || parsed > 100 ||
	    (end[0] != '%' && end[0] != '\0')) {
		fprintf(stderr,
			"[xroar-libretro] Invalid Tape Pan '%s'; using 50%%.\n",
			value);
		return 0.5;
	}
	return (double)parsed / 100.0;
}

double libretro_options_tape_hysteresis(void) {
	const char *value = libretro_options_get("xroar_tape_hysteresis");
	if (!value)
		return 1.0;
	errno = 0;
	char *end = NULL;
	long parsed = strtol(value, &end, 10);
	if (errno == ERANGE || end == value ||
	    parsed < 0 || parsed > 20 ||
	    (end[0] != '%' && end[0] != '\0')) {
		fprintf(stderr,
			"[xroar-libretro] Invalid Tape Read Hysteresis '%s'; using 1%%.\n",
			value);
		return 1.0;
	}
	return (double)parsed;
}

bool libretro_options_tape_pad_auto(void) {
	return on_off_option("xroar_tape_pad_auto", true);
}

bool libretro_options_tape_rewrite(void) {
	return on_off_option("xroar_tape_rewrite", false);
}

unsigned libretro_options_tape_rewrite_gap_ms(void) {
	const char *value = libretro_options_get("xroar_tape_rewrite_gap_ms");
	if (!value)
		return 500;
	errno = 0;
	char *end = NULL;
	long parsed = strtol(value, &end, 10);
	if (errno == ERANGE || end == value || parsed < 1 || parsed > 5000) {
		fprintf(stderr,
			"[xroar-libretro] Invalid Tape Rewrite Gap '%s'; using 500 ms.\n",
			value);
		return 500;
	}
	return (unsigned)parsed;
}

unsigned libretro_options_tape_rewrite_leader(void) {
	const char *value = libretro_options_get("xroar_tape_rewrite_leader");
	if (!value)
		return 256;
	errno = 0;
	char *end = NULL;
	long parsed = strtol(value, &end, 10);
	if (errno == ERANGE || end == value || parsed < 1 || parsed > 2048) {
		fprintf(stderr,
			"[xroar-libretro] Invalid Tape Rewrite Leader '%s'; using 256 bytes.\n",
			value);
		return 256;
	}
	return (unsigned)parsed;
}

static bool on_off_option(const char *key, bool default_value) {
	const char *value = libretro_options_get(key);
	if (!value)
		return default_value;
	if (strcmp(value, "On") == 0)
		return true;
	if (strcmp(value, "Off") == 0)
		return false;
	fprintf(stderr, "[xroar-libretro] Unknown %s option '%s'; using %s.\n",
		key, value, default_value ? "On" : "Off");
	return default_value;
}

bool libretro_options_disk_write_back(void) {
	return on_off_option("xroar_disk_write_back", true);
}

bool libretro_options_disk_write_protect(void) {
	return on_off_option("xroar_disk_write_protect", false);
}

bool libretro_options_disk_auto_os9(void) {
	return on_off_option("xroar_disk_auto_os9", true);
}

bool libretro_options_disk_auto_sd(void) {
	return on_off_option("xroar_disk_auto_sd", true);
}

int libretro_options_disk_auto_run_program(void) {
	const char *value = libretro_options_get("xroar_disk_auto_run_program");
	if (!value || strcmp(value, "Off") == 0)
		return -1;
	if (strcmp(value, "Auto (BASIC, then BIN)") == 0)
		return LIBRETRO_DISK_AUTO_RUN_PREFER_BASIC;
	if (strcmp(value, "Auto BASIC (only if one)") == 0)
		return 0;
	if (strncmp(value, "BASIC File ", 11) == 0 &&
	    value[11] >= '1' && value[11] <= '9' && value[12] == '\0')
		return value[11] - '0';
	if (strcmp(value, "Auto BIN (only if one)") == 0)
		return 10;
	if (strncmp(value, "BIN File ", 9) == 0 &&
	    value[9] >= '1' && value[9] <= '9' && value[10] == '\0')
		return 10 + value[9] - '0';
	return -1;
}

unsigned libretro_options_audio_channels(void) {
	const char *value = libretro_options_get("xroar_audio_channels");
	if (!value || strcmp(value, "Stereo") == 0)
		return 2;
	if (strcmp(value, "Mono") == 0)
		return 1;
	fprintf(stderr,
		"[xroar-libretro] Unknown Audio Channel option '%s'; using Stereo.\n",
		value);
	return 2;
}

unsigned libretro_options_audio_latency_frames(void) {
	const char *value = libretro_options_get("xroar_audio_latency");
	if (!value || strcmp(value, "Normal") == 0)
		return 16384;
	if (strcmp(value, "Low") == 0)
		return 4096;
	if (strcmp(value, "High") == 0)
		return 32768;
	fprintf(stderr,
		"[xroar-libretro] Unknown Audio Latency option '%s'; using Normal.\n",
		value);
	return 16384;
}

bool libretro_options_suppress_break_on_escape(void) {
	const char *value = libretro_options_get("xroar_suppress_break_on_escape");
	if (!value || strcmp(value, "On") == 0)
		return true;
	if (strcmp(value, "Off") == 0)
		return false;
	fprintf(stderr,
		"[xroar-libretro] Unknown Suppress BREAK on Escape option '%s'; using On.\n",
		value);
	return true;
}

int libretro_options_frameskip(void) {
	const char *value = libretro_options_get("xroar_frameskip");
	if (!value)
		return 0;
	if (strcmp(value, "Auto") == 0)
		return -1;
	char *end = NULL;
	errno = 0;
	unsigned long parsed = strtoul(value, &end, 10);
	if (errno || end == value || *end != '\0' || parsed > 5) {
		fprintf(stderr,
			"[xroar-libretro] Invalid Frameskip option '%s'; using 0.\n",
			value);
		return 0;
	}
	return (int)parsed;
}

void libretro_options_read_paddle(bool *enabled, int32_t *speed) {
	const char *controls = libretro_options_get("xroar_paddle_controls");
	*enabled = controls && strcmp(controls, "On") == 0;
	*speed = 1024;
	const char *speed_option = libretro_options_get("xroar_paddle_speed");
	if (speed_option && strcmp(speed_option, "Slow") == 0)
		*speed = 512;
	else if (speed_option && strcmp(speed_option, "Fast") == 0)
		*speed = 2048;
}
