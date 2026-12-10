/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include <string.h>

/* Exercise the staged XRoar renderer, including its private scanline state. */
#include "src/mc6847/mc6847.c"

event_ticks event_current_tick;
const uint8_t font_6847[768] = {0};
const uint8_t font_6847t1[1536] = {0};

static unsigned random_state = 0x93f0521u;

static unsigned next_random(void) {
	random_state ^= random_state << 13;
	random_state ^= random_state >> 17;
	random_state ^= random_state << 5;
	return random_state;
}

/* Original two-pixel behavior; these cases do not fetch or render active video. */
static void reference_border(struct MC6847_private *vdg, unsigned beam_to) {
	if (beam_to < VDG_LEFT_BORDER_START || vdg->beam_pos >= beam_to)
		return;
	uint8_t *pixel = vdg->pixel_data + vdg->beam_pos;
	while (vdg->lborder_remaining > 0) {
		*(pixel++) = vdg->border_colour;
		*(pixel++) = vdg->border_colour;
		vdg->beam_pos += 2;
		if ((vdg->beam_pos & 15) == 0)
			vdg->CSSa = vdg->CSS;
		vdg->lborder_remaining -= 2;
		if (vdg->beam_pos >= beam_to)
			return;
	}
	while (vdg->rborder_remaining > 0) {
		if (vdg->beam_pos == VDG_RIGHT_BORDER_START) {
			vdg->CSSb = vdg->CSSa;
			vdg->text_border_colour = !vdg->CSSb ? VDG_GREEN : vdg->bright_orange;
		}
		vdg->border_colour = vdg->nA_G ? vdg->cg_colours :
			(vdg->text_border ? vdg->text_border_colour : VDG_BLACK);
		*(pixel++) = vdg->border_colour;
		*(pixel++) = vdg->border_colour;
		vdg->beam_pos += 2;
		if ((vdg->beam_pos & 15) == 0)
			vdg->CSSa = vdg->CSS;
		vdg->rborder_remaining -= 2;
		if (vdg->beam_pos >= beam_to)
			return;
	}
	while (vdg->beam_pos < VDG_RIGHT_BORDER_END) {
		*(pixel++) = VDG_BLACK;
		*(pixel++) = VDG_BLACK;
		vdg->beam_pos += 2;
	}
}

int main(void) {
	for (unsigned side = 0; side < 2; ++side) {
		for (unsigned trial = 0; trial < 20000; ++trial) {
			struct MC6847_private actual = {0}, expected;
			unsigned span = side ? VDG_tRB : VDG_tLB;
			unsigned start = side ? VDG_RIGHT_BORDER_START : VDG_LEFT_BORDER_START;
			unsigned offset = 2 * (next_random() % (span / 2));
			actual.scanline = VDG_ACTIVE_AREA_START;
			actual.beam_pos = start + offset;
			/* Prevent video fetches, which are outside this border test. */
			actual.vram_nbytes = 42;
			actual.is_32byte = true;
			actual.lborder_remaining = side ? 0 : span - offset;
			actual.rborder_remaining = side ? span - offset : 0;
			actual.CSSa = next_random() & 1;
			actual.CSSb = next_random() & 1;
			actual.CSS = next_random() & 1;
			actual.nA_G = next_random() & 1;
			actual.text_border = next_random() & 1;
			actual.border_colour = next_random();
			actual.text_border_colour = next_random();
			actual.bright_orange = next_random();
			actual.cg_colours = next_random();
			memset(actual.pixel_data, 0xa5, sizeof(actual.pixel_data));

			unsigned target = start + offset;
			while (target < start + span) {
				target += 1 + next_random() % 23;
				if (target > start + span)
					target = start + span;
				/* Model control-line changes between partial scanlines. */
				actual.CSS = next_random() & 1;
				actual.nA_G = next_random() & 1;
				actual.text_border = next_random() & 1;
				expected = actual;
				reference_border(&expected, target);
				event_current_tick = target;
				render_scanline(&actual);
				if (actual.beam_pos != expected.beam_pos ||
				    actual.lborder_remaining != expected.lborder_remaining ||
				    actual.rborder_remaining != expected.rborder_remaining ||
				    actual.CSSa != expected.CSSa || actual.CSSb != expected.CSSb ||
				    actual.border_colour != expected.border_colour ||
				    actual.text_border_colour != expected.text_border_colour ||
				    memcmp(actual.pixel_data, expected.pixel_data,
					   sizeof(actual.pixel_data)) != 0) {
					fprintf(stderr, "border mismatch: side %u, trial %u, offset %u, target %u\n",
						side, trial, offset, target);
					return 1;
				}
			}
		}
	}
	return 0;
}
