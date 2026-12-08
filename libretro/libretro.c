/* Minimal libretro frontend for XRoar.
 *
 * This file is intended to be linked with XRoar's core sources, excluding
 * main_unix.c.  Libretro callbacks are adapted to XRoar's machine interfaces
 * here.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

#include <libretro.h>

#include "src/ao.h"
#include "src/crc32.h"
#include "src/events.h"
#include "src/fs.h"
#include "src/messenger.h"
#include "src/module.h"
#include "src/joystick.h"
#include "src/keyboard.h"
#include "src/machine.h"
#include "src/rom.h"
#include "src/sound.h"
#include "src/snapshot.h"
#include "src/ui.h"
#include "src/vo.h"
#include "src/vo_render.h"
#include "src/xroar.h"

static retro_video_refresh_t video_cb;
static retro_audio_sample_t audio_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static retro_environment_t environ_cb;

#define CORE_OPTION_COUNT 10
#define TUNING_VALUE_COUNT 21
#define HUE_VALUE_COUNT 72
#define LEGACY_OPTION_BUFFER_SIZE 1024

static struct retro_core_option_v2_category core_option_categories[] = {
	{ "tv_picture", "TV & Picture", "Configure XRoar's video signal and image." },
	{ NULL, NULL, NULL },
};

static struct retro_core_option_v2_definition core_options_v2_definitions[] = {
	{
		.key = "xroar_machine",
		.desc = "Machine",
		.info = "Auto selects a machine from recognized ROM metadata.",
		.default_value = "Auto",
	},
	{
		.key = "xroar_paddle_controls",
		.desc = "Paddle Controls",
		.info = "Use incremental D-pad and analog-stick paddle controls.",
		.default_value = "Off",
	},
	{
		.key = "xroar_paddle_speed",
		.desc = "Paddle Speed",
		.info = "Sets the maximum paddle nudge speed.",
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
static const struct retro_core_option_value paddle_controls_option_values[] = {
	{ "Off", NULL }, { "On", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value paddle_speed_option_values[] = {
	{ "Normal", NULL }, { "Slow", NULL }, { "Fast", NULL }, { NULL, NULL },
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

static const char *legacy_option_value(const char *value) {
	return value ? value : "";
}

static bool append_legacy_option_value(char *buffer, size_t capacity, size_t *used,
				       const char *value) {
	int written = snprintf(buffer + *used, capacity - *used, "%s%s",
			       *used ? "|" : "", legacy_option_value(value));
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
		paddle_controls_option_values,
		paddle_speed_option_values,
		tv_input_option_values,
		composite_renderer_option_values,
		picture_area_option_values,
		tuning_option_values,
		tuning_option_values,
		tuning_option_values,
		hue_option_values,
	};
	for (unsigned i = 0; i < CORE_OPTION_COUNT; ++i) {
		struct retro_core_option_v2_definition *v2 = &core_options_v2_definitions[i];
		copy_option_values(v2->values, option_values[i]);
		core_options_v1[i] = (struct retro_core_option_definition){
			.key = v2->key,
			.desc = v2->desc,
			.info = v2->info,
			.default_value = v2->default_value,
		};
		copy_option_values(core_options_v1[i].values, option_values[i]);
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
};

struct libretro_key_state {
	unsigned value;
	uint8_t type;
};
static struct libretro_key_state keyboard_key_state[512];
static bool paddle_controls_enabled;
static int32_t paddle_control_position;
static int32_t paddle_control_speed = 1024;
static bool video_options_initialized;
static bool tv_input_initialized;
static bool unsupported_rgb_warning;
static int default_tv_input;
static int applied_tv_input;
static int applied_composite_renderer;
static int applied_picture_area;
static int applied_brightness;
static int applied_contrast;
static int applied_saturation;
static int applied_hue;
static bool joypad_key_pressed[5];
static const unsigned joypad_key_button[5] = {
	RETRO_DEVICE_ID_JOYPAD_X,
	RETRO_DEVICE_ID_JOYPAD_Y,
	RETRO_DEVICE_ID_JOYPAD_L,
	RETRO_DEVICE_ID_JOYPAD_R,
	RETRO_DEVICE_ID_JOYPAD_START,
};
static const unsigned joypad_key_scancode[5] = {
	DSCAN_SPACE,
	DSCAN_ENTER,
	DSCAN_BACKSPACE,
	DSCAN_SHIFT,
	DSCAN_BREAK,
};

#define AUDIO_RATE 44100
#define AUDIO_CHANNELS 2
#define AUDIO_BLOCK_FRAMES 1024
#define AUDIO_QUEUE_FRAMES 16384
#define AUDIO_FRAME_FRAMES 882
#define VIDEO_MAX_WIDTH 736
#define VIDEO_MAX_HEIGHT 552
#define VIDEO_VIEWPORT_WIDTH 800
#define VIDEO_VIEWPORT_HEIGHT 300
#define STATE_SNAPSHOT_MAX (8u * 1024u * 1024u)
#define STATE_HEADER_SIZE 20u
#define STATE_BUFFER_SIZE (STATE_HEADER_SIZE + STATE_SNAPSHOT_MAX)

static const uint8_t state_magic[8] = { 'X', 'R', 'L', 'R', 'S', 'T', '0', '1' };

static uint32_t libretro_state_crc32(const uint8_t *data, size_t size) {
	uint32_t crc = UINT32_MAX;
	for (size_t i = 0; i < size; ++i) {
		crc ^= data[i];
		for (unsigned bit = 0; bit < 8; ++bit)
			crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1));
	}
	return ~crc;
}

struct libretro_ao {
	struct ao_interface public;
	int16_t *output_buffer;
	int16_t queue[AUDIO_QUEUE_FRAMES * AUDIO_CHANNELS];
	unsigned queue_head;
	unsigned queue_frames;
};

static uint32_t frame[VIDEO_MAX_WIDTH * VIDEO_MAX_HEIGHT];
static uint32_t render_buffer[VIDEO_VIEWPORT_WIDTH * VIDEO_VIEWPORT_HEIGHT];
static int16_t audio_frame[AUDIO_FRAME_FRAMES * AUDIO_CHANNELS];
static bool initialized;
static unsigned video_width = 640;
static unsigned video_height = 480;
static unsigned reported_geometry_width = 640;
static unsigned reported_geometry_height = 480;
static bool onscreen_keyboard_visible;
static bool onscreen_keyboard_select_was_pressed;
static bool onscreen_keyboard_a_was_pressed;
static bool onscreen_keyboard_key_held;
static bool onscreen_keyboard_suppress_joystick;
static unsigned onscreen_keyboard_row = 0;
static unsigned onscreen_keyboard_column = 0;
static unsigned onscreen_keyboard_nav_repeat;
static unsigned onscreen_keyboard_nav_previous;
static unsigned onscreen_keyboard_held_key;
static bool onscreen_keyboard_held_unicode;

struct libretro_osk_key {
	const char *label;
	unsigned value;
	bool unicode;
};

#define OSK_CHAR(c) { NULL, (unsigned char)(c), true }
#define OSK_SCAN(s, text) { text, s, false }
static const struct libretro_osk_key onscreen_keyboard_keys[5][10] = {
	{ OSK_CHAR('1'), OSK_CHAR('2'), OSK_CHAR('3'), OSK_CHAR('4'), OSK_CHAR('5'),
	  OSK_CHAR('6'), OSK_CHAR('7'), OSK_CHAR('8'), OSK_CHAR('9'), OSK_CHAR('0') },
	{ OSK_CHAR('Q'), OSK_CHAR('W'), OSK_CHAR('E'), OSK_CHAR('R'), OSK_CHAR('T'),
	  OSK_CHAR('Y'), OSK_CHAR('U'), OSK_CHAR('I'), OSK_CHAR('O'), OSK_CHAR('P') },
	{ OSK_CHAR('A'), OSK_CHAR('S'), OSK_CHAR('D'), OSK_CHAR('F'), OSK_CHAR('G'),
	  OSK_CHAR('H'), OSK_CHAR('J'), OSK_CHAR('K'), OSK_CHAR('L'), OSK_CHAR(';') },
	{ OSK_CHAR('Z'), OSK_CHAR('X'), OSK_CHAR('C'), OSK_CHAR('V'), OSK_CHAR('B'),
	  OSK_CHAR('N'), OSK_CHAR('M'), OSK_CHAR(','), OSK_CHAR('.'), OSK_CHAR('/') },
	{ OSK_SCAN(DSCAN_SPACE, "SPC"), OSK_SCAN(DSCAN_ENTER, "ENT"),
	  OSK_SCAN(DSCAN_BACKSPACE, "BKS"), OSK_SCAN(DSCAN_CLEAR, "CLR"),
	  OSK_SCAN(DSCAN_SHIFT, "SHF"), OSK_SCAN(DSCAN_BREAK, "BRK"),
	  OSK_SCAN(DSCAN_LEFT, "LT"), OSK_SCAN(DSCAN_RIGHT, "RT"),
	  OSK_SCAN(DSCAN_UP, "UP"), OSK_SCAN(DSCAN_DOWN, "DN") },
};
#undef OSK_SCAN
#undef OSK_CHAR
static unsigned controller_device[JOYSTICK_NUM_PORTS] = {
	RETRO_DEVICE_JOYPAD, RETRO_DEVICE_JOYPAD
};

struct libretro_joystick_control {
	struct joystick_control public;
	unsigned port;
	unsigned control;
	bool button;
};

static void *libretro_ao_new(void *cfg);
static void libretro_ao_free(void *sptr);
static void *libretro_ao_write_buffer(void *sptr, void *buffer);
static void *libretro_ui_new(void *cfg);
static void libretro_ui_free(void *sptr);
static void libretro_vo_free(void *sptr);
static void libretro_video_set_viewport(void *sptr, int width, int height);
static void libretro_video_draw(void *sptr);
static void libretro_video_update_geometry(void);
static int libretro_joystick_read(void *sptr);
static void libretro_read_paddle_options(void);
static void libretro_apply_video_options(void);
static void libretro_update_paddle_controls(void);
static void libretro_joystick_control_free(void *sptr);
static struct joystick_control *libretro_joystick_configure_axis(char *spec, unsigned axis);
static struct joystick_control *libretro_joystick_configure_button(char *spec, unsigned button);

static struct joystick_submodule libretro_joystick_submodule = {
	.name = "libretro",
	.configure_axis = libretro_joystick_configure_axis,
	.configure_button = libretro_joystick_configure_button,
};
static struct joystick_submodule *libretro_joystick_submodule_list[] = {
	&libretro_joystick_submodule,
	NULL,
};
static struct joystick_module libretro_joystick_module = {
	.common = { .name = "libretro", .description = "Libretro joypad input" },
	.submodule_list = libretro_joystick_submodule_list,
};
static struct joystick_module * const libretro_joystick_module_list[] = {
	&libretro_joystick_module,
	NULL,
};

#define INPUT_DESC(p, d, i, n, label) { p, d, i, n, label }
static const struct retro_input_descriptor input_descriptors[] = {
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "Joystick 1 Up / OSK Up"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "Joystick 1 Down / OSK Down"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "Joystick 1 Left / Paddle Nudge Left / OSK Left"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "Joystick 1 Right / Paddle Nudge Right / OSK Right"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "Joystick 1 Fire / OSK Type"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "Joystick 1 Fire 2 / OSK Close"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X, "Keyboard Space"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y, "Keyboard Enter"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, "Keyboard Backspace"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, "Keyboard Shift"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "Toggle on-screen keyboard"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Keyboard Break"),
	INPUT_DESC(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Joystick 1 X"),
	INPUT_DESC(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Joystick 1 Y"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "Joystick 2 Up"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "Joystick 2 Down"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "Joystick 2 Left"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "Joystick 2 Right"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "Joystick 2 Fire"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "Joystick 2 Fire 2"),
	{0},
};
#undef INPUT_DESC

enum {
	LIBRETRO_KEY_NONE,
	LIBRETRO_KEY_UNICODE,
	LIBRETRO_KEY_SCANCODE,
};

static int libretro_key_scancode(unsigned keycode) {
	switch (keycode) {
	case RETROK_BACKSPACE: return DSCAN_BACKSPACE;
	case RETROK_RETURN: case RETROK_KP_ENTER: return DSCAN_ENTER;
	case RETROK_SPACE: return DSCAN_SPACE;
	case RETROK_ESCAPE: return DSCAN_BREAK;
	case RETROK_UP: return DSCAN_UP;
	case RETROK_DOWN: return DSCAN_DOWN;
	case RETROK_LEFT: return DSCAN_LEFT;
	case RETROK_RIGHT: return DSCAN_RIGHT;
	case RETROK_LSHIFT: case RETROK_RSHIFT: return DSCAN_SHIFT;
	case RETROK_LCTRL: case RETROK_RCTRL: return DSCAN_CTRL;
	case RETROK_LALT: case RETROK_RALT: return DSCAN_ALT;
	case RETROK_F1: return DSCAN_F1;
	case RETROK_F2: return DSCAN_F2;
	default: return -1;
	}
}

static void libretro_keyboard_event(bool down, unsigned keycode,
				    uint32_t character, uint16_t key_modifiers) {
	(void)key_modifiers;
	struct keyboard_interface *keyboard = xroar.keyboard_interface;
	if (!initialized || !keyboard)
		return;
	bool trackable = keycode != RETROK_UNKNOWN &&
		keycode < sizeof(keyboard_key_state) / sizeof(keyboard_key_state[0]);
	struct libretro_key_state *state = trackable ? &keyboard_key_state[keycode] : NULL;
	if (down) {
		if (state && state->type != LIBRETRO_KEY_NONE)
			return;
		int scancode = libretro_key_scancode(keycode);
		if (scancode >= 0) {
			keyboard_press(keyboard, scancode);
			if (state)
				*state = (struct libretro_key_state){ (unsigned)scancode, LIBRETRO_KEY_SCANCODE };
		} else if (character > 0 && character < DKBD_U_TABLE_SIZE) {
			keyboard_unicode_press(keyboard, character);
			if (state)
				*state = (struct libretro_key_state){ character, LIBRETRO_KEY_UNICODE };
		}
	} else if (state && state->type != LIBRETRO_KEY_NONE) {
		if (state->type == LIBRETRO_KEY_SCANCODE)
			keyboard_release(keyboard, (int)state->value);
		else
			keyboard_unicode_release(keyboard, state->value);
		*state = (struct libretro_key_state){0};
	} else if (!state && character > 0 && character < DKBD_U_TABLE_SIZE) {
		keyboard_unicode_release(keyboard, character);
	}
}

static void libretro_keyboard_release_all(void) {
	struct keyboard_interface *keyboard = xroar.keyboard_interface;
	if (!keyboard)
		return;
	for (unsigned i = 0; i < sizeof(keyboard_key_state) / sizeof(keyboard_key_state[0]); ++i) {
		struct libretro_key_state *state = &keyboard_key_state[i];
		if (state->type == LIBRETRO_KEY_SCANCODE)
			keyboard_release(keyboard, (int)state->value);
		else if (state->type == LIBRETRO_KEY_UNICODE)
			keyboard_unicode_release(keyboard, state->value);
		*state = (struct libretro_key_state){0};
	}
	for (unsigned i = 0; i < sizeof(joypad_key_pressed) / sizeof(joypad_key_pressed[0]); ++i) {
		if (joypad_key_pressed[i])
			keyboard_release(keyboard, joypad_key_scancode[i]);
		joypad_key_pressed[i] = false;
	}
	if (onscreen_keyboard_key_held) {
		if (onscreen_keyboard_held_unicode)
			keyboard_unicode_release(keyboard, onscreen_keyboard_held_key);
		else
			keyboard_release(keyboard, (int)onscreen_keyboard_held_key);
		onscreen_keyboard_key_held = false;
	}
}

static void libretro_update_joypad_keys(void) {
	struct keyboard_interface *keyboard = xroar.keyboard_interface;
	if (!keyboard)
		return;
	onscreen_keyboard_suppress_joystick = false;
	if (onscreen_keyboard_key_held) {
		if (onscreen_keyboard_held_unicode)
			keyboard_unicode_release(keyboard, onscreen_keyboard_held_key);
		else
			keyboard_release(keyboard, (int)onscreen_keyboard_held_key);
		onscreen_keyboard_key_held = false;
	}
	bool select_pressed = input_state_cb && controller_device[0] != RETRO_DEVICE_NONE &&
		input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT) != 0;
	if (select_pressed && !onscreen_keyboard_select_was_pressed)
		onscreen_keyboard_visible = !onscreen_keyboard_visible;
	onscreen_keyboard_select_was_pressed = select_pressed;
	if (onscreen_keyboard_visible) {
		for (unsigned i = 0; i < sizeof(joypad_key_pressed) / sizeof(joypad_key_pressed[0]); ++i) {
			if (joypad_key_pressed[i])
				keyboard_release(keyboard, joypad_key_scancode[i]);
			joypad_key_pressed[i] = false;
		}
		if (input_state_cb && input_state_cb(0, RETRO_DEVICE_JOYPAD, 0,
						     RETRO_DEVICE_ID_JOYPAD_B)) {
			onscreen_keyboard_visible = false;
			onscreen_keyboard_suppress_joystick = true;
			onscreen_keyboard_nav_previous = 0;
			onscreen_keyboard_a_was_pressed = true;
			return;
		}
		unsigned nav = 0;
		if (input_state_cb && input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT)) nav |= 1u << RETRO_DEVICE_ID_JOYPAD_LEFT;
		if (input_state_cb && input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT)) nav |= 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
		if (input_state_cb && input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP)) nav |= 1u << RETRO_DEVICE_ID_JOYPAD_UP;
		if (input_state_cb && input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN)) nav |= 1u << RETRO_DEVICE_ID_JOYPAD_DOWN;
		if (nav && nav != onscreen_keyboard_nav_previous) {
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_LEFT)) onscreen_keyboard_column = (onscreen_keyboard_column + 9) % 10;
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT)) onscreen_keyboard_column = (onscreen_keyboard_column + 1) % 10;
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_UP)) onscreen_keyboard_row = (onscreen_keyboard_row + 4) % 5;
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_DOWN)) onscreen_keyboard_row = (onscreen_keyboard_row + 1) % 5;
			onscreen_keyboard_nav_repeat = 0;
		} else if (nav && ++onscreen_keyboard_nav_repeat >= 8) {
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_LEFT)) onscreen_keyboard_column = (onscreen_keyboard_column + 9) % 10;
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT)) onscreen_keyboard_column = (onscreen_keyboard_column + 1) % 10;
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_UP)) onscreen_keyboard_row = (onscreen_keyboard_row + 4) % 5;
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_DOWN)) onscreen_keyboard_row = (onscreen_keyboard_row + 1) % 5;
			onscreen_keyboard_nav_repeat = 4;
		} else if (!nav) {
			onscreen_keyboard_nav_repeat = 0;
		}
		onscreen_keyboard_nav_previous = nav;
		bool a_pressed = input_state_cb && input_state_cb(0, RETRO_DEVICE_JOYPAD, 0,
							  RETRO_DEVICE_ID_JOYPAD_A);
		if (a_pressed && !onscreen_keyboard_a_was_pressed) {
			const struct libretro_osk_key *key = &onscreen_keyboard_keys[
				onscreen_keyboard_row][onscreen_keyboard_column];
			if (key->unicode)
				keyboard_unicode_press(keyboard, key->value);
			else
				keyboard_press(keyboard, (int)key->value);
			onscreen_keyboard_held_key = key->value;
			onscreen_keyboard_held_unicode = key->unicode;
			onscreen_keyboard_key_held = true;
		}
		onscreen_keyboard_a_was_pressed = a_pressed;
		return;
	}
	onscreen_keyboard_nav_previous = 0;
	onscreen_keyboard_a_was_pressed = input_state_cb &&
		input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A);
	for (unsigned i = 0; i < sizeof(joypad_key_pressed) / sizeof(joypad_key_pressed[0]); ++i) {
		bool pressed = input_state_cb && controller_device[0] != RETRO_DEVICE_NONE &&
			input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, joypad_key_button[i]) != 0;
		if (pressed != joypad_key_pressed[i]) {
			if (pressed)
				keyboard_press(keyboard, joypad_key_scancode[i]);
			else
				keyboard_release(keyboard, joypad_key_scancode[i]);
			joypad_key_pressed[i] = pressed;
		}
	}
}

static struct ui_module libretro_ui_module = {
	.common = {
		.name = "libretro",
		.description = "Libretro video output",
		.new = libretro_ui_new,
	},
	.joystick_module_list = libretro_joystick_module_list,
};

static struct ui_module * const libretro_ui_module_list[] = {
	&libretro_ui_module,
	NULL,
};

static struct module libretro_ao_module = {
	.name = "libretro",
	.description = "Libretro audio output",
	.new = libretro_ao_new,
};

static struct module * const libretro_ao_module_list[] = {
	&libretro_ao_module,
	NULL,
};

static void *libretro_ui_new(void *cfg) {
	(void)cfg;
	struct ui_interface *ui = calloc(1, sizeof(*ui));
	if (!ui)
		return NULL;
	struct vo_interface *vo = vo_interface_new(sizeof(*vo));
	if (!vo) {
		free(ui);
		return NULL;
	}
	vo_interface_init(vo);
	struct vo_render *renderer = vo_render_new(VO_RENDER_FMT_ARGB8);
	if (!renderer) {
		vo_free(vo);
		free(ui);
		return NULL;
	}
	vo_set_renderer(vo, renderer);
	vo_render_set_buffer(renderer, render_buffer);
	renderer->buffer_pitch = renderer->viewport.w;
	vo->free = DELEGATE_AS0(void, libretro_vo_free, vo);
	vo->set_viewport = DELEGATE_AS2(void, int, int, libretro_video_set_viewport, renderer);
	vo->draw = DELEGATE_AS0(void, libretro_video_draw, renderer);
	ui->vo_interface = vo;
	ui->free = DELEGATE_AS0(void, libretro_ui_free, ui);
	return ui;
}

static void libretro_ui_free(void *sptr) {
	free(sptr);
}

static void libretro_vo_free(void *sptr) {
	struct vo_interface *vo = sptr;
	messenger_client_unregister(vo->msgr_client_id);
	vo_render_free(vo->renderer);
	free(vo);
}

static void libretro_video_set_viewport(void *sptr, int width, int height) {
	struct vo_render *renderer = sptr;
	if (width < 16)
		width = 16;
	if (width > VIDEO_VIEWPORT_WIDTH)
		width = VIDEO_VIEWPORT_WIDTH;
	if (height < 6)
		height = 6;
	if (height > VIDEO_VIEWPORT_HEIGHT)
		height = VIDEO_VIEWPORT_HEIGHT;
	vo_render_set_viewport(renderer, width, height);
	renderer->buffer_pitch = width;
}

static void libretro_video_draw(void *sptr) {
	struct vo_render *renderer = sptr;
	int source_width = renderer->viewport.w;
	int source_height = renderer->viewport.h;
	if (source_width < 1 || source_height < 1 ||
	    source_width > VIDEO_MAX_WIDTH || source_height > VIDEO_MAX_HEIGHT / 2)
		return;
	video_width = source_width;
	video_height = source_height * 2;
	for (int y = 0; y < source_height; ++y) {
		uint32_t *top = frame + (2 * y) * source_width;
		uint32_t *bottom = top + source_width;
		if (y < VIDEO_VIEWPORT_HEIGHT && source_width <= VIDEO_VIEWPORT_WIDTH) {
			const uint32_t *source = render_buffer + y * source_width;
			memcpy(top, source, source_width * sizeof(*top));
			memcpy(bottom, source, source_width * sizeof(*bottom));
		} else {
			memset(top, 0, source_width * sizeof(*top));
			memset(bottom, 0, source_width * sizeof(*bottom));
		}
	}
}

static uint8_t libretro_osk_glyph(char c, unsigned row) {
	static const uint8_t font[36][5] = {
		{7,5,5,5,7}, {2,6,2,2,7}, {7,1,7,4,7}, {7,1,7,1,7}, {5,5,7,1,1},
		{7,4,7,1,7}, {7,4,7,5,7}, {7,1,1,1,1}, {7,5,7,5,7}, {7,5,7,1,7},
		{2,5,7,5,5}, {6,5,6,5,6}, {3,4,4,4,3}, {6,5,5,5,6}, {7,4,6,4,7},
		{7,4,6,4,4}, {3,4,5,5,3}, {5,5,7,5,5}, {7,2,2,2,7}, {1,1,1,5,2},
		{5,5,6,5,5}, {4,4,4,4,7}, {5,7,7,5,5}, {5,7,7,7,5}, {2,5,5,5,2},
		{6,5,6,4,4}, {2,5,5,3,1}, {6,5,6,5,5}, {3,4,2,1,6}, {7,2,2,2,2},
		{5,5,5,5,7}, {5,5,5,5,2}, {5,5,7,7,5}, {5,5,2,5,5}, {5,5,2,2,2},
		{7,1,2,4,7},
	};
	if (c >= '0' && c <= '9')
		return row < 5 ? font[c - '0'][row] : 0;
	if (c >= 'A' && c <= 'Z')
		return row < 5 ? font[10 + c - 'A'][row] : 0;
	switch (c) {
	case ';': { static const uint8_t g[5] = {0,2,0,2,4}; return g[row]; }
	case ',': { static const uint8_t g[5] = {0,0,0,2,4}; return g[row]; }
	case '.': { static const uint8_t g[5] = {0,0,0,0,2}; return g[row]; }
	case '/': { static const uint8_t g[5] = {1,1,2,4,4}; return g[row]; }
	default: return 0;
	}
}

static void libretro_osk_fill(unsigned x, unsigned y, unsigned width, unsigned height,
			      uint32_t colour) {
	if (x >= video_width || y >= video_height)
		return;
	if (width > video_width - x)
		width = video_width - x;
	if (height > video_height - y)
		height = video_height - y;
	for (unsigned row = 0; row < height; ++row) {
		uint32_t *pixels = frame + (y + row) * video_width + x;
		for (unsigned col = 0; col < width; ++col)
			pixels[col] = colour;
	}
}

static void libretro_osk_text(unsigned x, unsigned y, const char *text, uint32_t colour) {
	for (; *text; ++text, x += 8) {
		char c = *text;
		if (c >= 'a' && c <= 'z')
			c -= 'a' - 'A';
		for (unsigned row = 0; row < 5; ++row) {
			uint8_t bits = libretro_osk_glyph(c, row);
			for (unsigned col = 0; col < 3; ++col) {
				if (bits & (1 << (2 - col)))
					libretro_osk_fill(x + col * 2, y + row * 2, 2, 2, colour);
			}
		}
	}
}

static void libretro_osk_draw(void) {
	if (!onscreen_keyboard_visible || video_width < 180 || video_height < 150)
		return;
	const unsigned margin = 6, gap = 2, tile_height = 29;
	unsigned tile_width = (video_width - 2 * margin - 9 * gap) / 10;
	if (tile_width < 10)
		return;
	unsigned panel_height = 25 + 5 * tile_height + 4 * gap + margin;
	unsigned panel_y = video_height > panel_height + margin ? video_height - panel_height - margin : 0;
	libretro_osk_fill(0, panel_y, video_width, panel_height + margin, 0xff101820);
	libretro_osk_text(margin + 3, panel_y + 7, "D PAD MOVE A TYPE B CLOSE", 0xffffffff);
	unsigned grid_y = panel_y + 24;
	for (unsigned row = 0; row < 5; ++row) {
		for (unsigned col = 0; col < 10; ++col) {
			unsigned x = margin + col * (tile_width + gap);
			unsigned y = grid_y + row * (tile_height + gap);
			bool selected = row == onscreen_keyboard_row && col == onscreen_keyboard_column;
			libretro_osk_fill(x, y, tile_width, tile_height,
					  selected ? 0xffd08030 : 0xff304050);
			libretro_osk_fill(x, y, tile_width, 1, 0xff90a0b0);
			libretro_osk_fill(x, y + tile_height - 1, tile_width, 1, 0xff080c10);
			const struct libretro_osk_key *key = &onscreen_keyboard_keys[row][col];
			char character_label[2] = { (char)key->value, '\0' };
			const char *label = key->unicode ? character_label : key->label;
			unsigned label_width = (unsigned)strlen(label) * 8 - 2;
			unsigned label_x = x + (tile_width > label_width ? (tile_width - label_width) / 2 : 1);
			libretro_osk_text(label_x, y + (tile_height - 10) / 2, label, 0xffffffff);
		}
	}
}

static void libretro_video_update_geometry(void) {
	if (!environ_cb || (video_width == reported_geometry_width &&
			    video_height == reported_geometry_height))
		return;
	struct retro_game_geometry geometry = {
		.base_width = video_width,
		.base_height = video_height,
		.max_width = VIDEO_MAX_WIDTH,
		.max_height = VIDEO_MAX_HEIGHT,
		.aspect_ratio = 4.0f / 3.0f,
	};
	(void)environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry);
	reported_geometry_width = video_width;
	reported_geometry_height = video_height;
}

static struct joystick_control *libretro_joystick_control_new(char *spec,
							       unsigned control, bool button) {
	if (!spec)
		return NULL;
	char *end = NULL;
	long port = strtol(spec, &end, 10);
	if (end == spec || *end != '\0' || port < 0 || port >= JOYSTICK_NUM_PORTS)
		return NULL;
	struct libretro_joystick_control *control_state = calloc(1, sizeof(*control_state));
	if (!control_state)
		return NULL;
	control_state->port = (unsigned)port;
	control_state->control = control;
	control_state->button = button;
	control_state->public.read = DELEGATE_AS0(int, libretro_joystick_read, control_state);
	control_state->public.free = DELEGATE_AS0(void, libretro_joystick_control_free, control_state);
	return &control_state->public;
}

static struct joystick_control *libretro_joystick_configure_axis(char *spec, unsigned axis) {
	return libretro_joystick_control_new(spec, axis, false);
}

static struct joystick_control *libretro_joystick_configure_button(char *spec, unsigned button) {
	return libretro_joystick_control_new(spec, button, true);
}

static int16_t libretro_joystick_axis_state(unsigned port, unsigned axis) {
	if (!input_state_cb || controller_device[port] == RETRO_DEVICE_NONE ||
	    (port == 0 && (onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick)))
		return 0;
	int16_t value = input_state_cb(port, RETRO_DEVICE_ANALOG,
					      RETRO_DEVICE_INDEX_ANALOG_LEFT,
					      axis ? RETRO_DEVICE_ID_ANALOG_Y : RETRO_DEVICE_ID_ANALOG_X);
	if (value > -8192 && value < 8192) {
		value = 0;
		if (input_state_cb(port, RETRO_DEVICE_JOYPAD, 0,
				   axis ? RETRO_DEVICE_ID_JOYPAD_UP : RETRO_DEVICE_ID_JOYPAD_LEFT))
			value = INT16_MIN;
		if (input_state_cb(port, RETRO_DEVICE_JOYPAD, 0,
				   axis ? RETRO_DEVICE_ID_JOYPAD_DOWN : RETRO_DEVICE_ID_JOYPAD_RIGHT))
			value = INT16_MAX;
	}
	return value;
}

static void libretro_update_paddle_controls(void) {
	if (!paddle_controls_enabled || !input_state_cb ||
	    controller_device[0] == RETRO_DEVICE_NONE ||
	    onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick)
		return;
	bool left = input_state_cb(0, RETRO_DEVICE_JOYPAD, 0,
				   RETRO_DEVICE_ID_JOYPAD_LEFT) != 0;
	bool right = input_state_cb(0, RETRO_DEVICE_JOYPAD, 0,
				    RETRO_DEVICE_ID_JOYPAD_RIGHT) != 0;
	int16_t analog_x = input_state_cb(0, RETRO_DEVICE_ANALOG,
					  RETRO_DEVICE_INDEX_ANALOG_LEFT,
					  RETRO_DEVICE_ID_ANALOG_X);
	int32_t magnitude = analog_x < 0 ? -(int32_t)analog_x : analog_x;
	int32_t delta;
	if (magnitude > 8192) {
		int32_t analog_speed = (magnitude - 8192) * paddle_control_speed /
			(32768 - 8192);
		delta = analog_x < 0 ? -analog_speed : analog_speed;
	} else {
		int32_t direction = (int32_t)right - (int32_t)left;
		delta = direction * paddle_control_speed;
	}
	paddle_control_position += delta;
	if (paddle_control_position > INT16_MAX)
		paddle_control_position = INT16_MAX;
	else if (paddle_control_position < INT16_MIN)
		paddle_control_position = INT16_MIN;
}

static int libretro_joystick_read(void *sptr) {
	struct libretro_joystick_control *control = sptr;
	if (paddle_controls_enabled && control->port == 0 && !control->button &&
	    control->control == 0) {
		if (onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick)
			return 32768;
		return paddle_control_position + 32768;
	}
	if (!input_state_cb || controller_device[control->port] == RETRO_DEVICE_NONE ||
	    (control->port == 0 && (onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick)))
		return control->button ? 0 : 32768;
	if (control->button) {
		unsigned id = control->control ? RETRO_DEVICE_ID_JOYPAD_B : RETRO_DEVICE_ID_JOYPAD_A;
		return input_state_cb(control->port, RETRO_DEVICE_JOYPAD, 0, id) != 0;
	}
	return (int)libretro_joystick_axis_state(control->port, control->control) + 32768;
}

static void libretro_joystick_control_free(void *sptr) {
	free(sptr);
}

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

void retro_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	register_core_options();
}
void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { audio_cb = cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { input_state_cb = cb; }
void retro_set_controller_port_device(unsigned port, unsigned device) {
	if (port < JOYSTICK_NUM_PORTS)
		controller_device[port] = device;
}

void retro_init(void) {
	ui_module_list = libretro_ui_module_list;
	if (environ_cb) {
		enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
		(void)environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format);
		struct retro_keyboard_callback keyboard_callback = {
			.callback = libretro_keyboard_event,
		};
		(void)environ_cb(RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK, &keyboard_callback);
		(void)environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS,
				 (void *)input_descriptors);
	}
}

void retro_deinit(void) {
	if (initialized) {
		libretro_keyboard_release_all();
		xroar_shutdown();
		initialized = false;
		active_audio = NULL;
		video_options_initialized = false;
		tv_input_initialized = false;
		unsupported_rgb_warning = false;
		onscreen_keyboard_visible = false;
		onscreen_keyboard_select_was_pressed = false;
		onscreen_keyboard_a_was_pressed = false;
		onscreen_keyboard_nav_previous = 0;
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
		.geometry = { 640, 480, VIDEO_MAX_WIDTH, VIDEO_MAX_HEIGHT, 4.0f / 3.0f },
		.timing = { 50.0, 44100.0 },
	};
}

void retro_reset(void) {
	if (initialized)
		xroar_hard_reset();
}

static const char *libretro_selected_machine(void) {
	struct retro_variable option = { .key = "xroar_machine" };
	if (!environ_cb ||
	    !environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &option) ||
	    !option.value || strcmp(option.value, "Auto") == 0)
		return NULL;
	if (strcmp(option.value, "Dragon 32") == 0)
		return "dragon32";
	if (strcmp(option.value, "Dragon 64") == 0)
		return "dragon64";
	if (strcmp(option.value, "CoCo (PAL)") == 0)
		return "coco";
	if (strcmp(option.value, "CoCo (NTSC)") == 0)
		return "cocous";
	if (strcmp(option.value, "CoCo 2B (PAL)") == 0)
		return "coco2b";
	if (strcmp(option.value, "CoCo 2B (NTSC)") == 0)
		return "coco2bus";
	if (strcmp(option.value, "CoCo 3 (NTSC)") == 0)
		return "coco3";
	if (strcmp(option.value, "CoCo 3 (PAL)") == 0)
		return "coco3p";
	if (strcmp(option.value, "MC-10") == 0)
		return "mc10";

	fprintf(stderr, "[xroar-libretro] Unknown machine option '%s'; using Auto.\n",
		option.value);
	return NULL;
}

static void libretro_read_paddle_options(void) {
	struct retro_variable option = { .key = "xroar_paddle_controls" };
	paddle_controls_enabled =
		environ_cb &&
		environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &option) &&
		option.value && strcmp(option.value, "On") == 0;

	option = (struct retro_variable){ .key = "xroar_paddle_speed" };
	paddle_control_speed = 1024;
	if (environ_cb &&
	    environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &option) &&
	    option.value) {
		if (strcmp(option.value, "Slow") == 0)
			paddle_control_speed = 512;
		else if (strcmp(option.value, "Fast") == 0)
			paddle_control_speed = 2048;
	}
}

static const char *libretro_get_option(const char *key) {
	struct retro_variable option = { .key = key };
	if (!environ_cb ||
	    !environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &option) ||
	    !option.value)
		return NULL;
	return option.value;
}

static int libretro_numeric_option(const char *key, int default_value, int minimum,
				   int maximum) {
	const char *value = libretro_get_option(key);
	if (!value)
		return default_value;
	char *end = NULL;
	errno = 0;
	long parsed = strtol(value, &end, 10);
	if (errno == ERANGE || end == value || *end != '\0' ||
	    parsed < minimum || parsed > maximum || parsed % 5 != 0) {
		fprintf(stderr, "[xroar-libretro] Invalid value '%s' for %s; using %d.\n",
			value, key, default_value);
		return default_value;
	}
	return (int)parsed;
}

static int libretro_composite_renderer_option(void) {
	const char *value = libretro_get_option("xroar_composite_renderer");
	if (!value || strcmp(value, "Default (5-bit)") == 0)
		return VO_CMP_CCR_5BIT;
	if (strcmp(value, "None") == 0)
		return VO_CMP_CCR_PALETTE;
	if (strcmp(value, "Simple") == 0)
		return VO_CMP_CCR_2BIT;
	if (strcmp(value, "Partial NTSC") == 0)
		return VO_CMP_CCR_PARTIAL;
	if (strcmp(value, "Simulated") == 0)
		return VO_CMP_CCR_SIMULATED;
	fprintf(stderr,
		"[xroar-libretro] Unknown composite renderer '%s'; using Default (5-bit).\n",
		value);
	return VO_CMP_CCR_5BIT;
}

static int libretro_picture_area_option(void) {
	const char *value = libretro_get_option("xroar_picture_area");
	if (!value || strcmp(value, "Auto") == 0)
		return UI_AUTO;
	if (strcmp(value, "Zoomed (512x384)") == 0)
		return VO_PICTURE_ZOOMED;
	if (strcmp(value, "Title (640x480)") == 0)
		return VO_PICTURE_TITLE;
	if (strcmp(value, "Action (720x540)") == 0)
		return VO_PICTURE_ACTION;
	if (strcmp(value, "Underscan (736x552)") == 0)
		return VO_PICTURE_UNDERSCAN;
	fprintf(stderr, "[xroar-libretro] Unknown picture area '%s'; using Auto.\n", value);
	return UI_AUTO;
}

static bool libretro_is_coco3(void) {
	return xroar.machine_config && xroar.machine_config->architecture &&
		strcmp(xroar.machine_config->architecture, "coco3") == 0;
}

static void libretro_apply_video_options(void) {
	if (!initialized && !xroar.machine_config)
		return;

	int tv_input = default_tv_input;
	const char *tv_input_option = libretro_get_option("xroar_tv_input");
	if (tv_input_option && strcmp(tv_input_option, "Auto") != 0) {
		if (strcmp(tv_input_option, "S-Video / no cross-colour") == 0)
			tv_input = TV_INPUT_SVIDEO;
		else if (strcmp(tv_input_option, "Composite (blue-red)") == 0)
			tv_input = TV_INPUT_CMP_KBRW;
		else if (strcmp(tv_input_option, "Composite (red-blue)") == 0)
			tv_input = TV_INPUT_CMP_KRBW;
		else if (strcmp(tv_input_option, "RGB (CoCo 3 only)") == 0)
			tv_input = TV_INPUT_RGB;
		else
			fprintf(stderr, "[xroar-libretro] Unknown TV input '%s'; using Auto.\n",
				tv_input_option);
	}
	if (tv_input == TV_INPUT_RGB && !libretro_is_coco3()) {
		if (!unsupported_rgb_warning) {
			fprintf(stderr,
				"[xroar-libretro] RGB TV input is only supported by CoCo 3; using Auto.\n");
			unsupported_rgb_warning = true;
		}
		tv_input = default_tv_input;
	} else {
		unsupported_rgb_warning = false;
	}
	if (!tv_input_initialized || tv_input != applied_tv_input) {
		ui_update_state(-1, ui_tag_tv_input, tv_input, NULL);
		applied_tv_input = tv_input;
		tv_input_initialized = true;
	}

	int composite_renderer = libretro_composite_renderer_option();
	if (!video_options_initialized ||
	    composite_renderer != applied_composite_renderer) {
		ui_update_state(-1, ui_tag_ccr, composite_renderer, NULL);
		applied_composite_renderer = composite_renderer;
	}

	int picture_area = libretro_picture_area_option();
	if (!video_options_initialized || picture_area != applied_picture_area) {
		ui_update_state(-1, ui_tag_picture, picture_area, NULL);
		applied_picture_area = picture_area;
	}

	int brightness = libretro_numeric_option("xroar_brightness", 50, 0, 100);
	if (!video_options_initialized || brightness != applied_brightness) {
		ui_update_state(-1, ui_tag_brightness, brightness, NULL);
		applied_brightness = brightness;
	}

	int contrast = libretro_numeric_option("xroar_contrast", 50, 0, 100);
	if (!video_options_initialized || contrast != applied_contrast) {
		ui_update_state(-1, ui_tag_contrast, contrast, NULL);
		applied_contrast = contrast;
	}

	int saturation = libretro_numeric_option("xroar_saturation", 50, 0, 100);
	if (!video_options_initialized || saturation != applied_saturation) {
		ui_update_state(-1, ui_tag_saturation, saturation, NULL);
		applied_saturation = saturation;
	}

	int hue = libretro_numeric_option("xroar_hue", 0, -175, 180);
	if (!video_options_initialized || hue != applied_hue) {
		ui_update_state(-1, ui_tag_hue, hue, NULL);
		applied_hue = hue;
	}
	video_options_initialized = true;
}

static bool libretro_detect_machine(const char *path, char *machine, size_t machine_size) {
	FILE *file = fopen(path, "rb");
	if (!file)
		return false;

	off_t file_size = fs_file_size(file);
	uint32_t crc32 = CRC32_RESET;
	if (file_size > 0) {
		crc32 = fs_file_crc32(file);
		while ((file_size & 0xfff) != 0) {
			const uint8_t padding = 0xff;
			crc32 = crc32_block(crc32, &padding, 1);
			file_size++;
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

bool retro_load_game(const struct retro_game_info *game) {
	if (initialized)
		retro_deinit();
	if (!game || !game->path)
		return false;
	ui_module_list = libretro_ui_module_list;
	const char *machine = libretro_selected_machine();
	libretro_read_paddle_options();
	paddle_control_position = 0;
	char detected_machine[32];
	if (!machine && libretro_detect_machine(game->path, detected_machine,
						sizeof(detected_machine)))
		machine = detected_machine;

	const char *system_dir = NULL;
	if (environ_cb)
		(void)environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_dir);

	char *argv[40];
	int argc = 0;
	argv[argc++] = "xroar-libretro";
	argv[argc++] = "-no-c";
	argv[argc++] = "-ui";
	argv[argc++] = "libretro";
	argv[argc++] = "-ao";
	argv[argc++] = "libretro";
	if (machine) {
		argv[argc++] = "-machine";
		argv[argc++] = (char *)machine;
	}
	/* Configure both machine joystick ports to read the matching libretro
	 * joypad.  XRoar applies pending axis/button specs when the next -joy is
	 * parsed, so the final -joy closes the second configuration. */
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
	argv[argc++] = (char *)game->path;
	argv[argc] = NULL;
	ao_module_list = libretro_ao_module_list;
	struct ui_interface *ui = xroar_init(argc, argv);
	if (!ui)
		return false;
	xroar_init_finish();
	default_tv_input = xroar.machine_config ? xroar.machine_config->tv_input :
		TV_INPUT_SVIDEO;
	applied_tv_input = default_tv_input;
	tv_input_initialized = true;
	video_options_initialized = false;
	unsupported_rgb_warning = false;
	libretro_apply_video_options();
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
	bool updated = false;
	if (environ_cb &&
	    environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) {
		libretro_read_paddle_options();
		libretro_apply_video_options();
	}
	libretro_update_joypad_keys();
	libretro_update_paddle_controls();
	xroar_run(EVENT_MS(20));
	libretro_video_update_geometry();
	libretro_osk_draw();
	if (video_cb)
		video_cb(frame, video_width, video_height, video_width * sizeof(frame[0]));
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

