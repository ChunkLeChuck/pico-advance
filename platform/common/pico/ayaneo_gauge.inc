/*
 * GammaOS Pico battery gauge, the part every board shares (platform/common/pico): the open
 * circuit voltage from the terminal voltage and the fuel gauge current, the pack profile turned
 * into a state of charge, coulomb counting steered by that estimate, the shown figure, the time
 * left or to full, and the oem gauge report. Included as text by each board's gauge file, which
 * defines the pack profile (GAUGE_ROWS, GAUGE_QMAX_01MAH, s_prof_mah/ocv/r), fg_current_ma(),
 * GAUGE_PSEUDO100 and GAUGE_R_EFF_MOHM, and includes the headers.
 */
#ifndef GAUGE_R_CHG_MOHM
#define GAUGE_R_CHG_MOHM GAUGE_R_EFF_MOHM   /* the resistance under a charge current, if the board has none of its own */
#endif
/* charge drawn (0.1 mAh) for an open circuit voltage, by linear interpolation in the profile */
static unsigned int drawn_for_ocv(int ocv_01mv)
{
	int i;
	if (ocv_01mv >= s_prof_ocv[0]) return 0;
	if (ocv_01mv <= s_prof_ocv[GAUGE_ROWS - 1]) return GAUGE_QMAX_01MAH;
	for (i = 0; i < GAUGE_ROWS - 1; i++) {
		int v0 = s_prof_ocv[i], v1 = s_prof_ocv[i + 1];
		if (ocv_01mv <= v0 && ocv_01mv > v1) {
			unsigned int q0 = s_prof_mah[i], q1 = s_prof_mah[i + 1];
			return q0 + (unsigned int)((long long)(v0 - ocv_01mv) * (long long)(q1 - q0) / (v0 - v1));
		}
	}
	return GAUGE_QMAX_01MAH;
}
/* internal resistance (0.1 mOhm) at a charge drawn, nearest row */
static unsigned int resistance_at(unsigned int drawn_01mah)
{
	int i;
	for (i = 0; i < GAUGE_ROWS - 1; i++)
		if (drawn_01mah < s_prof_mah[i + 1]) return s_prof_r[i];
	return s_prof_r[GAUGE_ROWS - 1];
}

/* cached results */
static volatile int s_vbat_mv, s_cur_ma, s_ocv_mv, s_cur_ok;
static volatile int s_soc_raw_x10;      /* from the compensated voltage, tenths of a percent */
static volatile int s_soc_filt_x10;     /* the tracked figure: coulomb count steered by the voltage estimate */
static int s_soc_cc_x1000;              /* the same in thousandths, the integration variable */
static unsigned int s_cc_last_tick;
static volatile int s_pct_shown = -1;   /* the monotonic figure the menus show */
static volatile int s_cur_avg_ma;       /* average draw (mA), for the time estimate */
static volatile int s_chr_prev = -1;
static volatile unsigned int s_samples;
static volatile unsigned int s_cur_n;     /* current samples since the charger last changed */
volatile unsigned int g_dbg_gauge_raw;  /* "7h 20m left", "1h 05m to full", "" when unknown; returns the length */
extern const char *tr_igm(const char *en) __attribute__((weak));   /* the menus' languages, card builds */
int ayaneo_gauge_minutes(int *to_full);
int ayaneo_gauge_pct(void);
int ayaneo_gauge_time_str(char *out, int n)
{
	int tf = 0, m = ayaneo_gauge_minutes(&tf);
	const char *fmt = tf ? "%dh %02dm to full" : "%dh %02dm left";
	if (m < 0 || n < 20) { if (n) out[0] = 0; return 0; }
	if (m > 99 * 60 + 59) m = 99 * 60 + 59;
	return snprintf(out, n, tr_igm ? tr_igm(fmt) : fmt, m / 60, m % 60);
}

/* oem gauge */

/* history: one entry per minute (time in s since boot, vbat, current, filtered %), the last
 * GAUGE_HIST entries, so a spell on battery can be reviewed after the cable is back */
#define GAUGE_HIST 120
static struct { unsigned int t_s; short vbat, cur; signed char pct, chr; } s_hist[GAUGE_HIST];
static unsigned int s_hist_n, s_hist_last_s;
static unsigned int s_last_tick;
static unsigned int s_up_ms, s_up_tick;   /* running uptime: the 13 MHz counter wraps every 330 s */
#define GAUGE_RELAX_MS (60u * 60u * 1000u)
static unsigned int s_relax_from_ms;      /* uptime of the last charge current sample, 0 = none */
static long long s_cc_num, s_pull_num;    /* the count's and the slow pull's remainders */
/* Nearly empty, time to save and switch off (pico_battery_left): on battery the voltage under load
 * below the first, about 2 % (a quarter of an hour) before the end; above the second (a heavy
 * moment's dip is over) or on a charger no longer. By the voltage, which is what stops the
 * console: the figure can be some percent off by then, above all with a cold or an old pack. */
