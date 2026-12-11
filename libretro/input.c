/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns keyboard, joypad, paddle controls, and the on-screen keyboard. */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "libretro_internal.h"
#include "osk_blend.h"
#include "src/keyboard.h"
#include "src/xroar.h"

struct libretro_key_state {
	unsigned value;
	uint8_t type;
};

struct libretro_osk_key {
	const char *label;
	unsigned value;
	bool unicode;
};

struct libretro_joystick_control {
	struct joystick_control public;
	unsigned port;
	unsigned control;
	bool button;
};

enum libretro_input_action_type {
	LIBRETRO_INPUT_ACTION_DISABLED,
	LIBRETRO_INPUT_ACTION_OSK_TOGGLE,
	LIBRETRO_INPUT_ACTION_FAST_FORWARD_HOLD,
	LIBRETRO_INPUT_ACTION_FAST_FORWARD_TOGGLE,
	LIBRETRO_INPUT_ACTION_UNICODE,
	LIBRETRO_INPUT_ACTION_SCANCODE,
	LIBRETRO_INPUT_ACTION_JOYSTICK,
};

struct libretro_input_action {
	const char *name;
	enum libretro_input_action_type type;
	unsigned value;
};

enum {
	LIBRETRO_KEY_NONE,
	LIBRETRO_KEY_UNICODE,
	LIBRETRO_KEY_SCANCODE,
};

#define LIBRETRO_INPUT_ACTION_MAX RETRO_NUM_CORE_OPTION_VALUES_MAX
#define OSK_CHAR(c) { NULL, (unsigned char)(c), true }
#define OSK_UNICODE(c, text) { text, (unsigned char)(c), true }
#define OSK_SCAN(s, text) { text, s, false }
static const struct libretro_osk_key onscreen_keyboard_keys[5][11] = {
	{ OSK_CHAR('1'), OSK_CHAR('2'), OSK_CHAR('3'), OSK_CHAR('4'), OSK_CHAR('5'),
	  OSK_CHAR('6'), OSK_CHAR('7'), OSK_CHAR('8'), OSK_CHAR('9'), OSK_CHAR('0'),
	  OSK_SCAN(DSCAN_BACKSPACE, "BKS") },
	{ OSK_UNICODE('\t', "TAB"), OSK_CHAR('Q'), OSK_CHAR('W'), OSK_CHAR('E'),
	  OSK_CHAR('R'), OSK_CHAR('T'), OSK_CHAR('Y'), OSK_CHAR('U'), OSK_CHAR('I'),
	  OSK_CHAR('O'), OSK_CHAR('P') },
	{ OSK_SCAN(DSCAN_F1, "F1"), OSK_CHAR('A'), OSK_CHAR('S'), OSK_CHAR('D'),
	  OSK_CHAR('F'), OSK_CHAR('G'), OSK_CHAR('H'), OSK_CHAR('J'), OSK_CHAR('K'),
	  OSK_CHAR('L'), OSK_CHAR(';') },
	{ OSK_SCAN(DSCAN_F2, "F2"), OSK_CHAR('Z'), OSK_CHAR('X'), OSK_CHAR('C'),
	  OSK_CHAR('V'), OSK_CHAR('B'), OSK_CHAR('N'), OSK_CHAR('M'), OSK_CHAR(','),
	  OSK_SCAN(DSCAN_UP, "UP"), OSK_SCAN(DSCAN_ENTER, "ENT") },
	{ OSK_SCAN(DSCAN_SHIFT, "SHF"), OSK_SCAN(DSCAN_CTRL, "CTRL"),
	  OSK_SCAN(DSCAN_ALT, "ALT"), OSK_SCAN(DSCAN_BREAK, "BRK"),
	  OSK_SCAN(DSCAN_CLEAR, "CLR"), OSK_SCAN(DSCAN_SPACE, "SPC"),
	  OSK_SCAN(DSCAN_INVALID, ""), OSK_SCAN(DSCAN_INVALID, ""),
	  OSK_SCAN(DSCAN_LEFT, "LT"), OSK_SCAN(DSCAN_DOWN, "DN"),
	  OSK_SCAN(DSCAN_RIGHT, "RT") },
};
static const struct libretro_osk_key onscreen_keyboard_symbols[4][11] = {
	{ OSK_CHAR('1'), OSK_CHAR('2'), OSK_CHAR('3'), OSK_CHAR('4'), OSK_CHAR('5'),
	  OSK_CHAR('6'), OSK_CHAR('7'), OSK_CHAR('8'), OSK_CHAR('9'), OSK_CHAR('0'),
	  OSK_SCAN(DSCAN_BACKSPACE, "BKS") },
	{ OSK_CHAR('!'), OSK_CHAR('@'), OSK_CHAR('#'), OSK_CHAR('$'), OSK_CHAR('%'),
	  OSK_CHAR('^'), OSK_CHAR('&'), OSK_CHAR('*'), OSK_CHAR('('), OSK_CHAR(')'),
	  OSK_CHAR('\'') },
	{ OSK_CHAR('"'), OSK_CHAR('-'), OSK_CHAR('_'), OSK_CHAR('='), OSK_CHAR('+'),
	  OSK_CHAR('`'), OSK_CHAR('~'), OSK_CHAR('|'), OSK_CHAR('['), OSK_CHAR(']'),
	  OSK_CHAR('\\') },
	{ OSK_CHAR(':'), OSK_CHAR('{'), OSK_CHAR('}'), OSK_CHAR('.'), OSK_CHAR('/'),
	  OSK_CHAR('?'), OSK_CHAR(';'), OSK_CHAR('<'), OSK_CHAR('>'),
	  OSK_SCAN(DSCAN_UP, "UP"), OSK_SCAN(DSCAN_ENTER, "ENT") },
};
#undef OSK_SCAN
#undef OSK_UNICODE
#undef OSK_CHAR

