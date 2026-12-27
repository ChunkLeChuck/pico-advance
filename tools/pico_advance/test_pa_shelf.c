/* The cart shelf's motion (emu/gba/pa_shelf.h) on the host: the insert path's ends and its catch
 * on the lip, no jump anywhere along it, the spring settling with no overshoot, the e^-x it uses.
 * PA_BREAK=1 moves one point of the path, and the run must fail. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../emu/gba/pa_shelf.h"

static int bad;
static void check(int ok, const char *what, double got, double want)
{
	if (!ok) { printf("!! %s: %.5f, want %.5f\n", what, got, want); bad = 1; }
}
#define NEAR(what, got, want, tol) check(fabs((double)(got) - (double)(want)) <= (tol), what, got, want)

/* pa_blit against the same sample places worked out in double: premultiplied bilinear, then over.
 * The cart sits in a larger buffer whose rest is bright green, so a read past it shows. */
static unsigned rnd(void) { static unsigned x = 12345; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static void blit_case(int brk, const char *name, int sw, int sh, int dx, int dy, int dw, int dh)
{
	enum { W = 160, H = 90 };
	static uint32_t fb[W * H], ref[W * H], buf[600 * 320 + 4096];
	uint32_t *s = buf + 2048;
	int i, j, k, worst = 0, moved = 0;
	for (i = 0; i < (int)(sizeof buf / 4); i++) buf[i] = 0xFF00FF00u;
	for (i = 0; i < sw * sh; i++) {	/* clear, opaque and in between, premultiplied */
		unsigned a = (i / 7) % 5 == 0 ? 0 : (i / 7) % 5 == 1 ? 255 : rnd() & 255, c[3];
		for (k = 0; k < 3; k++) c[k] = a ? rnd() % (a + 1) : 0;
		s[i] = a << 24 | c[0] << 16 | c[1] << 8 | c[2];
	}
	for (i = 0; i < W * H; i++) fb[i] = ref[i] = 0xFF000000u | (rnd() & 0xFFFFFFu);
	for (j = 0; j < dh; j++) for (i = 0; i < dw; i++) {
		int x = dx + i, y = dy + j, fx, fy, x0, y0;
		double wx, wy, px[4] = { 0, 0, 0, 0 };
		if (x < 0 || y < 0 || x >= W || y >= H) continue;
		if (dw == sw && dh == sh) { x0 = i; y0 = j; wx = wy = 0; }
		else {
			fx = ((i * 2 + 1) * sw * 128) / (2 * dw) - 64; fy = ((j * 2 + 1) * sh * 128) / (2 * dh) - 64;
			if (fx < 0) fx = 0;
			if (fy < 0) fy = 0;
			if (fx > (sw - 1) * 128 - 1) fx = (sw - 1) * 128 - 1;
			if (fy > (sh - 1) * 128 - 1) fy = (sh - 1) * 128 - 1;
			x0 = fx >> 7; y0 = fy >> 7; wx = (fx & 127) / 128.0; wy = (fy & 127) / 128.0;
		}
		for (k = 0; k < 4; k++) {	/* a r g b */
			int sh8 = 24 - 8 * k;
			uint32_t t0 = s[y0 * sw + x0], t1 = wx ? s[y0 * sw + x0 + 1] : 0, t2 = wy ? s[(y0 + 1) * sw + x0] : 0,
				 t3 = wx && wy ? s[(y0 + 1) * sw + x0 + 1] : 0;
			px[k] = ((t0 >> sh8) & 255) * (1 - wx) * (1 - wy) + ((t1 >> sh8) & 255) * wx * (1 - wy) +
				((t2 >> sh8) & 255) * (1 - wx) * wy + ((t3 >> sh8) & 255) * wx * wy;
		}
		{
			uint32_t d = ref[y * W + x], o = 0xFF000000u;
			for (k = 1; k < 4; k++) {
				int sh8 = 24 - 8 * k;
				double v = px[k] + ((d >> sh8) & 255) * (1 - px[0] / 255);
				o |= (uint32_t)(v + .5 > 255 ? 255 : v + .5) << sh8;
			}
			ref[y * W + x] = o;
		}
	}
	pa_blit(fb, W, H, s, sw, sh, dx, dy, dw, dh);
	if (brk) fb[(dy + dh / 2) * W + dx + dw / 2] ^= 0x00404040u;
	for (i = 0; i < W * H; i++) {
		if (fb[i] >> 24 != 255) moved = 1;
		for (k = 0; k < 3; k++) {
			int e = abs((int)((fb[i] >> (8 * k)) & 255) - (int)((ref[i] >> (8 * k)) & 255));
			if (e > worst) worst = e;
		}
	}
	check(!moved, name, 0, 1);
	check(worst <= 5, name, worst, 5);   /* the weights in 256ths and two truncations: a fault gives tens */
}

int main(void)
{
	int brk = getenv("PA_BREAK") != NULL, i;
	float x, y, w, h, prev_t = 0, prev_y = 0, lip = (PA_BAND_Y - PA_FOOT) / (PA_SEAT_Y + PA_SEAT_H - PA_FOOT);

	NEAR("scale at the focus", pa_scale(0), 1, 1e-6);
	NEAR("scale one place off", pa_scale(-1), PA_SIDE, 1e-6);
	NEAR("scale two places off", pa_scale(2), PA_SIDE, 1e-6);
	NEAR("smooth(0.5)", pa_smooth(.5f), .5, 1e-6);

	pa_cart_box(0, 300, 360, &x, &y, &w, &h);
	NEAR("on the shelf: x", x, 300 - PA_CART_W / 2, 1e-3); NEAR("on the shelf: y", y, PA_FOOT - PA_CART_H, 1e-3);
	NEAR("on the shelf: w", w, PA_CART_W, 1e-3); NEAR("on the shelf: h", h, PA_CART_H, 1e-3);
	pa_cart_box(1, 300, 360, &x, &y, &w, &h);
	NEAR("in the slot: x", x, 360 - PA_SEAT_W / 2, 1e-3); NEAR("in the slot: y", y, PA_SEAT_Y, 1e-3);
	NEAR("in the slot: w", w, PA_SEAT_W, 1e-3); NEAR("in the slot: h", h, PA_SEAT_H, 1e-3);
	pa_cart_box(PA_CATCH_IN, 300, 360, &x, &y, &w, &h);
	NEAR("the foot on the lip as it catches", y + h, PA_BAND_Y, 1e-3);
	NEAR("the seated size as it catches", w, PA_SEAT_W, 1e-3);

	for (i = 0; i <= 1000; i++) {	/* the path: only onwards, no jump */
		float s = i / 1000.f, t = pa_travel(s, lip);
		if (brk && i == 500) t += .05f;
		pa_cart_box(s, 300, 360, &x, &y, &w, &h);
		if (i) {
			check(t >= prev_t - 1e-6f, "travel goes back", t, prev_t);
			check(t - prev_t < .01f, "travel jumps", t - prev_t, 0);
			check(fabs(y - prev_y) < 2.f, "the cart jumps", y - prev_y, 0);
		}
		prev_t = t; prev_y = y;
	}
	/* a deleted cart: from its place out of the top, only upwards; its place, open at first, closes
	 * behind it, all of it by the end */
	NEAR("the deleted cart starts in its place", pa_lift(0), 0, 1e-6);
	NEAR("its foot at the top of the screen", pa_lift(PA_LIFT_S), PA_FOOT, 1e-3);
	NEAR("its place open", pa_gap(0), 1, 1e-6); NEAR("its place closed", pa_gap(PA_LEAVE_S), 0, 1e-6);
	check(PA_CLOSE_AT < PA_LIFT_S && PA_LIFT_S < PA_LEAVE_S, "the order of the leaving", PA_LIFT_S, PA_LEAVE_S);
	for (i = 1; i <= 1000; i++) {
		float t0 = PA_LEAVE_S * (i - 1) / 1000, t1 = PA_LEAVE_S * i / 1000;
		check(pa_lift(t1) > pa_lift(t0) && pa_lift(t1) - pa_lift(t0) < 4, "the deleted cart jumps", pa_lift(t1) - pa_lift(t0), 0);
		check(pa_gap(t1) <= pa_gap(t0) + 1e-6f && pa_gap(t0) - pa_gap(t1) < .01f, "its place jumps", pa_gap(t0) - pa_gap(t1), 0);
	}
	for (i = 0; i <= 30; i++) NEAR("e^-x", pa_exp_neg(i / 10.f), exp(-i / 10.0), 1e-4);

	{	/* the spring: a place to the right, settled within 0.5 s at 60 Hz, never past */
		float pos = 1, vel = 0, low = 1;
		for (i = 0; i < 30; i++) { pa_spring(&pos, &vel, 0, 1 / 60.f); if (pos < low) low = pos; }
		NEAR("the spring after 0.5 s", pos, 0, .01);
		check(low > -.001f, "the spring overshoots", low, 0);
	}
	{	/* and at a slow frame's step (the menu's dt is at most 0.1 s) */
		float pos = 3, vel = 0;
		for (i = 0; i < 10; i++) pa_spring(&pos, &vel, 0, .1f);
		NEAR("the spring at 10 Hz after 1 s", pos, 0, .01);
	}
	/* the cart blit: at its own size, shrunk, at the side carts' 0.78, cut off at each edge, and a
	 * PA_BREAK run must fail */
	blit_case(0, "blit 1:1", 61, 37, 5, 7, 61, 37);
	blit_case(0, "blit shrunk", 61, 37, 10, 12, 47, 29);
	blit_case(0, "blit side size", 480, 283, -150, -100, 374, 221);
	blit_case(0, "blit cut left and top", 61, 37, -13, -5, 50, 30);
	blit_case(0, "blit cut right and bottom", 61, 37, 130, 70, 50, 30);
	blit_case(0, "blit 1:1 cut", 61, 37, 140, -20, 61, 37);
	blit_case(brk, "blit broken on purpose (PA_BREAK)", 61, 37, 20, 20, 40, 25);
	printf(bad ? "!! shelf FAILED\n" : "shelf ok\n");
	return bad;
}
