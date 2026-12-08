/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns frontend core-option definitions, registration, and lookup. */
#include <stdio.h>
#include <string.h>

#include "libretro_internal.h"

#define CORE_BASE_OPTION_COUNT 10
#define CORE_OPTION_COUNT (CORE_BASE_OPTION_COUNT + LIBRETRO_INPUT_TARGET_COUNT + \
			   LIBRETRO_ANALOG_STICK_COUNT)
#define TUNING_VALUE_COUNT 21
#define HUE_VALUE_COUNT 72
#define LEGACY_OPTION_BUFFER_SIZE 4096

static retro_environment_t environ_cb;

static struct retro_core_option_v2_category core_option_categories[] = {
	{ "controls", "Controls", "Configure how RetroPad inputs control the emulated machine." },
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
#define INPUT_OPTION(button, label, default_action) \
	{ \
		.key = "xroar_input_" #button, \
		.desc = "RetroPad " label, \
		.desc_categorized = label, \
		.info = "Selects an emulated keyboard key, joystick action, or on-screen keyboard toggle.", \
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
	INPUT_OPTION(l, "L1 Action", "Disabled")
	INPUT_OPTION(l2, "L2 Action", "Disabled")
	INPUT_OPTION(l3, "L3 Action", "Disabled")
	INPUT_OPTION(r, "R1 Action", "Disabled")
	INPUT_OPTION(r2, "R2 Action", "Disabled")
	INPUT_OPTION(r3, "R3 Action", "Disabled")
	{
		.key = "xroar_left_stick",
		.desc = "Left Stick",
		.info = "Routes left-stick analog input to an emulated joystick.",
		.category_key = "controls",
		.default_value = "Joystick 1 (analog)",
	},
	{
		.key = "xroar_right_stick",
		.desc = "Right Stick",
		.info = "Routes right-stick analog input to an emulated joystick.",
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
static const struct retro_core_option_value paddle_controls_option_values[] = {
	{ "Off", NULL }, { "On", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value paddle_speed_option_values[] = {
	{ "Normal", NULL }, { "Slow", NULL }, { "Fast", NULL }, { NULL, NULL },
};
static const struct retro_core_option_value analog_stick_option_values[] = {
	{ "Joystick 1 (analog)", NULL },
	{ "Joystick 2 (analog)", NULL },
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

void libretro_options_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	register_core_options();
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