#define INPUT_DESC(p, d, i, n, label) { p, d, i, n, label }
static char input_target_descriptions[LIBRETRO_INPUT_TARGET_COUNT][64];
static struct retro_input_descriptor input_descriptors[] = {
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_A]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_B]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_X]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_Y]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_UP]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_DOWN]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_LEFT]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_RIGHT]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_L]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_L2]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_L3]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_R]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_R2]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_R3]),
	INPUT_DESC(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Left Stick X"),
	INPUT_DESC(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Left Stick Y"),
	INPUT_DESC(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Right Stick X"),
	INPUT_DESC(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Right Stick Y"),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_SELECT]),
	INPUT_DESC(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, input_target_descriptions[RETRO_DEVICE_ID_JOYPAD_START]),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "Joystick 2 Up"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "Joystick 2 Down"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "Joystick 2 Left"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "Joystick 2 Right"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "Joystick 2 Fire"),
	INPUT_DESC(1, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "Joystick 2 Fire 2"),
	{0},
};
#undef INPUT_DESC

static retro_environment_t environ_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static struct libretro_key_state keyboard_key_state[512];
static struct libretro_input_action input_actions[LIBRETRO_INPUT_ACTION_MAX];
static struct retro_core_option_value input_action_option_values[LIBRETRO_INPUT_ACTION_MAX];
static char input_action_names[LIBRETRO_INPUT_ACTION_MAX][32];
static unsigned input_action_count;
static bool input_actions_initialized;
static unsigned mapped_input_actions[LIBRETRO_INPUT_TARGET_COUNT];
static unsigned mapped_key_press_counts[LIBRETRO_INPUT_ACTION_MAX];
static bool joypad_target_pressed[LIBRETRO_INPUT_TARGET_COUNT];
static bool fast_forward_toggle_enabled;
static bool fast_forward_toggle_was_pressed;
static bool fast_forward_override_active;
static bool fast_forward_override_support_checked;
static bool fast_forward_override_supported;
static bool fast_forward_override_warning_reported;
static unsigned controller_device[JOYSTICK_NUM_PORTS] = {
	RETRO_DEVICE_JOYPAD, RETRO_DEVICE_JOYPAD
};
static bool active;
static bool paddle_controls_enabled;
static bool suppress_break_on_escape = true;
static int32_t paddle_control_position[JOYSTICK_NUM_PORTS];
static int32_t paddle_control_speed = 1024;
static bool onscreen_keyboard_visible;
static unsigned onscreen_keyboard_opacity = 100;
static bool onscreen_keyboard_toggle_was_pressed;
static bool onscreen_keyboard_a_was_pressed;
static bool onscreen_keyboard_b_was_pressed;
static bool onscreen_keyboard_symbols_visible;
static bool onscreen_keyboard_shift_latched;
static bool onscreen_keyboard_shift_held;
static bool onscreen_keyboard_ctrl_latched;
static bool onscreen_keyboard_alt_latched;
static bool onscreen_keyboard_ctrl_held;
static bool onscreen_keyboard_alt_held;
static unsigned onscreen_keyboard_modifier_tap[3];
static unsigned onscreen_keyboard_frame;
static bool onscreen_keyboard_key_held;
static bool onscreen_keyboard_suppress_joystick;
static unsigned onscreen_keyboard_row;
static unsigned onscreen_keyboard_column;
static unsigned onscreen_keyboard_nav_repeat;
static unsigned onscreen_keyboard_nav_previous;
static unsigned onscreen_keyboard_held_key;
static bool onscreen_keyboard_held_unicode;
static unsigned analog_stick_targets[LIBRETRO_ANALOG_STICK_COUNT] = { 1, 0 };
static const char * const default_input_action_names[LIBRETRO_INPUT_TARGET_COUNT] = {
	"Joystick 1 Fire 2",
	"Keyboard: Y",
	"Toggle on-screen keyboard",
	"Keyboard: Enter",
	"Joystick 1 Up",
	"Joystick 1 Down",
	"Joystick 1 Left",
	"Joystick 1 Right",
	"Joystick 1 Fire",
	"Keyboard: N",
	"Disabled",
	"Disabled",
	"Disabled",
	"Fast Forward (hold)",
	"Disabled",
	"Disabled",
};

enum {
	LIBRETRO_JOYSTICK_1_UP = 1,
	LIBRETRO_JOYSTICK_1_DOWN,
	LIBRETRO_JOYSTICK_1_LEFT,
	LIBRETRO_JOYSTICK_1_RIGHT,
	LIBRETRO_JOYSTICK_1_FIRE,
	LIBRETRO_JOYSTICK_1_FIRE_2,
	LIBRETRO_JOYSTICK_2_UP,
	LIBRETRO_JOYSTICK_2_DOWN,
	LIBRETRO_JOYSTICK_2_LEFT,
	LIBRETRO_JOYSTICK_2_RIGHT,
	LIBRETRO_JOYSTICK_2_FIRE,
	LIBRETRO_JOYSTICK_2_FIRE_2,
};

static void add_input_action(const char *name, enum libretro_input_action_type type,
			     unsigned value) {
	if (input_action_count + 1 >= LIBRETRO_INPUT_ACTION_MAX) {
		fprintf(stderr, "[xroar-libretro] Input action list exceeds libretro's option limit.\n");
		return;
	}
	unsigned index = input_action_count++;
	snprintf(input_action_names[index], sizeof(input_action_names[index]), "%s", name);
	input_actions[index] = (struct libretro_input_action){
		.name = input_action_names[index],
		.type = type,
		.value = value,
	};
	input_action_option_values[index] = (struct retro_core_option_value){
		.value = input_action_names[index],
	};
}

static void initialize_input_actions(void) {
	if (input_actions_initialized)
		return;
	input_actions_initialized = true;
	add_input_action("Disabled", LIBRETRO_INPUT_ACTION_DISABLED, 0);
	add_input_action("Toggle on-screen keyboard", LIBRETRO_INPUT_ACTION_OSK_TOGGLE, 0);
	add_input_action("Fast Forward (hold)", LIBRETRO_INPUT_ACTION_FAST_FORWARD_HOLD, 0);
	add_input_action("Fast Forward (toggle)", LIBRETRO_INPUT_ACTION_FAST_FORWARD_TOGGLE, 0);
	add_input_action("Joystick 1 Up", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_1_UP);
	add_input_action("Joystick 1 Down", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_1_DOWN);
	add_input_action("Joystick 1 Left", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_1_LEFT);
	add_input_action("Joystick 1 Right", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_1_RIGHT);
	add_input_action("Joystick 1 Fire", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_1_FIRE);
	add_input_action("Joystick 1 Fire 2", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_1_FIRE_2);
	add_input_action("Joystick 2 Up", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_2_UP);
	add_input_action("Joystick 2 Down", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_2_DOWN);
	add_input_action("Joystick 2 Left", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_2_LEFT);
	add_input_action("Joystick 2 Right", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_2_RIGHT);
	add_input_action("Joystick 2 Fire", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_2_FIRE);
	add_input_action("Joystick 2 Fire 2", LIBRETRO_INPUT_ACTION_JOYSTICK, LIBRETRO_JOYSTICK_2_FIRE_2);

	static const struct {
		const char *name;
		unsigned scancode;
	} keyboard_scancodes[] = {
		{ "Keyboard: Up", DSCAN_UP },
		{ "Keyboard: Down", DSCAN_DOWN },
		{ "Keyboard: Left", DSCAN_LEFT },
		{ "Keyboard: Right", DSCAN_RIGHT },
		{ "Keyboard: Space", DSCAN_SPACE },
		{ "Keyboard: Enter", DSCAN_ENTER },
		{ "Keyboard: Backspace", DSCAN_BACKSPACE },
		{ "Keyboard: Clear", DSCAN_CLEAR },
		{ "Keyboard: Shift", DSCAN_SHIFT },
		{ "Keyboard: Control", DSCAN_CTRL },
		{ "Keyboard: Alt", DSCAN_ALT },
		{ "Keyboard: Break", DSCAN_BREAK },
		{ "Keyboard: F1", DSCAN_F1 },
		{ "Keyboard: F2", DSCAN_F2 },
	};
	for (unsigned i = 0; i < sizeof(keyboard_scancodes) / sizeof(keyboard_scancodes[0]); ++i)
		add_input_action(keyboard_scancodes[i].name, LIBRETRO_INPUT_ACTION_SCANCODE,
				 keyboard_scancodes[i].scancode);

	static const char keyboard_characters[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!\"#$%&'()*+,-./:;<=>?@[\\]^_`{}~";
	for (const char *character = keyboard_characters; *character; ++character) {
		char name[32];
		snprintf(name, sizeof(name), "Keyboard: %c", *character);
		add_input_action(name, LIBRETRO_INPUT_ACTION_UNICODE, (unsigned char)*character);
	}
	add_input_action("Keyboard: Vertical bar", LIBRETRO_INPUT_ACTION_UNICODE, '|');
}

const struct retro_core_option_value *libretro_input_action_values(void) {
	initialize_input_actions();
	return input_action_option_values;
}

static int find_input_action(const char *name) {
	initialize_input_actions();
	if (!name)
		return -1;
	for (unsigned i = 0; i < input_action_count; ++i) {
		if (strcmp(input_actions[i].name, name) == 0)
			return (int)i;
	}
	return -1;
}

static bool input_target_is_osk_toggle(unsigned target) {
	if (target >= LIBRETRO_INPUT_TARGET_COUNT)
		return false;
	unsigned action = mapped_input_actions[target];
	return action < input_action_count &&
		input_actions[action].type == LIBRETRO_INPUT_ACTION_OSK_TOGGLE;
}

static void warn_fast_forward_override_unavailable(void) {
	if (fast_forward_override_warning_reported)
		return;
	fprintf(stderr,
		"[xroar-libretro] Fast-forward input actions require frontend support for libretro fast-forward overrides.\n");
	fast_forward_override_warning_reported = true;
}

static void set_fast_forward_override(bool enabled) {
	if (enabled == fast_forward_override_active || !environ_cb)
		return;
	if (!fast_forward_override_support_checked) {
		fast_forward_override_supported =
			environ_cb(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, NULL);
		fast_forward_override_support_checked = true;
	}
	if (!fast_forward_override_supported) {
		if (enabled)
			warn_fast_forward_override_unavailable();
		return;
	}

	struct retro_fastforwarding_override override = {
		.ratio = 0.0f,
		.fastforward = enabled,
		.notification = enabled,
		.inhibit_toggle = false,
	};
	if (!environ_cb(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &override)) {
		fast_forward_override_supported = false;
		fast_forward_override_active = false;
		warn_fast_forward_override_unavailable();
		return;
	}
	fast_forward_override_active = enabled;
}

static void update_fast_forward(void) {
	bool hold_pressed = false;
	bool toggle_pressed = false;
	for (unsigned i = 0; i < LIBRETRO_INPUT_TARGET_COUNT; ++i) {
		if (!joypad_target_pressed[i] || mapped_input_actions[i] >= input_action_count)
			continue;
		enum libretro_input_action_type type = input_actions[mapped_input_actions[i]].type;
		hold_pressed |= type == LIBRETRO_INPUT_ACTION_FAST_FORWARD_HOLD;
		toggle_pressed |= type == LIBRETRO_INPUT_ACTION_FAST_FORWARD_TOGGLE;
	}
	if (toggle_pressed && !fast_forward_toggle_was_pressed)
		fast_forward_toggle_enabled = !fast_forward_toggle_enabled;
	fast_forward_toggle_was_pressed = toggle_pressed;
	set_fast_forward_override(hold_pressed || fast_forward_toggle_enabled);
}

static void release_mapped_keyboard_actions(void) {
	struct keyboard_interface *keyboard = xroar.keyboard_interface;
	for (unsigned i = 0; i < input_action_count; ++i) {
		if (mapped_key_press_counts[i] == 0)
			continue;
		if (keyboard && input_actions[i].type == LIBRETRO_INPUT_ACTION_UNICODE)
			keyboard_unicode_release(keyboard, input_actions[i].value);
		else if (keyboard && input_actions[i].type == LIBRETRO_INPUT_ACTION_SCANCODE)
			keyboard_release(keyboard, (int)input_actions[i].value);
		mapped_key_press_counts[i] = 0;
	}
}

static void update_input_descriptors(void) {
	initialize_input_actions();
	for (unsigned i = 0; i < LIBRETRO_INPUT_TARGET_COUNT; ++i) {
		unsigned action = mapped_input_actions[i];
		const char *label = action < input_action_count
			? input_actions[action].name : "Unassigned";
		bool toggle_osk = input_target_is_osk_toggle(i);
		const char *overlay_action = NULL;
		if (!toggle_osk) {
			switch (i) {
			case RETRO_DEVICE_ID_JOYPAD_A: overlay_action = " / OSK Type"; break;
			case RETRO_DEVICE_ID_JOYPAD_B: overlay_action = " / OSK Symbols"; break;
			case RETRO_DEVICE_ID_JOYPAD_UP: overlay_action = " / OSK Up"; break;
			case RETRO_DEVICE_ID_JOYPAD_DOWN: overlay_action = " / OSK Down"; break;
			case RETRO_DEVICE_ID_JOYPAD_LEFT: overlay_action = " / OSK Left"; break;
			case RETRO_DEVICE_ID_JOYPAD_RIGHT: overlay_action = " / OSK Right"; break;
			default: break;
			}
		}
		const char *paddle_action = "";
		if (paddle_controls_enabled && action < input_action_count &&
		    input_actions[action].type == LIBRETRO_INPUT_ACTION_JOYSTICK &&
		    (input_actions[action].value == LIBRETRO_JOYSTICK_1_LEFT ||
		     input_actions[action].value == LIBRETRO_JOYSTICK_2_LEFT))
			paddle_action = " / Paddle Nudge Left";
		else if (paddle_controls_enabled && action < input_action_count &&
			 input_actions[action].type == LIBRETRO_INPUT_ACTION_JOYSTICK &&
			 (input_actions[action].value == LIBRETRO_JOYSTICK_1_RIGHT ||
			  input_actions[action].value == LIBRETRO_JOYSTICK_2_RIGHT))
			paddle_action = " / Paddle Nudge Right";
		snprintf(input_target_descriptions[i], sizeof(input_target_descriptions[i]),
			 "%s%s%s", label, paddle_action, overlay_action ? overlay_action : "");
	}
	if (environ_cb)
		(void)environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, input_descriptors);
}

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
	if (!active || !keyboard)
		return;
	if (keycode == RETROK_ESCAPE && suppress_break_on_escape)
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

void libretro_input_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	fast_forward_override_active = false;
	fast_forward_override_support_checked = false;
	fast_forward_override_supported = false;
	fast_forward_override_warning_reported = false;
}

void libretro_input_set_poll(retro_input_poll_t cb) {
	input_poll_cb = cb;
}

void libretro_input_set_state(retro_input_state_t cb) {
	input_state_cb = cb;
}

void libretro_input_set_active(bool value) {
	active = value;
	if (!active) {
		memset(paddle_control_position, 0, sizeof(paddle_control_position));
		onscreen_keyboard_visible = false;
		onscreen_keyboard_toggle_was_pressed = false;
		onscreen_keyboard_a_was_pressed = false;
		onscreen_keyboard_b_was_pressed = false;
		onscreen_keyboard_symbols_visible = false;
		onscreen_keyboard_shift_latched = false;
		onscreen_keyboard_shift_held = false;
		onscreen_keyboard_ctrl_latched = false;
		onscreen_keyboard_alt_latched = false;
		memset(onscreen_keyboard_modifier_tap, 0, sizeof(onscreen_keyboard_modifier_tap));
		onscreen_keyboard_nav_previous = 0;
		fast_forward_toggle_enabled = false;
		fast_forward_toggle_was_pressed = false;
		set_fast_forward_override(false);
	}
}

void libretro_input_set_controller_port_device(unsigned port, unsigned device) {
	if (port < JOYSTICK_NUM_PORTS)
		controller_device[port] = device;
}

void libretro_input_init(void) {
	if (!environ_cb)
		return;
	libretro_input_read_options();
	struct retro_keyboard_callback keyboard_callback = {
		.callback = libretro_keyboard_event,
	};
	(void)environ_cb(RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK, &keyboard_callback);
}

void libretro_input_read_options(void) {
	libretro_options_read_paddle(&paddle_controls_enabled, &paddle_control_speed);
	const char *opacity = libretro_options_get("xroar_osk_opacity");
	onscreen_keyboard_opacity = 100;
	if (opacity) {
		if (strcmp(opacity, "20%") == 0) onscreen_keyboard_opacity = 20;
		else if (strcmp(opacity, "40%") == 0) onscreen_keyboard_opacity = 40;
		else if (strcmp(opacity, "60%") == 0) onscreen_keyboard_opacity = 60;
		else if (strcmp(opacity, "80%") == 0) onscreen_keyboard_opacity = 80;
	}
	bool suppress_escape = libretro_options_suppress_break_on_escape();
	if (suppress_escape && !suppress_break_on_escape) {
		struct keyboard_interface *keyboard = xroar.keyboard_interface;
		struct libretro_key_state *state = &keyboard_key_state[RETROK_ESCAPE];
		if (keyboard && state->type == LIBRETRO_KEY_SCANCODE)
			keyboard_release(keyboard, (int)state->value);
		*state = (struct libretro_key_state){0};
	}
	suppress_break_on_escape = suppress_escape;
	release_mapped_keyboard_actions();
	fast_forward_toggle_enabled = false;
	fast_forward_toggle_was_pressed = false;
	set_fast_forward_override(false);
	initialize_input_actions();
	for (unsigned i = 0; i < LIBRETRO_INPUT_TARGET_COUNT; ++i) {
		const char *value = libretro_options_input_action(i);
		int action = find_input_action(value ? value : default_input_action_names[i]);
		if (action < 0) {
			fprintf(stderr, "[xroar-libretro] Unknown action for RetroPad target %u; using default.\n",
				i);
			action = find_input_action(default_input_action_names[i]);
		}
		mapped_input_actions[i] = action >= 0 ? (unsigned)action : 0;
	}
	static const char * const default_stick_targets[LIBRETRO_ANALOG_STICK_COUNT] = {
		"Joystick 1 (analog)",
		"Disabled",
	};
	for (unsigned i = 0; i < LIBRETRO_ANALOG_STICK_COUNT; ++i) {
		const char *value = libretro_options_input_stick(i);
		if (!value)
			value = default_stick_targets[i];
		if (strcmp(value, "Joystick 1 (analog)") == 0)
			analog_stick_targets[i] = 1;
		else if (strcmp(value, "Joystick 2 (analog)") == 0)
			analog_stick_targets[i] = 2;
		else if (strcmp(value, "Keyboard: Arrow Keys") == 0)
			analog_stick_targets[i] = 3;
		else if (strcmp(value, "Disabled") == 0)
			analog_stick_targets[i] = 0;
		else {
			fprintf(stderr, "[xroar-libretro] Unknown target for %s stick; disabling it.\n",
				i == RETRO_DEVICE_INDEX_ANALOG_LEFT ? "left" : "right");
			analog_stick_targets[i] = 0;
		}
	}
	onscreen_keyboard_toggle_was_pressed = false;
	update_input_descriptors();
}

void libretro_input_release_all(void) {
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
	release_mapped_keyboard_actions();
	if (onscreen_keyboard_key_held) {
		if (onscreen_keyboard_held_unicode)
			keyboard_unicode_release(keyboard, onscreen_keyboard_held_key);
		else
			keyboard_release(keyboard, (int)onscreen_keyboard_held_key);
		onscreen_keyboard_key_held = false;
	}
	if (onscreen_keyboard_shift_held) {
		keyboard_release(keyboard, DSCAN_SHIFT);
		onscreen_keyboard_shift_held = false;
	}
	if (onscreen_keyboard_ctrl_held) {
		keyboard_release(keyboard, DSCAN_CTRL);
		onscreen_keyboard_ctrl_held = false;
	}
	if (onscreen_keyboard_alt_held) {
		keyboard_release(keyboard, DSCAN_ALT);
		onscreen_keyboard_alt_held = false;
	}
	onscreen_keyboard_ctrl_latched = false;
	onscreen_keyboard_alt_latched = false;
	onscreen_keyboard_shift_latched = false;
}

static void update_mapped_keyboard_actions(bool enabled) {
	struct keyboard_interface *keyboard = xroar.keyboard_interface;
	if (!keyboard)
		return;
	unsigned next_counts[LIBRETRO_INPUT_ACTION_MAX] = {0};
	if (enabled) {
		for (unsigned i = 0; i < LIBRETRO_INPUT_TARGET_COUNT; ++i) {
			unsigned action = mapped_input_actions[i];
			if (joypad_target_pressed[i] && action < input_action_count &&
			    (input_actions[action].type == LIBRETRO_INPUT_ACTION_UNICODE ||
			     input_actions[action].type == LIBRETRO_INPUT_ACTION_SCANCODE))
				next_counts[action]++;
		}
		if (input_state_cb && controller_device[0] != RETRO_DEVICE_NONE) {
			static const char * const arrow_actions[2][2] = {
				{ "Keyboard: Left", "Keyboard: Right" },
				{ "Keyboard: Up", "Keyboard: Down" },
			};
			for (unsigned stick = 0; stick < LIBRETRO_ANALOG_STICK_COUNT; ++stick) {
				if (analog_stick_targets[stick] != 3)
					continue;
				for (unsigned axis = 0; axis < 2; ++axis) {
					int16_t value = input_state_cb(0, RETRO_DEVICE_ANALOG, stick,
						axis ? RETRO_DEVICE_ID_ANALOG_Y : RETRO_DEVICE_ID_ANALOG_X);
					if (value <= -8192 || value >= 8192) {
						int action = find_input_action(arrow_actions[axis][value > 0]);
						if (action >= 0)
							next_counts[action]++;
					}
				}
			}
		}
	}
	for (unsigned i = 0; i < input_action_count; ++i) {
		if (next_counts[i] == 0 && mapped_key_press_counts[i] != 0) {
			if (input_actions[i].type == LIBRETRO_INPUT_ACTION_UNICODE)
				keyboard_unicode_release(keyboard, input_actions[i].value);
			else if (input_actions[i].type == LIBRETRO_INPUT_ACTION_SCANCODE)
				keyboard_release(keyboard, (int)input_actions[i].value);
		} else if (next_counts[i] != 0 && mapped_key_press_counts[i] == 0) {
			if (input_actions[i].type == LIBRETRO_INPUT_ACTION_UNICODE)
				keyboard_unicode_press(keyboard, input_actions[i].value);
			else if (input_actions[i].type == LIBRETRO_INPUT_ACTION_SCANCODE)
				keyboard_press(keyboard, (int)input_actions[i].value);
		}
		mapped_key_press_counts[i] = next_counts[i];
	}
}

static unsigned onscreen_keyboard_navigation_state(void) {
	unsigned nav = 0;
	if (joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_LEFT])
		nav |= 1u << RETRO_DEVICE_ID_JOYPAD_LEFT;
	if (joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_RIGHT])
		nav |= 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
	if (joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_UP])
		nav |= 1u << RETRO_DEVICE_ID_JOYPAD_UP;
	if (joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_DOWN])
		nav |= 1u << RETRO_DEVICE_ID_JOYPAD_DOWN;
	return nav;
}