#define GAUGE_EMPTY_MV 3500
#define GAUGE_EMPTY_END_MV 3600
static volatile int s_empty;
int ayaneo_gauge_empty(void) { return s_empty; }

int ayaneo_gauge_sample(void)
{
	int chr = pmic_upmu_get_rgs_chrdet() ? 1 : 0;
	int ok = 0, cur, vbat, ocv, soc_x10;
	long sum = 0; int i;
	unsigned int drawn, r, now = gpt4_get_current_tick();

	/* the menus and the charging screen call this freely: one real sample per 2 s is plenty
	 * (each costs a few ms of auxadc and pwrap on the calling thread) */
	if (s_samples && now - s_last_tick < 26000000u) return ayaneo_gauge_pct();
	s_last_tick = now;
	if (s_samples) s_up_ms += (now - s_up_tick) / 13000u;   /* wrap safe: samples come at least every 10 s */
	s_up_tick = now;

	for (i = 0; i < 4; i++) {
		int v = get_bat_sense_volt(1);
		if (v < 2500) return ayaneo_gauge_pct();   /* a failed read: no console runs on so little */
		sum += v;
	}
	vbat = (int)(sum / 4);
	if (chr || vbat > GAUGE_EMPTY_END_MV) s_empty = 0;
	else if (vbat < GAUGE_EMPTY_MV) s_empty = 1;
	cur = fg_current_ma(&ok);
	if (!ok) cur = s_cur_ma;   /* keep the previous reading */
	/* open circuit voltage: the terminal voltage plus the drop over the internal resistance
	 * (a discharge current lowers the terminal voltage, a charge current raises it) */
	/* the pack's effective resistance is the board's (GAUGE_R_EFF_MOHM, measured on it) */
	drawn = drawn_for_ocv(vbat * 10);
	r = resistance_at(drawn); (void)r;
	ocv = vbat + (int)((long long)cur * (long long)(cur < 0 ? GAUGE_R_CHG_MOHM : GAUGE_R_EFF_MOHM) / 1000LL);
	drawn = drawn_for_ocv(ocv * 10);
	soc_x10 = (int)((long long)(GAUGE_QMAX_01MAH - drawn) * 1000LL / GAUGE_QMAX_01MAH);
	soc_x10 = soc_x10 * 100 / GAUGE_PSEUDO100;
	if (soc_x10 > 1000) soc_x10 = 1000;
	if (soc_x10 < 0) soc_x10 = 0;

	s_vbat_mv = vbat; s_cur_ma = cur; s_ocv_mv = ocv; s_cur_ok = ok; s_soc_raw_x10 = soc_x10;
	/* a charger change restarts the current average and releases the shown figure: the
	 * average must not pass through zero on the way from charge to discharge (an estimate
	 * divided by a near zero current read as days) */
	if (chr != s_chr_prev) { s_chr_prev = chr; s_pct_shown = -1; s_cur_n = 0; }
	/* Coulomb counting steered by the voltage: the fuel gauge current integrated over the
	 * sample interval moves the figure (500 mA on a 4000 mAh pack is 1 % every 4.8 minutes),
	 * and the open circuit estimate pulls it back slowly, harder when the current is small
	 * (then the voltage is trustworthy), so the two never drift apart for long. At the top of
	 * the curve the voltage alone is too flat to show the first percents going. */
	if (s_samples == 0) {
		s_soc_filt_x10 = soc_x10;
		s_soc_cc_x1000 = soc_x10 * 100;
		s_cc_last_tick = now;
	} else {
		unsigned int dt = now - s_cc_last_tick;                   /* 13 MHz ticks */
		int blend = (cur > -150 && cur < 150) ? 8 : 64;
		s_cc_last_tick = now;
		if (dt > 13000000u * 60u) dt = 13000000u * 60u;            /* a gap: count at most a minute */
		if (ok) {
			/* thousandths of a percent of the shown scale (100 % = GAUGE_PSEUDO100 % of QMAX):
			 * mA * ms * 100000 / (mAh * 3600000); the remainder carries to the next sample, so a
			 * small current is not rounded away */
			const long long den = (long long)GAUGE_QMAX_01MAH * GAUGE_PSEUDO100 / 100 * 360000LL;
			long long d;
			s_cc_num += (long long)cur * (long long)(dt / 13000u) * 100000LL;
			d = s_cc_num / den;
			s_cc_num -= d * den;
			s_soc_cc_x1000 -= (int)d;
		}
		/* After a charge the voltage relaxes for an hour or so and reads high: from a charge
		 * current above 150 mA until an hour after the last one, the count leads and the voltage
		 * pulls with a time constant of an hour (the remainder carries). The charger's end of
		 * charge pins the count at full (battery_read, ayaneo_gauge_set_full). */
		if (ok && cur < -150) s_relax_from_ms = s_up_ms ? s_up_ms : 1u;
		if (s_relax_from_ms && s_up_ms - s_relax_from_ms < GAUGE_RELAX_MS) {
			long long p;
			s_pull_num += (long long)(soc_x10 * 100 - s_soc_cc_x1000) * (long long)(dt / 13000u);
			p = s_pull_num / 3600000LL;
			s_pull_num -= p * 3600000LL;
			s_soc_cc_x1000 += (int)p;
		} else
			s_soc_cc_x1000 += (soc_x10 * 100 - s_soc_cc_x1000) / blend;
		if (s_soc_cc_x1000 > 100000) s_soc_cc_x1000 = 100000;
		if (s_soc_cc_x1000 < 0) s_soc_cc_x1000 = 0;
		s_soc_filt_x10 = (s_soc_cc_x1000 + 50) / 100;
	}
	if (ok) {
		if (s_cur_n == 0) s_cur_avg_ma = cur;
		else if (s_cur_n < 4) s_cur_avg_ma += (cur - s_cur_avg_ma) / 2;   /* settle fast after a change */
		else s_cur_avg_ma += (cur - s_cur_avg_ma) / 8;                    /* then about a minute at 10 s */
		s_cur_n++;
	}
	s_samples++;
	{
		unsigned int t_s = s_up_ms / 1000u;
		if (s_hist_n == 0 || t_s - s_hist_last_s >= 60u) {
			unsigned int k = s_hist_n % GAUGE_HIST;
			s_hist[k].t_s = t_s; s_hist[k].vbat = (short)vbat; s_hist[k].cur = (short)cur;
			s_hist[k].pct = (signed char)((s_soc_filt_x10 + 5) / 10); s_hist[k].chr = (signed char)chr;
			s_hist_n++; s_hist_last_s = t_s;
		}
	}
	{	/* only up while the battery takes charge, only down while it gives it (on battery, or a
		 * charger weaker than the load: a PC port, 2026-12-09), held near zero; Battery care
		 * holding the charge is not charging */
		extern int ayaneo_charger_held(void) __attribute__((weak));
		int p = (s_soc_filt_x10 + 5) / 10;
		if (s_pct_shown < 0) s_pct_shown = p;
		else if (chr && !(ayaneo_charger_held && ayaneo_charger_held()) && s_cur_avg_ma < -20) { if (p > s_pct_shown) s_pct_shown = p; }
		else if (!chr || s_cur_avg_ma > 20) { if (p < s_pct_shown) s_pct_shown = p; }
	}
	return s_pct_shown;
}

