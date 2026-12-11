/* SPDX-License-Identifier: GPL-3.0-only */
/* Owns libretro video rendering, geometry, and picture controls. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libretro_internal.h"
#include "video_copy.h"
#include "src/machine.h"
#include "src/messenger.h"
#include "src/vo.h"
#include "src/vo_render.h"
#include "src/xroar.h"

#define VIDEO_VIEWPORT_WIDTH 800
#define VIDEO_VIEWPORT_HEIGHT 300

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static uint32_t frame[LIBRETRO_VIDEO_MAX_WIDTH * LIBRETRO_VIDEO_MAX_HEIGHT];
static uint32_t render_buffer[VIDEO_VIEWPORT_WIDTH * VIDEO_VIEWPORT_HEIGHT];
static unsigned video_width = 640;
static unsigned video_height = 480;
static unsigned reported_geometry_width = 640;
static unsigned reported_geometry_height = 480;
static unsigned video_frame_rate = 50;
static bool frame_rate_update_pending;
static bool video_options_initialized;
static bool tv_input_initialized;
static bool unsupported_rgb_warning;
static bool video_frame_rendered;
static int default_tv_input;
static int applied_tv_input;
static int applied_composite_renderer;
static int applied_picture_area;
static int applied_brightness;
static int applied_contrast;
static int applied_saturation;
static int applied_hue;
static int default_cmp_fs, default_cmp_fsc, default_cmp_system;
static int applied_cmp_fs, applied_cmp_fsc, applied_cmp_system, applied_colour_killer;

static void *libretro_ui_new(void *cfg);
static void libretro_ui_free(void *sptr);
static void libretro_vo_free(void *sptr);
static void libretro_video_set_viewport(void *sptr, int width, int height);
static void libretro_video_draw(void *sptr);

static void libretro_video_notify_native_frame_rate(void *sptr, bool is_60hz) {
	(void)sptr;
	unsigned frame_rate = is_60hz ? 60 : 50;
	if (video_frame_rate == frame_rate)
		return;
	video_frame_rate = frame_rate;
	frame_rate_update_pending = true;
}

static struct ui_module libretro_ui_module = {
	.common = {
		.name = "libretro",
		.description = "Libretro video output",
		.new = libretro_ui_new,
	},
};
static struct ui_module * const ui_modules[] = {
	&libretro_ui_module,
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
	renderer->notify_native_frame_rate = DELEGATE_AS1(
		void, bool, libretro_video_notify_native_frame_rate, renderer);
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
	    source_width > LIBRETRO_VIDEO_MAX_WIDTH ||
	    source_height > LIBRETRO_VIDEO_MAX_HEIGHT / 2)
		return;
	video_frame_rendered = true;
	video_width = source_width;
	video_height = source_height * 2;
	if (source_width <= VIDEO_VIEWPORT_WIDTH &&
	    source_height <= VIDEO_VIEWPORT_HEIGHT) {
		libretro_video_copy_scanlines(frame, render_buffer,
					      source_width, source_height);
		return;
	}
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

static void update_geometry(void) {
	if (!environ_cb || (video_width == reported_geometry_width &&
			    video_height == reported_geometry_height))
		return;
	struct retro_game_geometry geometry = {
		.base_width = video_width,
		.base_height = video_height,
		.max_width = LIBRETRO_VIDEO_MAX_WIDTH,
		.max_height = LIBRETRO_VIDEO_MAX_HEIGHT,
		.aspect_ratio = 4.0f / 3.0f,
	};
	(void)environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry);
	reported_geometry_width = video_width;
	reported_geometry_height = video_height;
}

static int numeric_option(const char *key, int default_value, int minimum, int maximum) {
	const char *value = libretro_options_get(key);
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

static int composite_renderer_option(void) {
	const char *value = libretro_options_get("xroar_composite_renderer");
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

static int picture_area_option(void) {
	const char *value = libretro_options_get("xroar_picture_area");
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

static bool is_coco3(void) {
	return xroar.machine_config && xroar.machine_config->architecture &&
		strcmp(xroar.machine_config->architecture, "coco3") == 0;
}

void libretro_video_apply_options(void) {
	if (!xroar.machine_config)
		return;
	int tv_input = default_tv_input;
	const char *tv_input_option = libretro_options_get("xroar_tv_input");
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
	if (tv_input == TV_INPUT_RGB && !is_coco3()) {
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

	int composite_renderer = composite_renderer_option();
	if (!video_options_initialized ||
	    composite_renderer != applied_composite_renderer) {
		ui_update_state(-1, ui_tag_ccr, composite_renderer, NULL);
		applied_composite_renderer = composite_renderer;
	}

	const char *system = libretro_options_get("xroar_composite_system");
	int cmp_system = default_cmp_system;
	if (system && strcmp(system, "PAL-I") == 0) cmp_system = VO_RENDER_SYSTEM_PAL_I;
	else if (system && strcmp(system, "PAL-M") == 0) cmp_system = VO_RENDER_SYSTEM_PAL_M;
	else if (system && strcmp(system, "NTSC") == 0) cmp_system = VO_RENDER_SYSTEM_NTSC;
	if (!video_options_initialized || cmp_system != applied_cmp_system) {
		ui_update_state(-1, ui_tag_cmp_system, cmp_system, NULL);
		applied_cmp_system = cmp_system;
	}

	const char *sample = libretro_options_get("xroar_composite_sample_rate");
	int cmp_fs = default_cmp_fs;
	if (sample && strcmp(sample, "14.31818 MHz") == 0) cmp_fs = VO_RENDER_FS_14_31818;
	else if (sample && strcmp(sample, "14.218 MHz") == 0) cmp_fs = VO_RENDER_FS_14_218;
	else if (sample && strcmp(sample, "14.23753 MHz") == 0) cmp_fs = VO_RENDER_FS_14_23753;
	if (!video_options_initialized || cmp_fs != applied_cmp_fs) {
		ui_update_state(-1, ui_tag_cmp_fs, cmp_fs, NULL);
		applied_cmp_fs = cmp_fs;
	}

	const char *subcarrier = libretro_options_get("xroar_composite_subcarrier");
	int cmp_fsc = default_cmp_fsc;
	if (subcarrier && strcmp(subcarrier, "4.43361875 MHz") == 0) cmp_fsc = VO_RENDER_FSC_4_43361875;
	else if (subcarrier && strcmp(subcarrier, "3.579545 MHz") == 0) cmp_fsc = VO_RENDER_FSC_3_579545;
	if (!video_options_initialized || cmp_fsc != applied_cmp_fsc) {
		ui_update_state(-1, ui_tag_cmp_fsc, cmp_fsc, NULL);
		applied_cmp_fsc = cmp_fsc;
	}

	const char *killer = libretro_options_get("xroar_colour_killer");
	int colour_killer = killer && strcmp(killer, "On") == 0;
	if (!video_options_initialized || colour_killer != applied_colour_killer) {
		ui_update_state(-1, ui_tag_cmp_colour_killer, colour_killer, NULL);
		applied_colour_killer = colour_killer;
	}

	int picture_area = picture_area_option();
	if (!video_options_initialized || picture_area != applied_picture_area) {
		ui_update_state(-1, ui_tag_picture, picture_area, NULL);
		applied_picture_area = picture_area;
	}

	int brightness = numeric_option("xroar_brightness", 50, 0, 100);
	if (!video_options_initialized || brightness != applied_brightness) {
		ui_update_state(-1, ui_tag_brightness, brightness, NULL);
		applied_brightness = brightness;
	}

	int contrast = numeric_option("xroar_contrast", 50, 0, 100);
	if (!video_options_initialized || contrast != applied_contrast) {
		ui_update_state(-1, ui_tag_contrast, contrast, NULL);
		applied_contrast = contrast;
	}

	int saturation = numeric_option("xroar_saturation", 50, 0, 100);
	if (!video_options_initialized || saturation != applied_saturation) {
		ui_update_state(-1, ui_tag_saturation, saturation, NULL);
		applied_saturation = saturation;
	}

	int hue = numeric_option("xroar_hue", 0, -175, 180);
	if (!video_options_initialized || hue != applied_hue) {
		ui_update_state(-1, ui_tag_hue, hue, NULL);
		applied_hue = hue;
	}
	video_options_initialized = true;
}

void libretro_video_set_environment(retro_environment_t cb) {
	environ_cb = cb;
}

void libretro_video_set_refresh(retro_video_refresh_t cb) {
	video_cb = cb;
}

void libretro_video_init(void) {
	if (!environ_cb)
		return;
	enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
	(void)environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format);
}

void libretro_video_reset(void) {
	video_width = 640;
	video_height = 480;
	reported_geometry_width = 640;
	reported_geometry_height = 480;
	video_frame_rate = 50;
	frame_rate_update_pending = false;
	video_options_initialized = false;
	tv_input_initialized = false;
	unsupported_rgb_warning = false;
	video_frame_rendered = false;
}

void libretro_video_content_loaded(void) {
	struct vo_render *renderer = xroar.vo_interface ? xroar.vo_interface->renderer : NULL;
	default_cmp_fs = renderer ? renderer->cmp.fs : VO_RENDER_FS_14_31818;
	default_cmp_fsc = renderer ? renderer->cmp.fsc : VO_RENDER_FSC_4_43361875;
	default_cmp_system = renderer ? renderer->cmp.system : VO_RENDER_SYSTEM_PAL_I;
	default_tv_input = xroar.machine_config ? xroar.machine_config->tv_input :
		TV_INPUT_SVIDEO;
	applied_tv_input = default_tv_input;
	tv_input_initialized = true;
	video_options_initialized = false;
	unsupported_rgb_warning = false;
	libretro_video_apply_options();
}

void libretro_video_present(void) {
	update_geometry();
	if (!video_frame_rendered) {
		if (video_cb)
			video_cb(NULL, 0, 0, 0);
		return;
	}
	libretro_input_draw_overlay(frame, video_width, video_height);
	if (video_cb)
		video_cb(frame, video_width, video_height, video_width * sizeof(frame[0]));
}

void libretro_video_begin_frame(void) {
	video_frame_rendered = false;
}

void libretro_video_get_av_info(struct retro_system_av_info *info) {
	*info = (struct retro_system_av_info){
		.geometry = {
			640, 480, LIBRETRO_VIDEO_MAX_WIDTH, LIBRETRO_VIDEO_MAX_HEIGHT, 4.0f / 3.0f
		},
		.timing = { (double)video_frame_rate, 44100.0 },
	};
}

unsigned libretro_video_frame_rate(void) {
	return video_frame_rate;
}

void libretro_video_update_system_av_info(void) {
	if (!frame_rate_update_pending)
		return;
	frame_rate_update_pending = false;
	if (!environ_cb)
		return;
	struct retro_system_av_info info;
	libretro_video_get_av_info(&info);
	if (!environ_cb(RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO, &info))
		fprintf(stderr,
			"[xroar-libretro] Frontend does not support updating video timing to %u Hz.\n",
			video_frame_rate);
}

struct ui_module * const *libretro_video_ui_modules(void) {
	libretro_ui_module.joystick_module_list = libretro_input_joystick_modules();
	return ui_modules;
}