static char *libretro_state_tempfile(void) {
	char *path = strdup("/tmp/xroar-libretro-state-XXXXXX");
	if (!path)
		return NULL;
	int fd = mkstemp(path);
	if (fd < 0) {
		free(path);
		return NULL;
	}
	close(fd);
	return path;
}

size_t retro_serialize_size(void) { return STATE_BUFFER_SIZE; }

bool retro_serialize(void *data, size_t size) {
	if (!initialized || !data || size < STATE_BUFFER_SIZE)
		return false;
	char *path = libretro_state_tempfile();
	if (!path)
		return false;
	int result = write_snapshot(path);
	FILE *snapshot = result == 0 ? fopen(path, "rb") : NULL;
	bool success = false;
	if (snapshot && fseek(snapshot, 0, SEEK_END) == 0) {
		long snapshot_size = ftell(snapshot);
		if (snapshot_size >= 0 && (unsigned long)snapshot_size <= STATE_SNAPSHOT_MAX &&
		    fseek(snapshot, 0, SEEK_SET) == 0) {
			uint8_t *state = data;
			memset(state, 0, STATE_BUFFER_SIZE);
			memcpy(state, state_magic, sizeof(state_magic));
			uint64_t length = (uint64_t)snapshot_size;
			for (unsigned i = 0; i < 8; ++i)
				state[8 + i] = (uint8_t)(length >> (i * 8));
			success = fread(state + STATE_HEADER_SIZE, 1, (size_t)snapshot_size, snapshot) ==
				  (size_t)snapshot_size;
			if (success) {
				uint32_t checksum = libretro_state_crc32(state + STATE_HEADER_SIZE,
								 (size_t)snapshot_size);
				for (unsigned i = 0; i < 4; ++i)
					state[16 + i] = (uint8_t)(checksum >> (i * 8));
			}
		}
	}
	if (snapshot)
		fclose(snapshot);
	unlink(path);
	free(path);
	return success;
}