int ayaneo_gauge_pct(void)        { return s_pct_shown < 0 ? 50 : s_pct_shown; }
/* the charger reports the pack full: pin the count there */
void ayaneo_gauge_set_full(void)  { s_soc_cc_x1000 = 100000; s_soc_filt_x10 = 1000; if (s_pct_shown >= 0) s_pct_shown = 100; }

/* Minutes left on battery (discharging) or minutes to full (charging), -1 when unknown
 * (no current reading yet, or a draw too small to divide by). */
int ayaneo_gauge_minutes(int *to_full)
{
	int cur = s_cur_avg_ma, pct = ayaneo_gauge_pct();
	long long mah;
	if (s_cur_n < 3) return -1;                    /* three readings since the last charger change */
	if (cur > 20) {                                /* discharging */
		if (to_full) *to_full = 0;
		mah = (long long)GAUGE_QMAX_01MAH * GAUGE_PSEUDO100 / 100 * pct / 1000;   /* mAh usable left */
		return (int)(mah * 60 / cur);
	}
	if (cur < -20) {                               /* charging */
		if (to_full) *to_full = 1;
		mah = (long long)GAUGE_QMAX_01MAH * GAUGE_PSEUDO100 / 100 * (100 - pct) / 1000;
		return (int)(mah * 60 / (-cur));
	}
	return -1;
}

/* oem gauge */
int ayaneo_gauge_report(char *out, int n)
{
	int tf = 0, m = ayaneo_gauge_minutes(&tf);
	if (n < 0)   /* second line */
		return snprintf(out, -n, "gauge: shown=%d avg=%d mA min=%d%s n=%u/%u",
				s_pct_shown, s_cur_avg_ma, m, tf ? " to full" : "", s_samples, s_cur_n);
	return snprintf(out, n, "gauge: vbat=%d cur=%d%s ocv=%d raw=%d.%d filt=%d.%d",
			s_vbat_mv, s_cur_ma, s_cur_ok ? "" : "(stale)", s_ocv_mv, s_soc_raw_x10 / 10, s_soc_raw_x10 % 10,
			s_soc_filt_x10 / 10, s_soc_filt_x10 % 10);
}

/* oem gauge:hist - the history, oldest first, one entry per line through emit() */
void ayaneo_gauge_hist(void (*emit)(const char *line), char *buf, int n)
{
	unsigned int i, first = s_hist_n > GAUGE_HIST ? s_hist_n - GAUGE_HIST : 0;
	for (i = first; i < s_hist_n; i++) {
		unsigned int k = i % GAUGE_HIST;
		snprintf(buf, n, "%5us vbat=%d cur=%d pct=%d chr=%d", s_hist[k].t_s, s_hist[k].vbat, s_hist[k].cur, s_hist[k].pct, s_hist[k].chr);
		emit(buf);
	}
}