static const struct libretro_osk_key *onscreen_keyboard_key_at(unsigned row,
							     unsigned column) {
	if (row >= 5 || column >= 11)
		return NULL;
	if (onscreen_keyboard_symbols_visible && row < 4)
		return &onscreen_keyboard_symbols[row][column];
	return &onscreen_keyboard_keys[row][column];
}

static bool onscreen_keyboard_key_selectable(unsigned row, unsigned column) {
	const struct libretro_osk_key *key = onscreen_keyboard_key_at(row, column);
	return key && (key->unicode || key->value != DSCAN_INVALID);
}

static void onscreen_keyboard_normalize_column(void) {
	if (onscreen_keyboard_key_selectable(onscreen_keyboard_row,
					    onscreen_keyboard_column))
		return;
	unsigned best_column = 0;
	unsigned best_distance = 12;
	for (unsigned column = 0; column < 11; ++column) {
		if (!onscreen_keyboard_key_selectable(onscreen_keyboard_row, column))
			continue;
		unsigned distance = column > onscreen_keyboard_column ?
			column - onscreen_keyboard_column :
			onscreen_keyboard_column - column;
		if (distance < best_distance) {
			best_distance = distance;
			best_column = column;
		}
	}
	onscreen_keyboard_column = best_column;
}

static void onscreen_keyboard_move_horizontal(int direction) {
	for (unsigned offset = 1; offset <= 11; ++offset) {
		unsigned column = direction > 0 ?
			(onscreen_keyboard_column + offset) % 11 :
			(onscreen_keyboard_column + 11 - offset) % 11;
		if (onscreen_keyboard_key_selectable(onscreen_keyboard_row, column)) {
			onscreen_keyboard_column = column;
			return;
		}
	}
}

