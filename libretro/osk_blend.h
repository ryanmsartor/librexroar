/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef LIBRETRO_OSK_BLEND_H
#define LIBRETRO_OSK_BLEND_H

#include <stdint.h>

#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(LIBRETRO_OSK_BLEND_SCALAR)
#include <arm_neon.h>
#define LIBRETRO_OSK_BLEND_NEON 1
#endif

/* Alpha is one of 20, 40, 60, or 80. Source and destination do not overlap. */
static inline void libretro_osk_blend(uint32_t *dst, const uint32_t *src,
				      unsigned count, unsigned alpha) {
	unsigned x = 0;
#ifdef LIBRETRO_OSK_BLEND_NEON
	const uint8x8_t foreground_weight = vdup_n_u8(alpha / 20);
	const uint8x8_t background_weight = vdup_n_u8(5 - alpha / 20);
	const int16x8_t divide_by_five = vdupq_n_s16(13108);
	const uint32x4_t opaque = vdupq_n_u32(0xff000000);
	for (; count - x >= 4; x += 4) {
		uint8x16_t foreground = vld1q_u8((const uint8_t *)(src + x));
		uint8x16_t background = vld1q_u8((const uint8_t *)(dst + x));
		uint16x8_t low = vmlal_u8(vmull_u8(vget_low_u8(foreground), foreground_weight),
					 vget_low_u8(background), background_weight);
		uint16x8_t high = vmlal_u8(vmull_u8(vget_high_u8(foreground), foreground_weight),
					  vget_high_u8(background), background_weight);
		/* For values up to 1275, this is exactly floor(value / 5). */
		uint8x8_t result_low = vqmovun_s16(vshrq_n_s16(
			vqdmulhq_s16(vreinterpretq_s16_u16(low), divide_by_five), 1));
		uint8x8_t result_high = vqmovun_s16(vshrq_n_s16(
			vqdmulhq_s16(vreinterpretq_s16_u16(high), divide_by_five), 1));
		uint32x4_t result = vreinterpretq_u32_u8(vcombine_u8(result_low, result_high));
		vst1q_u32(dst + x, vorrq_u32(result, opaque));
	}
#endif
	for (; x < count; ++x) {
		uint32_t pixel = 0xff000000;
		for (unsigned shift = 0; shift < 24; shift += 8) {
			unsigned foreground = (src[x] >> shift) & 0xff;
			unsigned background = (dst[x] >> shift) & 0xff;
			pixel |= ((foreground * alpha + background * (100 - alpha)) / 100) << shift;
		}
		dst[x] = pixel;
	}
}

#endif
