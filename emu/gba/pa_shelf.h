/*
 * Pico Advance's cart shelf: the layout and the motion (documentation/pico-advance-shelf.md).
 * Positions are in slot's design pixels, a 720 x 480 screen; the menu multiplies them by its
 * height / 480. Pure C, no LK: the host test (tools/pico_advance/test_pa_shelf.c) checks it.
 */
#ifndef PA_SHELF_H
#define PA_SHELF_H
#include <stdint.h>

#define PA_DH         480.f     /* the design screen's height */
#define PA_CART_W     360.f     /* a GBA cart on the shelf */
#define PA_CART_H     212.f
#define PA_FOOT       346.f     /* the carts stand on this line: (480 + 212) / 2 */
#define PA_SIDE       .78f      /* a cart one place from the focus, of full size */
#define PA_BAND_Y     422.f     /* the slot bar's top, its lip: 480 - 58 */
#define PA_BAND_H     58.f
#define PA_SEAT_W     240.f     /* the cart once in the slot */
#define PA_SEAT_H     141.f
#define PA_SEAT_Y     424.f     /* its top: just under the lip */
/* the label on the cart, fractions of the cart */
#define PA_LABEL_X0   .133f
#define PA_LABEL_Y0   .236f
#define PA_LABEL_X1   .867f
#define PA_LABEL_Y1   .877f
/* the middle of a favorite's star, on the shell at the label's lower right corner */
#define PA_STAR_X     .920f
#define PA_STAR_Y     .894f

#define PA_SEATED_AT  .45f      /* s: the cart is in */
#define PA_INSERT_S   .73f      /* s: then it rests, and the game opens */
#define PA_INSERT_CLICK .097f   /* s into the insert sound: its click */
#define PA_EJECT_S    .45f      /* s: the cart is back on the shelf */
#define PA_CATCH_IN   .42f      /* of the seat: the cart's foot meets the lip */
#define PA_CATCH_OUT  .62f      /* and has caught */
#define PA_CREEP      .03f      /* of the way, while it catches */
#define PA_LIFT_S     .70f      /* s: a deleted cart is out of the top of the screen */
#define PA_CLOSE_AT   .42f      /* s: the carts after it start to close its place */
#define PA_LEAVE_S    .90f      /* s: they have */
#define PA_OMEGA      16.f      /* the shelf's spring, per second */
#define PA_REPEAT_S   .40f      /* a held Left or Right: the first repeat */

/* the gap before repeat n (0 the first after PA_REPEAT_S) */
static inline float pa_repeat_gap(int n)
{
	static const float k_gap[4] = { .110f, .085f, .065f, .050f };
	return k_gap[n < 0 ? 0 : n > 3 ? 3 : n];
}

/* 0..1 to 0..1 with no speed at either end (quintic smoothstep) */
static inline float pa_smooth(float u)
{
	if (u <= 0) return 0;
	if (u >= 1) return 1;
	return u * u * u * (u * (u * 6 - 15) + 10);
}

/* a cart's size on the shelf at `off` places from the focus */
static inline float pa_scale(float off)
{
	if (off < 0) off = -off;
	if (off > 1) off = 1;
	return 1 + (PA_SIDE - 1) * off;
}

/* How far the cart has gone from the shelf to the slot, 0..1, at seat 0..1. `lip` is the part of
 * the way at which its foot reaches the lip. It falls there, holds a moment while it catches,
 * creeping on a little, then slides the rest of the way in. */
static inline float pa_travel(float seat, float lip)
{
	if (seat <= 0) return 0;
	if (seat >= 1) return 1;
	if (seat < PA_CATCH_IN) return lip * pa_smooth(seat / PA_CATCH_IN);
	if (seat < PA_CATCH_OUT) return lip + PA_CREEP * (seat - PA_CATCH_IN) / (PA_CATCH_OUT - PA_CATCH_IN);
	return lip + PA_CREEP + (1 - lip - PA_CREEP) * pa_smooth((seat - PA_CATCH_OUT) / (1 - PA_CATCH_OUT));
}

/* The cart's box in design pixels at seat 0..1, from its place on the shelf (centred on cx at
 * full size) to the slot (centred on the screen's middle, mid). */
static inline void pa_cart_box(float seat, float cx, float mid, float *x, float *y, float *w, float *h)
{
	float foot0 = PA_FOOT, foot1 = PA_SEAT_Y + PA_SEAT_H;
	float lip = (PA_BAND_Y - foot0) / (foot1 - foot0);
	float t = pa_travel(seat, lip), k = t / lip > 1 ? 1 : t / lip;   /* the shrink is done at the lip */
	float cw = PA_CART_W + (PA_SEAT_W - PA_CART_W) * k, ch = PA_CART_H + (PA_SEAT_H - PA_CART_H) * k;
	float c = cx + (mid - cx) * k, foot = foot0 + (foot1 - foot0) * t;
	*w = cw; *h = ch; *x = c - cw / 2; *y = foot - ch;
}