static void onscreen_keyboard_move_vertical(int direction) {
	onscreen_keyboard_row = direction > 0 ?
		(onscreen_keyboard_row + 1) % 5 : (onscreen_keyboard_row + 4) % 5;
	onscreen_keyboard_normalize_column();
}

static void update_joypad_keys(void) {
	struct keyboard_interface *keyboard = xroar.keyboard_interface;
	++onscreen_keyboard_frame;
	for (unsigned i = 0; i < LIBRETRO_INPUT_TARGET_COUNT; ++i)
		joypad_target_pressed[i] = input_state_cb &&
			controller_device[0] != RETRO_DEVICE_NONE &&
			input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, i) != 0;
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
	if (onscreen_keyboard_shift_held) {
		keyboard_release(keyboard, DSCAN_SHIFT);
		onscreen_keyboard_shift_held = false;
	}
	if (onscreen_keyboard_ctrl_held) {
		keyboard_release(keyboard, DSCAN_CTRL);
		onscreen_keyboard_ctrl_held = false;
	}
	if (onscreen_keyboard_alt_held) {
		keyboard_release(keyboard, DSCAN_ALT);
		onscreen_keyboard_alt_held = false;
	}
	bool toggle_pressed = false;
	for (unsigned i = 0; i < LIBRETRO_INPUT_TARGET_COUNT; ++i) {
		if (joypad_target_pressed[i] && input_target_is_osk_toggle(i)) {
			toggle_pressed = true;
			break;
		}
	}
	bool toggle_just_pressed = toggle_pressed && !onscreen_keyboard_toggle_was_pressed;
	if (toggle_just_pressed) {
		onscreen_keyboard_visible = !onscreen_keyboard_visible;
		if (!onscreen_keyboard_visible) {
			onscreen_keyboard_shift_latched = false;
			onscreen_keyboard_ctrl_latched = false;
			onscreen_keyboard_alt_latched = false;
			memset(onscreen_keyboard_modifier_tap, 0, sizeof(onscreen_keyboard_modifier_tap));
		}
	}
	onscreen_keyboard_toggle_was_pressed = toggle_pressed;
	if (onscreen_keyboard_visible) {
		update_mapped_keyboard_actions(false);
		unsigned nav = onscreen_keyboard_navigation_state();
		if (toggle_just_pressed) {
			onscreen_keyboard_nav_previous = nav;
			onscreen_keyboard_nav_repeat = 0;
			onscreen_keyboard_a_was_pressed =
				joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_A];
			onscreen_keyboard_b_was_pressed =
				joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_B];
			return;
		}
		bool b_pressed = joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_B] &&
			!input_target_is_osk_toggle(RETRO_DEVICE_ID_JOYPAD_B);
		if (b_pressed && !onscreen_keyboard_b_was_pressed) {
			onscreen_keyboard_symbols_visible = !onscreen_keyboard_symbols_visible;
			onscreen_keyboard_normalize_column();
		}
		onscreen_keyboard_b_was_pressed = b_pressed;
		if (nav && nav != onscreen_keyboard_nav_previous) {
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_LEFT)) onscreen_keyboard_move_horizontal(-1);
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT)) onscreen_keyboard_move_horizontal(1);
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_UP)) onscreen_keyboard_move_vertical(-1);
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_DOWN)) onscreen_keyboard_move_vertical(1);
			onscreen_keyboard_nav_repeat = 0;
		} else if (nav && ++onscreen_keyboard_nav_repeat >= 8) {
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_LEFT)) onscreen_keyboard_move_horizontal(-1);
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT)) onscreen_keyboard_move_horizontal(1);
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_UP)) onscreen_keyboard_move_vertical(-1);
			if (nav & (1u << RETRO_DEVICE_ID_JOYPAD_DOWN)) onscreen_keyboard_move_vertical(1);
			onscreen_keyboard_nav_repeat = 4;
		} else if (!nav) {
			onscreen_keyboard_nav_repeat = 0;
		}
		onscreen_keyboard_nav_previous = nav;
		bool a_pressed = joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_A];
		if (a_pressed && !onscreen_keyboard_a_was_pressed) {
			const struct libretro_osk_key *key = onscreen_keyboard_key_at(
				onscreen_keyboard_row, onscreen_keyboard_column);
			if ((!key->unicode && key->value == DSCAN_INVALID) ||
			    (key->unicode &&
			    keyboard->keymap.unicode_to_dkey[key->value].dk_key == DSCAN_INVALID &&
			    keyboard->keymap.unicode_to_dkey[key->value].dk_mod == 0)) {
				onscreen_keyboard_a_was_pressed = a_pressed;
				return;
			}
			if (!key->unicode && (key->value == DSCAN_SHIFT ||
					      key->value == DSCAN_CTRL ||
					      key->value == DSCAN_ALT)) {
				unsigned modifier = key->value == DSCAN_SHIFT ? 0 :
					key->value == DSCAN_CTRL ? 1 : 2;
				bool *latched = modifier == 0 ? &onscreen_keyboard_shift_latched :
					modifier == 1 ? &onscreen_keyboard_ctrl_latched :
					&onscreen_keyboard_alt_latched;
				if (onscreen_keyboard_modifier_tap[modifier] &&
				    onscreen_keyboard_frame - onscreen_keyboard_modifier_tap[modifier] <= 20) {
					*latched = false;
					keyboard_press(keyboard, (int)key->value);
					onscreen_keyboard_held_key = key->value;
					onscreen_keyboard_held_unicode = false;
					onscreen_keyboard_key_held = true;
					onscreen_keyboard_modifier_tap[modifier] = 0;
				} else {
					*latched = !*latched;
					onscreen_keyboard_modifier_tap[modifier] = onscreen_keyboard_frame;
				}
			} else {
				unsigned value = key->value;
				bool unicode = key->unicode;
				if (onscreen_keyboard_shift_latched &&
				    (!unicode || keyboard->keymap.unicode_to_dkey[value].dk_key != DSCAN_INVALID)) {
					if (unicode) {
						value = keyboard->keymap.unicode_to_dkey[value].dk_key;
						unicode = false;
					}
					keyboard_press(keyboard, DSCAN_SHIFT);
					onscreen_keyboard_shift_held = true;
					onscreen_keyboard_shift_latched = false;
					onscreen_keyboard_modifier_tap[0] = 0;
				}
				if (onscreen_keyboard_ctrl_latched) {
					keyboard_press(keyboard, DSCAN_CTRL);
					onscreen_keyboard_ctrl_held = true;
					onscreen_keyboard_ctrl_latched = false;
					onscreen_keyboard_modifier_tap[1] = 0;
				}
				if (onscreen_keyboard_alt_latched) {
					keyboard_press(keyboard, DSCAN_ALT);
					onscreen_keyboard_alt_held = true;
					onscreen_keyboard_alt_latched = false;
					onscreen_keyboard_modifier_tap[2] = 0;
				}
				onscreen_keyboard_shift_latched = false;
				if (unicode)
					keyboard_unicode_press(keyboard, value);
				else
					keyboard_press(keyboard, (int)value);
				onscreen_keyboard_held_key = value;
				onscreen_keyboard_held_unicode = unicode;
				onscreen_keyboard_key_held = true;
			}
		}
		onscreen_keyboard_a_was_pressed = a_pressed;
		return;
	}
	onscreen_keyboard_nav_previous = 0;
	onscreen_keyboard_a_was_pressed = joypad_target_pressed[RETRO_DEVICE_ID_JOYPAD_A];
	update_mapped_keyboard_actions(true);
}

