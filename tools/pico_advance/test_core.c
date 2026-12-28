/* The built core (armgba-pico.blob) on 32 bit ARM, loaded as the LK does it (the workflow's build job, qemu-arm): the
 * changes of cores/armGBA-pico.patch. Each check is a small game, and its answer is the picture's colour.
 * A state brings its BIOS, which Link needs: the game asks its BIOS for the colour, over and over. One console has a
 * BIOS that says red, the other one that says blue: the red one's state loaded into the blue console goes on red.
 * Rewritten code reads every flag, and a wait for a timer is skipped to the cycle: k_flags and k_timers below.
 * PA_BREAK=1 does not load the state: that run must fail. test_core <blob> */
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../../emu/gba/gba_core_abi.h"

#define SLOT		0x4E400000u		/* where the LK has the core, and the core its memory */
#define SLOT_SIZE	0x00400000u
#define ARENA		0x50000000u
#define ARENA_SIZE	(128u << 20)
#define RED		0xF800u
#define BLUE		0x001Fu

static const struct gba_core_exports *g;
static sem_t s_cpu, s_main;

static void sound(const short *s, unsigned n) { (void)s; (void)n; }
static long seconds(void) { return 1766000000L; }
static void yield_to_main(void) { sem_post(&s_main); sem_wait(&s_cpu); }
static unsigned int ms(void) { static unsigned int t; return t += 16; }
static const struct gba_core_imports s_imports = { sound, seconds, yield_to_main, ms };
static void *cpu(void *arg) { sem_wait(&s_cpu); g->cpu_loop(); return arg; }

static void die(const char *why) { printf("!! %s\n", why); exit(2); }