/* A deleted cart at t s: how far it has risen (design pixels), slowly at first, then faster */
static inline float pa_lift(float t)
{
	float u = t / PA_LIFT_S;
	return PA_FOOT * u * u * u;
}
/* and how much of its place is still open, 1..0 */
static inline float pa_gap(float t)
{
	return 1 - pa_smooth((t - PA_CLOSE_AT) / (PA_LEAVE_S - PA_CLOSE_AT));
}

/* One step of the shelf's spring: pos and vel move towards goal over dt s, critically damped. */
static inline float pa_exp_neg(float x)   /* e^-x for x >= 0, no libm */
{
	float r = 1, t = 1;
	int i, halve = 0;
	while (x > .5f) { x *= .5f; halve++; }
	for (i = 1; i < 8; i++) { t *= -x / (float)i; r += t; }
	while (halve--) r *= r;
	return r;
}
static inline void pa_spring(float *pos, float *vel, float goal, float dt)
{
	float off = *pos - goal, pull = *vel + PA_OMEGA * off, d = pa_exp_neg(PA_OMEGA * dt);
	*pos = goal + (off + pull * dt) * d;
	*vel = (*vel - PA_OMEGA * pull * dt) * d;
}

/* premultiplied s over the opaque frame pixel d (0xAARRGGBB) */
static inline uint32_t pa_over(uint32_t d, uint32_t s)
{
	uint32_t a = s >> 24, k;
	if (a == 255) return s;
	k = 256 - a - (a >> 7);   /* 255 - a, out of 256 */
	return 0xFF000000u | ((((d & 0xFF00FFu) * k >> 8) & 0xFF00FFu) + (s & 0xFF00FFu)) |
	       ((((d & 0x00FF00u) * k >> 8) & 0x00FF00u) + (s & 0x00FF00u));
}
/* A built cart (premultiplied ARGB, sw x sh) over a dw x dh box at dx, dy of the frame fb (W x H):
 * as it is at its own size, else bilinear, the four texels weighted out of 256 two channels at a
 * time (premultiplied: no dark fringe at the edges, and no division). Clipped to the frame. */
static inline void pa_blit(uint32_t *fb, int W, int H, const uint32_t *s, int sw, int sh,
			   int dx, int dy, int dw, int dh)
{
	static uint16_t cx[1024];
	static uint8_t cwx[1024];
	int i, j, i0 = dx < 0 ? -dx : 0, i1 = dx + dw > W ? W - dx : dw;
	if (dw <= 0 || dh <= 0 || dw > 1024 || sw < 2 || sh < 2 || i0 >= i1) return;
	if (dw == sw && dh == sh) {
		for (j = 0; j < dh; j++) {
			const uint32_t *r = s + j * sw;
			uint32_t *d;
			if ((unsigned)(dy + j) >= (unsigned)H) continue;
			d = fb + (dy + j) * W + dx;
			for (i = i0; i < i1; i++) if (r[i] >> 24) d[i] = pa_over(d[i], r[i]);
		}
		return;
	}
	for (i = i0; i < i1; i++) {	/* the left texel and the weight of the right one, 0..127 */
		int fx = ((i * 2 + 1) * sw * 128) / (2 * dw) - 64;
		if (fx < 0) fx = 0;
		if (fx > (sw - 1) * 128 - 1) fx = (sw - 1) * 128 - 1;   /* the right texel stays in the row */
		cx[i] = (uint16_t)(fx >> 7); cwx[i] = (uint8_t)(fx & 127);
	}
	for (j = 0; j < dh; j++) {
		int fy = ((j * 2 + 1) * sh * 128) / (2 * dh) - 64, yy = dy + j;
		uint32_t wy;
		const uint32_t *r0, *r1;
		uint32_t *d;
		if ((unsigned)yy >= (unsigned)H) continue;
		if (fy < 0) fy = 0;
		if (fy > (sh - 1) * 128 - 1) fy = (sh - 1) * 128 - 1;
		wy = (uint32_t)fy & 127;
		r0 = s + (fy >> 7) * sw; r1 = r0 + sw;
		d = fb + yy * W + dx;
		for (i = i0; i < i1; i++) {
			const uint32_t *p = r0 + cx[i], *q = r1 + cx[i];
			uint32_t a = p[0], b = p[1], c = q[0], e = q[1], wx = cwx[i], w0, w1, w2, w3, rb, ag;
			if (!((a | b | c | e) >> 24)) continue;   /* clear */
			w0 = ((128 - wx) * (128 - wy)) >> 6; w1 = (wx * (128 - wy)) >> 6; w2 = ((128 - wx) * wy) >> 6;
			w3 = 256 - w0 - w1 - w2;   /* the four make 256 exactly: a lane stays under 65536 */
			rb = (a & 0xFF00FFu) * w0 + (b & 0xFF00FFu) * w1 + (c & 0xFF00FFu) * w2 + (e & 0xFF00FFu) * w3;
			ag = ((a >> 8) & 0xFF00FFu) * w0 + ((b >> 8) & 0xFF00FFu) * w1 + ((c >> 8) & 0xFF00FFu) * w2 + ((e >> 8) & 0xFF00FFu) * w3;
			a = ((rb >> 8) & 0xFF00FFu) | (ag & 0xFF00FF00u);
			if (a >> 24) d[i] = pa_over(d[i], a);
		}
	}
}

#endif
