/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns keyboard, joypad, paddle controls, and the on-screen keyboard. */
#include <stdlib.h>
#include <string.h>

#include "libretro_internal.h"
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

enum {
	LIBRETRO_KEY_NONE,
	LIBRETRO_KEY_UNICODE,
	LIBRETRO_KEY_SCANCODE,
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

static retro_environment_t environ_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static struct libretro_key_state keyboard_key_state[512];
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
static unsigned controller_device[JOYSTICK_NUM_PORTS] = {
	RETRO_DEVICE_JOYPAD, RETRO_DEVICE_JOYPAD
};
static bool active;
static bool paddle_controls_enabled;
static int32_t paddle_control_position;
static int32_t paddle_control_speed = 1024;
static bool onscreen_keyboard_visible;
static bool onscreen_keyboard_select_was_pressed;
static bool onscreen_keyboard_a_was_pressed;
static bool onscreen_keyboard_key_held;
static bool onscreen_keyboard_suppress_joystick;
static unsigned onscreen_keyboard_row;
static unsigned onscreen_keyboard_column;
static unsigned onscreen_keyboard_nav_repeat;
static unsigned onscreen_keyboard_nav_previous;
static unsigned onscreen_keyboard_held_key;
static bool onscreen_keyboard_held_unicode;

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
		paddle_control_position = 0;
		onscreen_keyboard_visible = false;
		onscreen_keyboard_select_was_pressed = false;
		onscreen_keyboard_a_was_pressed = false;
		onscreen_keyboard_nav_previous = 0;
	}
}

void libretro_input_set_controller_port_device(unsigned port, unsigned device) {
	if (port < JOYSTICK_NUM_PORTS)
		controller_device[port] = device;
}

void libretro_input_init(void) {
	if (!environ_cb)
		return;
	struct retro_keyboard_callback keyboard_callback = {
		.callback = libretro_keyboard_event,
	};
	(void)environ_cb(RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK, &keyboard_callback);
	(void)environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS,
			 (void *)input_descriptors);
}

void libretro_input_read_options(void) {
	libretro_options_read_paddle(&paddle_controls_enabled, &paddle_control_speed);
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

static void update_joypad_keys(void) {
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

static int16_t joystick_axis_state(unsigned port, unsigned axis) {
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

static void update_paddle_controls(void) {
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
	if (!onscreen_keyboard_visible || width < 180 || height < 150)
		return;
	const unsigned margin = 6, gap = 2, tile_height = 29;
	unsigned tile_width = (width - 2 * margin - 9 * gap) / 10;
	if (tile_width < 10)
		return;
	unsigned panel_height = 25 + 5 * tile_height + 4 * gap + margin;
	unsigned panel_y = height > panel_height + margin ? height - panel_height - margin : 0;
	osk_fill(frame, width, height, 0, panel_y, width, panel_height + margin, 0xff101820);
	osk_text(frame, width, height, margin + 3, panel_y + 7,
		 "D PAD MOVE A TYPE B CLOSE", 0xffffffff);
	unsigned grid_y = panel_y + 24;
	for (unsigned row = 0; row < 5; ++row) {
		for (unsigned col = 0; col < 10; ++col) {
			unsigned x = margin + col * (tile_width + gap);
			unsigned y = grid_y + row * (tile_height + gap);
			bool selected = row == onscreen_keyboard_row && col == onscreen_keyboard_column;
			osk_fill(frame, width, height, x, y, tile_width, tile_height,
				 selected ? 0xffd08030 : 0xff304050);
			osk_fill(frame, width, height, x, y, tile_width, 1, 0xff90a0b0);
			osk_fill(frame, width, height, x, y + tile_height - 1, tile_width, 1,
				 0xff080c10);
			const struct libretro_osk_key *key = &onscreen_keyboard_keys[row][col];
			char character_label[2] = { (char)key->value, '\0' };
			const char *label = key->unicode ? character_label : key->label;
			unsigned label_width = (unsigned)strlen(label) * 8 - 2;
			unsigned label_x = x + (tile_width > label_width ?
				(tile_width - label_width) / 2 : 1);
			osk_text(frame, width, height, label_x, y + (tile_height - 10) / 2,
				 label, 0xffffffff);
		}
	}
}
