/*
 * pico_rumble_vmd.inc - a VCARE VMD5xx vibration driver (VMD501A on the Konkr Pocket Advance,
 * VMD5xx on the Konkr Pocket Block), for rumble cartridges (WarioWare: Twisted!, Drill Dozer, the
 * Game Boy Color's MBC5 rumble carts). Included by each console's rumble file, which defines
 * first:
 *   VIB_ADDR, VIB_PIN          the chip's I2C address and the motor control pin (with the 0x80000000 flag)
 *   VIB_REG_*, VIB_SETTLE      the registers and the wait after the reset write
 *   VIB_DRIVE_BYTES            the nine drive bytes the chip gets after the reset
 *   VIB_LEVEL()                optional: the strength picked, 0 for the motor off; the drive bytes
 *                              follow it, and a new one sets the chip up again at the next start
 *   VIB_DUTY()                 optional: the strength as the pin's duty, 0..100 percent (below:
 *                              the drive bytes do not change the strength); 100 when not given
 *   VIB_NAME                  the chip and bus for oem rumble, as "vmd501a@6"
 *   vib_i2c(), vib_lock(), vib_unlock()   the bus set up and the lock of a bus shared with the LED
 *
 * The chip answers 0x51 or 0x52 at register 0x00. It is set up once over I2C: 0x5a into register
 * 0x10, then, 10 ms later, the nine drive bytes from register 0x02 on. After that the motor runs
 * while the control pin is high and stops when it is low, so a rumble cartridge's motor bit maps
 * straight onto the pin.
 *
 * The set up does not wait: the first call sends the 0x10 write and notes the time, and the
 * drive bytes go out on the first call after the 10 ms. The pin is driven from the first call
 * either way. A console without the chip still gets the pin, which is harmless.
 */
#include <kernel/timer.h>
#ifndef VIB_LEVEL
#define VIB_LEVEL() 1          /* one strength, always on */
#endif
#ifndef VIB_DUTY
#define VIB_DUTY() 100         /* the pin held high */
#endif
enum { VIB_COLD, VIB_SETTLING, VIB_READY, VIB_ABSENT };
static int s_state = VIB_COLD;
static int s_level = -1;       /* the VIB_LEVEL() the drive bytes went out for */
static unsigned s_t0;
static int s_on = -1;          /* the pin as last driven, -1 before the first call */
volatile int g_dbg_vib_id = -1;   /* oem rumble: the chip id read at set up, -1 not read */
volatile unsigned int g_dbg_vib_ons;   /* oem rumble: times the motor was started */
/* oem rumble: the last runs, in calls (frames), on then off, to see how a game drives its motor */
static unsigned short s_runs[16][3];   /* on frames, off frames, motor writes while on */
static unsigned s_run_i, s_run_len, s_run_writes;
/* A game's short buzz (a shot in Good Dog Galaxy) runs the motor for a frame or less: on for one
 * 16.7 ms frame, this rotor never spins up far enough to be felt. Once started, the motor stays on
 * at least VIB_MIN_ON_MS; longer runs are the game's own. The hold ends on a later call, so it
 * relies on the cores' frame loops calling every frame (they do, menu open or not); every other
 * stop (a game's end, a test pulse's) is ayaneo_rumble_stop, at once. */
#define VIB_MIN_ON_MS 120u
static unsigned s_hold_until;          /* gpt4 ticks (13 MHz): the motor stays on until then */
static int s_asked = -1;               /* what the game asked for last (the runs log follows it, not the pin) */
static int s_holding;

/* The strength. The drive bytes do not change it (the KPA's four rows all felt the same), so a
 * strength below full switches the pin from a timer on the kernel's tick (1 ms where the cores
 * run, KONKR_KPA): high for the duty's share of each VIB_PWM_MS cycle, after a full-power kick
 * that gets the rotor turning from rest. The timer runs only while the motor is on. */