static bool joystick_action_pressed(unsigned action) {
	if (onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick)
		return false;
	for (unsigned i = 0; i < LIBRETRO_INPUT_TARGET_COUNT; ++i) {
		unsigned mapped_action = mapped_input_actions[i];
		if (joypad_target_pressed[i] && mapped_action < input_action_count &&
		    input_actions[mapped_action].type == LIBRETRO_INPUT_ACTION_JOYSTICK &&
		    input_actions[mapped_action].value == action)
			return true;
	}
	return false;
}

static bool joystick_port_has_remapped_input(unsigned port) {
	unsigned first_action = port == 0 ? LIBRETRO_JOYSTICK_1_UP :
		LIBRETRO_JOYSTICK_2_UP;
	unsigned last_action = port == 0 ? LIBRETRO_JOYSTICK_1_FIRE_2 :
		LIBRETRO_JOYSTICK_2_FIRE_2;
	for (unsigned i = 0; i < LIBRETRO_INPUT_TARGET_COUNT; ++i) {
		unsigned action = mapped_input_actions[i];
		if (action < input_action_count &&
		    input_actions[action].type == LIBRETRO_INPUT_ACTION_JOYSTICK &&
		    input_actions[action].value >= first_action &&
		    input_actions[action].value <= last_action)
			return true;
	}
	return false;
}

