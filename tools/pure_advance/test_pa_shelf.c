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
	printf(bad ? "!! shelf FAILED\n" : "shelf ok\n");
	return bad;
}
