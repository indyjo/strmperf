#include <compiler.h>
#include <mint/basepage.h>
#include <mint/osbind.h>

extern int app_main(int argc, char **argv);

static BASEPAGE *st_basepage;

static void st_set_basepage(BASEPAGE *pb);
static long st_main_super(void);

/*
 * TOS enters at the first text-segment instruction. GCC may emit other functions
 * before a C "start" even when it is written first, so _start is asm-only.
 */
__asm__(
	".text\n"
	".globl _start\n"
"_start:\n"
	"jbra _st_program_start\n"
);

static void st_set_basepage(BASEPAGE *pb)
{
	st_basepage = pb;
}

static long st_main_super(void)
{
	unsigned char cmdlen;
	char line[128];
	char *argv[16];
	int argc = 0;
	char *p;
	int i;

	/* TOS cmdline: p_cmdlin[0] = length, p_cmdlin[1..] = text (often leading space). */
	cmdlen = (unsigned char)st_basepage->p_cmdlin[0];
	if (cmdlen > 127)
		cmdlen = 127;
	for (i = 0; i < (int)cmdlen; ++i)
		line[i] = st_basepage->p_cmdlin[1 + i];
	line[cmdlen] = '\0';

	p = line;
	while (*p == ' ' || *p == '\t')
		++p;

	/* Split into argc/argv; app_main avoids GCC's hosted __main hook in main(). */
	while (*p && argc < 16) {
		argv[argc++] = p;
		while (*p && *p != ' ' && *p != '\t')
			++p;
		if (*p) {
			*p++ = '\0';
			while (*p == ' ' || *p == '\t')
				++p;
		}
	}

	return (long)app_main(argc, argv);
}

__attribute__((noreturn)) void st_program_start(BASEPAGE *pb)
{
	/* Keep only what we need plus 32 KiB stack (see newsp below). */
	unsigned long newsize = sizeof(BASEPAGE) + pb->p_tlen + pb->p_dlen + pb->p_blen + 32768UL;

	if (Mshrink(pb, newsize) != 0) {
		Pterm(42);
		__builtin_unreachable();
	}

	{
		char *newsp = (char *)pb + newsize - 128;

		/* Stack grows down from top of retained TPA. */
		__asm__ __volatile__("\tmovel    %0,%%sp\n" : : "r"(newsp) : "cc" AND_MEMORY);
	}

	st_set_basepage(pb);
	/* Run main in supervisor mode: low RAM sysvars fault in MiNT user mode. */
	Pterm((short)Supexec((long (*)(void))st_main_super));
	__builtin_unreachable();
}