static bool analog_stick_routes_to(unsigned port) {
	for (unsigned i = 0; i < LIBRETRO_ANALOG_STICK_COUNT; ++i) {
		if (controller_device[0] != RETRO_DEVICE_NONE &&
		    analog_stick_targets[i] == port + 1)
			return true;
	}
	return port == 1 && controller_device[1] != RETRO_DEVICE_NONE;
}

static int16_t analog_stick_axis(unsigned input_port, unsigned stick, unsigned axis) {
	unsigned index = stick == 0 ? RETRO_DEVICE_INDEX_ANALOG_LEFT :
		RETRO_DEVICE_INDEX_ANALOG_RIGHT;
	return input_state_cb(input_port, RETRO_DEVICE_ANALOG, index,
			      axis ? RETRO_DEVICE_ID_ANALOG_Y : RETRO_DEVICE_ID_ANALOG_X);
}

static int32_t absolute_axis_value(int16_t value) {
	return value < 0 ? -(int32_t)value : value;
}

static int16_t joystick_axis_state(unsigned port, unsigned axis) {
	if (!input_state_cb ||
	    (controller_device[port] == RETRO_DEVICE_NONE &&
	     !joystick_port_has_remapped_input(port) &&
	     !analog_stick_routes_to(port)) ||
	    (port == 0 && (onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick)))
		return 0;
	int16_t value = 0;
	if (controller_device[0] != RETRO_DEVICE_NONE &&
	    !onscreen_keyboard_visible && !onscreen_keyboard_suppress_joystick) {
		for (unsigned stick = 0; stick < LIBRETRO_ANALOG_STICK_COUNT; ++stick) {
			if (analog_stick_targets[stick] != port + 1)
				continue;
			int16_t candidate = analog_stick_axis(0, stick, axis);
			if (absolute_axis_value(candidate) > absolute_axis_value(value))
				value = candidate;
		}
	}
	if (port == 1 && controller_device[1] != RETRO_DEVICE_NONE) {
		int16_t candidate = analog_stick_axis(1, 0, axis);
		if (absolute_axis_value(candidate) > absolute_axis_value(value))
			value = candidate;
	}
	if (value > -8192 && value < 8192) {
		value = 0;
		if (port == 0) {
			if (joystick_action_pressed(axis ? LIBRETRO_JOYSTICK_1_UP :
						    LIBRETRO_JOYSTICK_1_LEFT))
				value = INT16_MIN;
			if (joystick_action_pressed(axis ? LIBRETRO_JOYSTICK_1_DOWN :
						    LIBRETRO_JOYSTICK_1_RIGHT))
				value = INT16_MAX;
		} else {
			unsigned negative_action = axis ? LIBRETRO_JOYSTICK_2_UP :
				LIBRETRO_JOYSTICK_2_LEFT;
			unsigned positive_action = axis ? LIBRETRO_JOYSTICK_2_DOWN :
				LIBRETRO_JOYSTICK_2_RIGHT;
			if (joystick_action_pressed(negative_action) ||
			    (controller_device[port] != RETRO_DEVICE_NONE &&
			     input_state_cb(port, RETRO_DEVICE_JOYPAD, 0,
					    axis ? RETRO_DEVICE_ID_JOYPAD_UP :
					    RETRO_DEVICE_ID_JOYPAD_LEFT)))
				value = INT16_MIN;
			if (joystick_action_pressed(positive_action) ||
			    (controller_device[port] != RETRO_DEVICE_NONE &&
			     input_state_cb(port, RETRO_DEVICE_JOYPAD, 0,
					    axis ? RETRO_DEVICE_ID_JOYPAD_DOWN :
					    RETRO_DEVICE_ID_JOYPAD_RIGHT)))
				value = INT16_MAX;
		}
	}
	return value;
}

