/* Minimal libretro frontend for XRoar.
 *
 * This file is intended to be linked with XRoar's core sources, excluding
 * main_unix.c.  It currently leaves input mapping for later.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <libretro.h>

#include "xroar/src/ao.h"
#include "xroar/src/events.h"
#include "xroar/src/messenger.h"
#include "xroar/src/module.h"
#include "xroar/src/joystick.h"
#include "xroar/src/sound.h"
#include "xroar/src/ui.h"
#include "xroar/src/vo.h"
#include "xroar/src/vo_render.h"
#include "xroar/src/xroar.h"

static retro_video_refresh_t video_cb;
static retro_audio_sample_t audio_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static retro_environment_t environ_cb;

#define AUDIO_RATE 44100
#define AUDIO_CHANNELS 2
#define AUDIO_BLOCK_FRAMES 1024
#define AUDIO_QUEUE_FRAMES 16384
#define AUDIO_FRAME_FRAMES 882
#define VIDEO_MAX_WIDTH 736
#define VIDEO_MAX_HEIGHT 552
#define VIDEO_VIEWPORT_WIDTH 800
#define VIDEO_VIEWPORT_HEIGHT 300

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
static void libretro_joystick_control_free(void *sptr);
static struct joystick_control *libretro_joystick_configure_axis(char *spec, unsigned axis);
static struct joystick_control *libretro_joystick_configure_button(char *spec, unsigned button);

static struct joystick_submodule libretro_joystick_submodule = {
	.name = "libretro",
	.configure_axis = libretro_joystick_configure_axis,
	.configure_button = libretro_joystick_configure_button,
};
static struct joystick_submodule * const libretro_joystick_submodule_list[] = {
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
	if (!input_state_cb || controller_device[port] == RETRO_DEVICE_NONE)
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

static int libretro_joystick_read(void *sptr) {
	struct libretro_joystick_control *control = sptr;
	if (!input_state_cb || controller_device[control->port] == RETRO_DEVICE_NONE)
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

void retro_set_environment(retro_environment_t cb) { environ_cb = cb; }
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
		struct retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
		(void)environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format);
	}
}

void retro_deinit(void) {
	if (initialized) {
		xroar_shutdown();
		initialized = false;
		active_audio = NULL;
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

bool retro_load_game(const struct retro_game_info *game) {
	if (initialized)
		retro_deinit();
	if (!game || !game->path)
		return false;
	ui_module_list = libretro_ui_module_list;

	const char *system_dir = NULL;
	if (environ_cb)
		(void)environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_dir);

	char *argv[32];
	int argc = 0;
	argv[argc++] = "xroar-libretro";
	argv[argc++] = "-no-c";
	argv[argc++] = "-ui";
	argv[argc++] = "libretro";
	argv[argc++] = "-ao";
	argv[argc++] = "libretro";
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
	xroar_run(EVENT_MS(20));
	libretro_video_update_geometry();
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

size_t retro_serialize_size(void) { return 0; }
bool retro_serialize(void *data, size_t size) { (void)data; (void)size; return false; }
bool retro_unserialize(const void *data, size_t size) { (void)data; (void)size; return false; }
void retro_cheat_reset(void) { }
void retro_cheat_set(unsigned index, bool enabled, const char *code) {
	(void)index;
	(void)enabled;
	(void)code;
}
unsigned retro_get_region(void) { return RETRO_REGION_PAL; }
void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