#define VIB_PWM_MS  10u        /* 100 Hz */
#define VIB_KICK_MS 30u
static timer_t s_pwm;
static int s_pwm_inited;
static volatile unsigned s_pwm_on, s_pwm_t, s_kick;   /* ms high a cycle (0: the timer off), ms into it, kick ms left */
static int s_test_duty = -1, s_test_kick = -1;        /* oem rumble:MS:DUTY:KICK, for one test pulse */

static enum handler_return vib_pwm_tick(struct timer *tm, time_t now, void *arg)
{
	(void)tm; (void)now; (void)arg;
	if (s_kick) { s_kick--; return INT_NO_RESCHEDULE; }   /* the pin stays high */
	if (s_pwm_t == 0) mt_set_gpio_out(VIB_PIN, 1);
	else if (s_pwm_t == s_pwm_on) mt_set_gpio_out(VIB_PIN, 0);
	s_pwm_t = (s_pwm_t + 1) % VIB_PWM_MS;
	return INT_NO_RESCHEDULE;
}

static int vib_duty(void) { return s_test_duty >= 0 ? s_test_duty : VIB_DUTY(); }

/* the pin on (at the strength picked) or off, when it is not so already. In a critical section:
 * a game's frame loop and a fastboot test pulse (another thread) may both call it */
static void vib_pin(int on)
{
	unsigned ms = on ? ((unsigned)vib_duty() * VIB_PWM_MS + 50u) / 100u : 0u;
	enter_critical_section();
	if (on != s_on) {
		if (!s_pwm_inited) { timer_initialize(&s_pwm); s_pwm_inited = 1; }
		timer_cancel(&s_pwm);
		s_pwm_on = 0;
		mt_set_gpio_out(VIB_PIN, (u32)(ms > 0));
		if (ms > 0 && ms < VIB_PWM_MS) {
			s_kick = s_test_kick >= 0 ? (unsigned)s_test_kick : VIB_KICK_MS;
			s_pwm_t = 0;
			s_pwm_on = ms;
			timer_set_periodic(&s_pwm, 1, vib_pwm_tick, NULL);
		}
		if (on) g_dbg_vib_ons++;
		s_on = on;
	}
	exit_critical_section();
}

static int vib_write(const unsigned char *buf, unsigned n)
{
	mt_i2c i2c;
	int rc;
	vib_i2c(&i2c);
	vib_lock();
	rc = i2c_write(&i2c, (unsigned char *)buf, n);
	vib_unlock();
	return rc;
}

static int vib_read_id(void)
{
	mt_i2c i2c;
	unsigned char buf[1] = { VIB_REG_ID };
	int rc;
	vib_i2c(&i2c);
	vib_lock();
	rc = i2c_write_read(&i2c, buf, 1, 1);
	vib_unlock();
	return rc < 0 ? -1 : buf[0];
}

/* 0x5a into the reset register; the drive bytes go out VIB_SETTLE later (vib_setup_step) */
static void vib_reset(void)
{
	static const unsigned char reset[2] = { VIB_REG_RESET, 0x5a };
	vib_write(reset, sizeof reset);
	s_t0 = gpt4_get_current_tick();
	s_state = VIB_SETTLING;
}

static void vib_setup_step(void)
{
	if (s_state == VIB_COLD) {
		mt_set_gpio_mode(VIB_PIN, 0);
		mt_set_gpio_out(VIB_PIN, 0);
		mt_set_gpio_dir(VIB_PIN, GPIO_DIR_OUT);
		g_dbg_vib_id = vib_read_id();
		if (g_dbg_vib_id != 0x51 && g_dbg_vib_id != 0x52) { s_state = VIB_ABSENT; return; }
		vib_reset();
	} else if (s_state == VIB_SETTLING && (unsigned)(gpt4_get_current_tick() - s_t0) >= VIB_SETTLE) {
		unsigned char drive[10];
		drive[0] = VIB_REG_DRIVE;
		s_level = VIB_LEVEL();
		memcpy(drive + 1, VIB_DRIVE_BYTES, 9);
		vib_write(drive, sizeof drive);
		s_state = VIB_READY;
	}
}