static void update_paddle_controls(void) {
	if (!paddle_controls_enabled || !input_state_cb)
		return;
	for (unsigned port = 0; port < JOYSTICK_NUM_PORTS; ++port) {
		if (port == 0 && (onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick))
			continue;
		bool left = joystick_action_pressed(port == 0 ? LIBRETRO_JOYSTICK_1_LEFT : LIBRETRO_JOYSTICK_2_LEFT);
		bool right = joystick_action_pressed(port == 0 ? LIBRETRO_JOYSTICK_1_RIGHT : LIBRETRO_JOYSTICK_2_RIGHT);
		if (port == 1 && controller_device[port] != RETRO_DEVICE_NONE) {
			left |= input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT) != 0;
			right |= input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT) != 0;
		}
		int16_t analog_x = 0;
		if (controller_device[0] != RETRO_DEVICE_NONE &&
		    !onscreen_keyboard_visible && !onscreen_keyboard_suppress_joystick) {
			for (unsigned stick = 0; stick < LIBRETRO_ANALOG_STICK_COUNT; ++stick) {
				if (analog_stick_targets[stick] != port + 1)
					continue;
				int16_t candidate = analog_stick_axis(0, stick, 0);
				if (absolute_axis_value(candidate) > absolute_axis_value(analog_x))
					analog_x = candidate;
			}
		}
		if (port == 1 && controller_device[1] != RETRO_DEVICE_NONE) {
			int16_t candidate = analog_stick_axis(1, 0, 0);
			if (absolute_axis_value(candidate) > absolute_axis_value(analog_x))
				analog_x = candidate;
		}
		int32_t magnitude = analog_x < 0 ? -(int32_t)analog_x : analog_x;
		int32_t delta;
		const int32_t deadzone = 3277;
		if (magnitude > deadzone) {
			int32_t travel = magnitude - deadzone;
			int32_t range = 32768 - deadzone;
			/* Blend linear and quadratic responses for finer control near center. */
			int32_t curved_travel = (travel + travel * travel / range) / 2;
			int32_t analog_speed = curved_travel * paddle_control_speed * 5 /
				(range * 4);
			delta = analog_x < 0 ? -analog_speed : analog_speed;
		} else {
			int32_t direction = (int32_t)right - (int32_t)left;
			delta = direction * paddle_control_speed;
		}
		paddle_control_position[port] += delta;
		if (paddle_control_position[port] > INT16_MAX)
			paddle_control_position[port] = INT16_MAX;
		else if (paddle_control_position[port] < INT16_MIN)
			paddle_control_position[port] = INT16_MIN;
	}
}

static struct joystick_control *joystick_control_new(char *spec,
						     unsigned control, bool button);
static int joystick_read(void *sptr);
static void joystick_control_free(void *sptr);
static struct joystick_control *joystick_configure_axis(char *spec, unsigned axis);
static struct joystick_control *joystick_configure_button(char *spec, unsigned button);

static struct joystick_submodule libretro_joystick_submodule = {
	.name = "libretro",
	.configure_axis = joystick_configure_axis,
	.configure_button = joystick_configure_button,
};
static struct joystick_submodule *libretro_joystick_submodule_list[] = {
	&libretro_joystick_submodule,
	NULL,
};
static struct joystick_module libretro_joystick_module = {
	.common = { .name = "libretro", .description = "Libretro joypad input" },
	.submodule_list = libretro_joystick_submodule_list,
};
static struct joystick_module * const joystick_modules[] = {
	&libretro_joystick_module,
	NULL,
};

static struct joystick_control *joystick_control_new(char *spec,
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
	control_state->public.read = DELEGATE_AS0(int, joystick_read, control_state);
	control_state->public.free = DELEGATE_AS0(void, joystick_control_free, control_state);
	return &control_state->public;
}

static struct joystick_control *joystick_configure_axis(char *spec, unsigned axis) {
	return joystick_control_new(spec, axis, false);
}

static struct joystick_control *joystick_configure_button(char *spec, unsigned button) {
	return joystick_control_new(spec, button, true);
}

static int joystick_read(void *sptr) {
	struct libretro_joystick_control *control = sptr;
	if (paddle_controls_enabled && !control->button &&
	    control->control == 0) {
		if (control->port == 0 && (onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick))
			return 32768;
		return paddle_control_position[control->port] + 32768;
	}
	if (!input_state_cb ||
	    (controller_device[control->port] == RETRO_DEVICE_NONE &&
	     !joystick_port_has_remapped_input(control->port)) ||
	    (control->port == 0 && (onscreen_keyboard_visible || onscreen_keyboard_suppress_joystick)))
		return control->button ? 0 : 32768;
	if (control->button) {
		if (control->port == 0) {
			unsigned action = control->control ? LIBRETRO_JOYSTICK_1_FIRE_2 :
				LIBRETRO_JOYSTICK_1_FIRE;
			return joystick_action_pressed(action);
		}
		unsigned action = control->control ? LIBRETRO_JOYSTICK_2_FIRE_2 :
			LIBRETRO_JOYSTICK_2_FIRE;
		unsigned id = control->control ? RETRO_DEVICE_ID_JOYPAD_B :
			RETRO_DEVICE_ID_JOYPAD_A;
		return joystick_action_pressed(action) ||
			input_state_cb(control->port, RETRO_DEVICE_JOYPAD, 0, id) != 0;
	}
	return (int)joystick_axis_state(control->port, control->control) + 32768;
}

static void joystick_control_free(void *sptr) {
	free(sptr);
}

struct joystick_module * const *libretro_input_joystick_modules(void) {
	return joystick_modules;
}

void libretro_input_run(void) {
	if (input_poll_cb)
		input_poll_cb();
	update_joypad_keys();
	update_paddle_controls();
	update_fast_forward();
}

static uint8_t osk_glyph(char c, unsigned row) {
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
	case '!': { static const uint8_t g[5] = {2,2,2,0,2}; return g[row]; }
	case '"': { static const uint8_t g[5] = {5,5,0,0,0}; return g[row]; }
	case '#': { static const uint8_t g[5] = {5,7,5,7,5}; return g[row]; }
	case '$': { static const uint8_t g[5] = {3,6,2,3,6}; return g[row]; }
	case '%': { static const uint8_t g[5] = {5,1,2,4,5}; return g[row]; }
	case '&': { static const uint8_t g[5] = {2,5,2,5,3}; return g[row]; }
	case '\'': { static const uint8_t g[5] = {2,2,0,0,0}; return g[row]; }
	case '(': { static const uint8_t g[5] = {1,2,2,2,1}; return g[row]; }
	case ')': { static const uint8_t g[5] = {4,2,2,2,4}; return g[row]; }
	case '*': { static const uint8_t g[5] = {0,5,2,5,0}; return g[row]; }
	case '+': { static const uint8_t g[5] = {0,2,7,2,0}; return g[row]; }
	case '-': { static const uint8_t g[5] = {0,0,7,0,0}; return g[row]; }
	case ':': { static const uint8_t g[5] = {0,2,0,2,0}; return g[row]; }
	case '<': { static const uint8_t g[5] = {1,2,4,2,1}; return g[row]; }
	case '=': { static const uint8_t g[5] = {0,7,0,7,0}; return g[row]; }
	case '>': { static const uint8_t g[5] = {4,2,1,2,4}; return g[row]; }
	case '?': { static const uint8_t g[5] = {6,1,2,0,2}; return g[row]; }
	case '@': { static const uint8_t g[5] = {7,5,7,4,7}; return g[row]; }
	case '[': { static const uint8_t g[5] = {3,2,2,2,3}; return g[row]; }
	case '\\': { static const uint8_t g[5] = {4,4,2,1,1}; return g[row]; }
	case ']': { static const uint8_t g[5] = {6,2,2,2,6}; return g[row]; }
	case '^': { static const uint8_t g[5] = {2,5,0,0,0}; return g[row]; }
	case '_': { static const uint8_t g[5] = {0,0,0,0,7}; return g[row]; }
	case '`': { static const uint8_t g[5] = {4,2,0,0,0}; return g[row]; }
	case '{': { static const uint8_t g[5] = {1,2,6,2,1}; return g[row]; }
	case '|': { static const uint8_t g[5] = {2,2,2,2,2}; return g[row]; }
	case '}': { static const uint8_t g[5] = {4,2,3,2,4}; return g[row]; }
	case '~': { static const uint8_t g[5] = {0,3,6,0,0}; return g[row]; }
	case ';': { static const uint8_t g[5] = {0,2,0,2,4}; return g[row]; }
	case ',': { static const uint8_t g[5] = {0,0,0,2,4}; return g[row]; }
	case '.': { static const uint8_t g[5] = {0,0,0,0,2}; return g[row]; }
	case '/': { static const uint8_t g[5] = {1,1,2,4,4}; return g[row]; }
	default: return 0;
	}
}

