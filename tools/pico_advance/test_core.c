/* The built core (armgba-pico.blob) on 32 bit ARM, loaded as the LK does it (the workflow's build job, qemu-arm):
 * a state brings its BIOS, which is what cores/armGBA-pico.patch adds and Link needs. The game asks its BIOS for the
 * picture's colour, over and over. One console has a BIOS that says red, the other one that says blue: the red one's
 * state loaded into the blue console goes on red.
 * PA_BREAK=1 does not load it: that run must fail. test_core <blob> */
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

/* the game: forced blank off, then for ever: swi 0, its answer is the backdrop's colour */
static const unsigned int k_game[] = { 0xE3A05404, 0xE3A00000, 0xE1C500B0, 0xE3A04405, 0xEF000000, 0xE1C400B0, 0xEAFFFFFC };

/* a console: the core as the LK loads it, the game started with a BIOS whose swi answers with a colour */
static void console(const char *path, int red)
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
	memcpy(rom + 0xC0, k_game, sizeof k_game);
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

int main(int argc, char **argv)
{
	unsigned char *state = mmap(0, 1u << 20, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	unsigned int before, after;
	int red;
	if (argc < 2 || state == MAP_FAILED)
		die("test_core <blob>");
	fflush(stdout);
	if ((red = fork()) == 0) {
		console(argv[1], 1);
		if (g->state_size() > 1u << 20 || colour() != RED)
			die("the red console is not red");
		g->state_save(state);
		_exit(0);
	}
	if (waitpid(red, &red, 0) < 0 || red != 0)
		die("the red console failed");
	console(argv[1], 0);
	before = colour();
	if (!getenv("PA_BREAK"))
		g->state_load(state);
	after = colour();
	printf("core version %u, the state's mark %u: blue is %04x, with the red console's state %04x\n",
	       g->version, ((const unsigned int *)(void *)state)[2], before, after);
	fflush(stdout);
	/* (the mark: the LK reads it to tell the other console that its states have their BIOS) */
	_exit(!(before == BLUE && after == RED && (((const unsigned int *)(void *)state)[2] & 1u)));
}