/* the motor on or off; called once a frame with what the core reports (0 off, else on: the
 * motor writes since the last frame where the core counts them), and with 0 when the game
 * pauses, ends or the console powers off */
void ayaneo_rumble_set(int on)
{
	unsigned writes = on > 0 ? (unsigned)on : 0;
	on = on ? 1 : 0;
	if (on == s_asked) { if (s_run_len < 0xffff) s_run_len++; }
	else if (s_asked >= 0) {
		/* a run ended: an on run opens a new entry, an off run closes it */
		if (s_asked) {
			s_runs[s_run_i & 15][0] = (unsigned short)s_run_len;
			s_runs[s_run_i & 15][1] = 0;
			s_runs[s_run_i & 15][2] = (unsigned short)(s_run_writes > 0xffff ? 0xffff : s_run_writes);
			s_run_i++;
		} else {
			s_runs[(s_run_i - 1) & 15][1] = (unsigned short)s_run_len;
		}
		s_run_len = 1;
		s_run_writes = 0;
	}
	s_asked = on;
	if (on) s_run_writes += writes;
	if (!VIB_LEVEL() && s_test_duty < 0) { on = 0; s_holding = 0; }   /* the motor off (the runs log still shows the game's) */
	else if (on && s_state == VIB_READY && s_level != VIB_LEVEL()) vib_reset();   /* a new strength: its drive bytes after the reset */
	if (on && s_state != VIB_READY && s_state != VIB_ABSENT) vib_setup_step();
	if (s_state == VIB_COLD) return;   /* never started: the pin is still the boot default (low) */
	{	/* the shortest run the motor makes: a start holds it on VIB_MIN_ON_MS */
		unsigned now = gpt4_get_current_tick();
		if (on && s_on != 1) { s_hold_until = now + VIB_MIN_ON_MS * 13000u; s_holding = 1; }
		else if (!on && s_holding && (int)(s_hold_until - now) > 0) on = 1;
		else if (!on) s_holding = 0;
	}
	vib_pin(on);
}

void ayaneo_rumble_stop(void) { s_holding = 0; ayaneo_rumble_set(0); }   /* at once, no hold */

/* oem rumble: the chip, its state and how often the motor ran */
void ayaneo_rumble_report(void (*line)(const char *))
{
	char s[96];
	static const char *const st[] = { "not set up", "settling", "ready", "absent" };
	unsigned i, n = 0;
	snprintf(s, sizeof s, "rumble " VIB_NAME "-%02x id=%d state=%s on=%d starts=%u duty=%d%%", VIB_ADDR,
		 g_dbg_vib_id, st[s_state], s_on, g_dbg_vib_ons, VIB_DUTY());
	line(s);
	n = snprintf(s, sizeof s, "runs on/off frames,writes:");
	for (i = 0; i < 6 && n < sizeof s - 16; i++) {
		unsigned k = (s_run_i - 6 + i) & 15;
		n += snprintf(s + n, sizeof s - n, " %u/%u,%u", s_runs[k][0], s_runs[k][1], s_runs[k][2]);
	}
	line(s);
}

/* oem rumble:MS[:DUTY[:KICK]] - run the motor for MS milliseconds (a test from the bootloader
 * channel), at DUTY percent with a KICK ms full-power start when given (-1: the strength picked) */
void ayaneo_rumble_pulse(unsigned ms, int duty, int kick)
{
	unsigned t;
	while (s_state == VIB_COLD || s_state == VIB_SETTLING) {
		vib_setup_step();
		if (s_state == VIB_SETTLING) thread_sleep(2);
	}
	s_test_duty = duty > 100 ? 100 : duty;
	s_test_kick = kick > 500 ? 500 : kick;
	ayaneo_rumble_set(1);
	t = ms > 3000 ? 3000 : ms;
	thread_sleep(t);
	ayaneo_rumble_stop();		/* (the test's own length, not the game's shortest run) */
	s_test_duty = s_test_kick = -1;
}