bool retro_unserialize(const void *data, size_t size) {
	if (!initialized || !data || size < STATE_BUFFER_SIZE)
		return false;
	const uint8_t *state = data;
	if (memcmp(state, state_magic, sizeof(state_magic)) != 0)
		return false;
	uint64_t length = 0;
	for (unsigned i = 0; i < 8; ++i)
		length |= (uint64_t)state[8 + i] << (i * 8);
	if (length == 0 || length > STATE_SNAPSHOT_MAX)
		return false;
	uint32_t stored_checksum = 0;
	for (unsigned i = 0; i < 4; ++i)
		stored_checksum |= (uint32_t)state[16 + i] << (i * 8);
	if (libretro_state_crc32(state + STATE_HEADER_SIZE, (size_t)length) != stored_checksum)
		return false;
	char *path = libretro_state_tempfile();
	if (!path)
		return false;
	FILE *snapshot = fopen(path, "wb");
	bool success = snapshot != NULL;
	if (snapshot) {
		success = fwrite(state + STATE_HEADER_SIZE, 1, (size_t)length, snapshot) == length;
		if (fclose(snapshot) != 0)
			success = false;
	}
	if (success)
		success = read_snapshot(path) == 0;
	unlink(path);
	free(path);
	if (success && active_audio) {
		active_audio->queue_head = 0;
		active_audio->queue_frames = 0;
	}
	return success;
}
void retro_cheat_reset(void) { }
void retro_cheat_set(unsigned index, bool enabled, const char *code) {
	(void)index;
	(void)enabled;
	(void)code;
}
unsigned retro_get_region(void) { return RETRO_REGION_PAL; }
void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