/* the games, in the cartridge's ARM code */
#define GAME(name, code) \
	extern const unsigned int name[], name##_end[]; \
	__asm__(".pushsection .rodata\n.syntax unified\n.arm\n.balign 4\n" #name ":\n" code #name "_end:\n.popsection\n")

GAME(k_bios,
	"	mov	r4, #0x04000000\n"
	"	mov	r0, #0\n"
	"	strh	r0, [r4]\n"			/* forced blank off */
	"	mov	r4, #0x05000000\n"
	"1:	swi	0\n"
	"	strh	r0, [r4]\n"
	"	b	1b\n");

/* a routine in work RAM whose second word is rewritten: two forms by turns, then a new one, which reads the carry of the
 * instruction before it. That is 1 the first time and 0 the second, and the other way round before the routine. Blue:
 * the new form saw the right carry both times */
GAME(k_flags,
	"	mov	r5, #0x03000000\n"
	"	mov	r6, #0\n"			/* wrong carries */
	"	mov	r7, #0\n"
	"	mov	r9, #1\n"			/* the right carry */
	"1:	adr	r0, 4f\n"
	"	ldmia	r0, {r0-r3}\n"
	"	stmia	r5, {r0-r3}\n"
	"	mov	r8, #64\n"
	"2:	adr	r0, 5f\n"
	"	and	r1, r8, #1\n"
	"	ldr	r0, [r0, r1, lsl #2]\n"
	"	str	r0, [r5, #4]\n"
	"	mov	lr, pc\n"
	"	bx	r5\n"
	"	subs	r8, r8, #1\n"
	"	bne	2b\n"
	"	ldr	r0, 6f\n"
	"	str	r0, [r5, #4]\n"
	"	rsbs	r2, r9, #0\n"
	"	mov	lr, pc\n"
	"	bx	r5\n"
	"	cmp	r3, r9\n"
	"	addne	r6, r6, #1\n"
	"	add	r5, r5, #256\n"
	"	subs	r9, r9, #1\n"
	"	bpl	1b\n"
	"	mov	r4, #0x04000000\n"
	"	mov	r0, #0\n"
	"	strh	r0, [r4]\n"
	"	mov	r4, #0x05000000\n"
	"	cmp	r6, #0\n"
	"	moveq	r0, #0x7C00\n"
	"	movne	r0, #0x1F\n"
	"	strh	r0, [r4]\n"
	"3:	b	3b\n"
	"4:	movs	r2, r9, lsr #1\n"		/* the routine: the carry is bit 0 of r9 */
	"	adds	r3, r7, r7\n"
	"	mov	r12, r3\n"
	"	bx	lr\n"
	"5:	adds	r3, r7, r7\n"
	"	subs	r3, r7, r7\n"
	"6:	adcs	r3, r7, r7\n");

/* 512 waits of the same length for a timer's count, by turns in a loop of one block and in one with a call, and the
 * cartridge's wait states change every 16 waits. Another timer counts how many cycles each one took, and their sum is the
 * colour: WAITED, as armGBA has it without its recompiler */
#define WAITED		0xF382u
GAME(k_timers,
	"	mov	r4, #0x04000000\n"
	"	mov	r0, #0\n"
	"	strh	r0, [r4]\n"
	"	add	r6, r4, #0x200\n"
	"	mov	r0, #0x20\n"
	"	strh	r0, [r6]\n"			/* timer 2's interrupt, masked: a loop is looked at when enough events meet it */
	"	add	r7, r4, #0x100\n"
	"	mov	r0, #0x00C00000\n"
	"	orr	r0, r0, #0xFE00\n"
	"	str	r0, [r7, #8]\n"			/* timer 2: every 512 cycles */
	"	mov	r9, #0x02000000\n"		/* the waits so far, then each one's cycles */
	"	mov	r0, #0\n"
	"	str	r0, [r9]\n"
	"1:	ldr	r0, [r9]\n"
	"	mov	r1, #0x4000\n"			/* the prefetch on, as games have it */
	"	tst	r0, #16\n"
	"	orrne	r1, r1, #8\n"
	"	strh	r1, [r6, #4]\n"
	"	mov	r1, #0\n"
	"	str	r1, [r7]\n"
	"	str	r1, [r7, #4]\n"
	"	mov	r1, #0x80\n"
	"	strh	r1, [r7, #6]\n"			/* timer 1: a count is a cycle */
	"	mov	r1, #0x83\n"
	"	strh	r1, [r7, #2]\n"			/* timer 0, waited for: a count is 1024 cycles */
	"	tst	r0, #1\n"
	"	mov	r0, #0\n"
	"	mov	r1, #3\n"
	"	bne	3f\n"
	"2:	ldrh	r0, [r7]\n"
	"	cmp	r0, r1\n"
	"	bne	2b\n"
	"	b	4f\n"
	"3:	mov	lr, pc\n"
	"	b	7f\n"
	"	cmp	r0, r1\n"
	"	beq	4f\n"
	"	b	3b\n"
	"4:	ldrh	r0, [r7, #4]\n"
	"	ldr	r1, [r9]\n"
	"	add	r1, r1, #1\n"
	"	str	r1, [r9]\n"
	"	str	r0, [r9, r1, lsl #2]\n"
	"	cmp	r1, #512\n"
	"	bne	1b\n"
	"	mov	r0, #0\n"
	"5:	ldr	r2, [r9, r1, lsl #2]\n"
	"	add	r0, r2, r0, ror #27\n"
	"	subs	r1, r1, #1\n"
	"	bne	5b\n"
	"	eor	r0, r0, r0, lsr #15\n"
	"	bic	r0, r0, #0x8000\n"
	"	mov	r4, #0x05000000\n"
	"	strh	r0, [r4]\n"
	"6:	b	6b\n"
	"7:	ldrh	r0, [r7]\n"
	"	bx	lr\n");

/* a console: the core as the LK loads it, the game started with a BIOS whose swi answers with a colour */
static void console(const char *path, const unsigned int *game, const unsigned int *end, int red)
{
	static unsigned int bios[4096], blob[SLOT_SIZE / 4];
	unsigned char *rom;
	pthread_t t;
	FILE *f = fopen(path, "rb");
	size_t n = f ? fread(blob, 1, sizeof blob, f) : 0;
	unsigned int i;
	if (n < 64 || blob[0] != GBA_CORE_ABI_MAGIC || blob[3] > n || blob[4] > SLOT_SIZE)
		die("not a core");
	if (mmap((void *)SLOT, SLOT_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED ||
	    mmap((void *)ARENA, ARENA_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED)
		die("no memory at the console's addresses");
	memcpy((void *)SLOT, blob, blob[3]);
	__builtin___clear_cache((char *)SLOT, (char *)SLOT + blob[4]);
	g = ((gba_core_blob_init_fn)(void *)(SLOT + blob[2]))(&s_imports);
	if (!g || g->magic != GBA_CORE_ABI_MAGIC || g->core_init((void *)ARENA, ARENA_SIZE) != 0)
		die("the core does not start");
	for (i = 0; i < 16; i++) bios[i] = 0xEAFFFFFE;			/* b . */
	bios[2] = 0xEA00000C;						/* swi: b 0x40 */
	bios[16] = red ? 0xE3A0001F : 0xE3A00B1F;			/* mov r0, #the colour */
	bios[17] = 0xE1B0F00E;						/* movs pc, lr */
	rom = g->rom_ptr();
	memset(rom, 0, 65536);
	*(unsigned int *)(void *)rom = 0xEA00002E;			/* b 0xC0, past the header */
	memcpy(rom + 0xC0, game, (size_t)(end - game) * sizeof *game);
	if (g->core_start(65536, bios) != 0)
		die("the game does not start");
	sem_init(&s_cpu, 0, 0);
	sem_init(&s_main, 0, 0);
	pthread_create(&t, 0, cpu, 0);
}

/* the picture's colour after some frames */
static unsigned int colour(void)
{
	int i;
	for (i = 0; i < 10; i++) {
		g->pre_frame();
		sem_post(&s_cpu);
		sem_wait(&s_main);
		g->post_frame();
	}
	return g->screen()[240 * 80 + 120];
}

/* a console of its own plays a game to its end: is that its colour? */
static int shows(const char *path, const char *name, const unsigned int *game, const unsigned int *end, unsigned int right)
{
	int p;
	fflush(stdout);
	if ((p = fork()) == 0) {
		unsigned int c;
		console(path, game, end, 0);
		c = colour();
		printf("%s: the picture is %04x, right is %04x\n", name, c, right);
		fflush(stdout);
		_exit(c != right);
	}
	return waitpid(p, &p, 0) > 0 && p == 0;
}

int main(int argc, char **argv)
{
	unsigned char *state = mmap(0, 1u << 20, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	unsigned int before, after;
	int red, games;
	if (argc < 2 || state == MAP_FAILED)
		die("test_core <blob>");
	games = shows(argv[1], "flags", k_flags, k_flags_end, BLUE);
	games &= shows(argv[1], "timers", k_timers, k_timers_end, WAITED);
	fflush(stdout);
	if ((red = fork()) == 0) {
		console(argv[1], k_bios, k_bios_end, 1);
		if (g->state_size() > 1u << 20 || colour() != RED)
			die("the red console is not red");
		g->state_save(state);
		_exit(0);
	}
	if (waitpid(red, &red, 0) < 0 || red != 0)
		die("the red console failed");
	console(argv[1], k_bios, k_bios_end, 0);
	before = colour();
	if (!getenv("PA_BREAK"))
		g->state_load(state);
	after = colour();
	printf("core version %u, the state's mark %u: blue is %04x, with the red console's state %04x\n",
	       g->version, ((const unsigned int *)(void *)state)[2], before, after);
	fflush(stdout);
	/* (the mark: not 0, or the LK does not link; not 1, or 1.3.0's LK takes this core for its own) */
	_exit(!(games && before == BLUE && after == RED && ((const unsigned int *)(void *)state)[2] == 2u));
}