static void osk_fill(uint32_t *frame, unsigned width, unsigned height,
		     unsigned x, unsigned y, unsigned fill_width, unsigned fill_height,
		     uint32_t colour) {
	if (x >= width || y >= height)
		return;
	if (fill_width > width - x)
		fill_width = width - x;
	if (fill_height > height - y)
		fill_height = height - y;
	for (unsigned row = 0; row < fill_height; ++row) {
		uint32_t *pixels = frame + (y + row) * width + x;
		for (unsigned col = 0; col < fill_width; ++col)
			pixels[col] = colour;
	}
}

static void osk_text(uint32_t *frame, unsigned width, unsigned height,
		     unsigned x, unsigned y, const char *text, uint32_t colour) {
	for (; *text; ++text, x += 8) {
		char c = *text;
		if (c >= 'a' && c <= 'z')
			c -= 'a' - 'A';
		for (unsigned row = 0; row < 5; ++row) {
			uint8_t bits = osk_glyph(c, row);
			for (unsigned col = 0; col < 3; ++col) {
				if (bits & (1 << (2 - col)))
					osk_fill(frame, width, height, x + col * 2, y + row * 2,
						 2, 2, colour);
			}
		}
	}
}

void libretro_input_draw_overlay(uint32_t *frame, unsigned width, unsigned height) {
	if (!onscreen_keyboard_visible || width < 180 || height < 180)
		return;
	enum { margin = 6, gap = 2, tile_height = 22,
	       overlay_max_height = 25 + 5 * tile_height + 4 * gap + 2 * margin };
	unsigned tile_width = (width - 2 * margin - 10 * gap) / 11;
	if (tile_width < 10)
		return;
	unsigned panel_height = 25 + 5 * tile_height + 4 * gap + margin;
	unsigned panel_y = height > panel_height + margin ? height - panel_height - margin : 0;
	unsigned overlay_height = panel_height + margin;
	if (overlay_height > height - panel_y)
		overlay_height = height - panel_y;
	uint32_t *destination = frame;
	unsigned destination_y = panel_y;
	/* Draw the complete keyboard first so overlapping elements have the same opacity. */
	static uint32_t overlay[LIBRETRO_VIDEO_MAX_WIDTH * overlay_max_height];
	static struct {
		bool valid;
		unsigned width, height, row, column;
		bool symbols, shift, has_keyboard;
		struct dkey_chord character_map[DKBD_U_TABLE_SIZE];
	} cache;
	bool blend = onscreen_keyboard_opacity < 100 && width <= LIBRETRO_VIDEO_MAX_WIDTH;
	struct keyboard_interface *keyboard = xroar.keyboard_interface;
	bool redraw = !blend || !cache.valid || cache.width != width ||
		cache.height != overlay_height || cache.row != onscreen_keyboard_row ||
		cache.column != onscreen_keyboard_column ||
		cache.symbols != onscreen_keyboard_symbols_visible ||
		cache.shift != onscreen_keyboard_shift_latched ||
		cache.has_keyboard != (keyboard != NULL) ||
		(keyboard && memcmp(cache.character_map, keyboard->keymap.unicode_to_dkey,
				    sizeof(cache.character_map)) != 0);
	if (blend) {
		frame = overlay;
		height = overlay_height;
		panel_y = 0;
	}
	if (redraw) {
		osk_fill(frame, width, height, 0, panel_y, width, panel_height + margin, 0xff101820);
		osk_text(frame, width, height, margin + 3, panel_y + 7,
			 onscreen_keyboard_symbols_visible ? "A TYPE B LETTERS" : "A TYPE B SYMBOLS", 0xffffffff);
		unsigned grid_y = panel_y + 24;
		for (unsigned row = 0; row < 5; ++row) {
			for (unsigned col = 0; col < 11; ++col) {
				const struct libretro_osk_key *key = onscreen_keyboard_key_at(row, col);
				if (!key || (!key->unicode && key->value == DSCAN_INVALID))
					continue;
				unsigned x = margin + col * (tile_width + gap);
				unsigned key_width = row == 4 && col == 5 ?
					3 * tile_width + 2 * gap : tile_width;
				unsigned y = grid_y + row * (tile_height + gap);
				bool selected = row == onscreen_keyboard_row && col == onscreen_keyboard_column;
				bool latched = !key->unicode &&
					((key->value == DSCAN_SHIFT && onscreen_keyboard_shift_latched) ||
					 (key->value == DSCAN_CTRL && onscreen_keyboard_ctrl_latched) ||
					 (key->value == DSCAN_ALT && onscreen_keyboard_alt_latched));
				osk_fill(frame, width, height, x, y, key_width, tile_height,
					 latched ? 0xff308060 : selected ? 0xffd08030 : 0xff304050);
				osk_fill(frame, width, height, x, y, key_width, 1, 0xff90a0b0);
				osk_fill(frame, width, height, x, y + tile_height - 1, key_width, 1,
					 0xff080c10);
				bool unavailable = key->unicode && xroar.keyboard_interface &&
					xroar.keyboard_interface->keymap.unicode_to_dkey[key->value].dk_key == DSCAN_INVALID &&
					xroar.keyboard_interface->keymap.unicode_to_dkey[key->value].dk_mod == 0;
				char character_label[2] = { (char)key->value, '\0' };
				const char *label = key->label ? key->label : character_label;
				unsigned label_width = (unsigned)strlen(label) * 8 - 2;
				unsigned label_x = x + (key_width > label_width ?
					(key_width - label_width) / 2 : 1);
				osk_text(frame, width, height, label_x, y + (tile_height - 10) / 2,
					 label, unavailable ? 0xff788088 : 0xffffffff);
			}
		}
		if (blend) {
			cache.valid = true;
			cache.width = width;
			cache.height = overlay_height;
			cache.row = onscreen_keyboard_row;
			cache.column = onscreen_keyboard_column;
			cache.symbols = onscreen_keyboard_symbols_visible;
			cache.shift = onscreen_keyboard_shift_latched;
			cache.has_keyboard = keyboard != NULL;
			if (keyboard)
				memcpy(cache.character_map, keyboard->keymap.unicode_to_dkey,
				       sizeof(cache.character_map));
		}
	}
	if (blend) {
		unsigned alpha = onscreen_keyboard_opacity;
		for (unsigned y = 0; y < overlay_height; ++y) {
			uint32_t *dst = destination + (destination_y + y) * width;
			const uint32_t *src = overlay + y * width;
			libretro_osk_blend(dst, src, width, alpha);
		}
	}
}
