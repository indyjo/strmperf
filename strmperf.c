/*
 * strmperf.ttp - Measure scheduled GEMDOS Fread streaming performance on Atari ST.
 *
 * Supervisor entry is handled in start.c (Supexec); app_main() is the program body.
 */

#include <mint/osbind.h>
#include <mint/sysvars.h>

enum {
	ST_HZ200_TICKS_PER_SEC = 200,
	DEFAULT_CHUNK_SIZE = 256,
	DEFAULT_INTERVAL = 4,
	PROGRESS_BYTES = 128 * 1024,
	MAX_HIST_BUCKETS = 256,
	MAX_HIST_LINES = 18	/* console scrollback limit */
};

typedef struct {
	const char *path;
	long chunk_size;
	unsigned long interval;
} Config;

typedef struct {
	int tick_lo;
	int tick_hi;
	unsigned long count;
} HistSeg;

static void con_puts(const char *s)
{
	Cconws(s);
}

static void con_newline(void)
{
	Cconws("\r\n");
}

static void con_put_ulong(unsigned long n)
{
	char buf[11];
	char *p = buf + sizeof(buf);

	*--p = '\0';
	if (n == 0UL) {
		*--p = '0';
	} else {
		while (n > 0UL) {
			*--p = (char)('0' + (n % 10UL));
			n /= 10UL;
		}
	}
	con_puts(p);
}

static void con_put_long(long n)
{
	if (n < 0L) {
		con_puts("-");
		con_put_ulong((unsigned long)(-n));
	} else {
		con_put_ulong((unsigned long)n);
	}
}

static void con_put_ulong_2(unsigned long n)
{
	char s[3];

	s[0] = (char)('0' + ((n / 10UL) % 10UL));
	s[1] = (char)('0' + (n % 10UL));
	s[2] = '\0';
	con_puts(s);
}

static void con_put_fixed2(unsigned long hundredths)
{
	con_put_ulong(hundredths / 100UL);
	con_puts(".");
	con_put_ulong_2(hundredths % 100UL);
}

static void con_put_time(unsigned long ticks)
{
	const unsigned long hundredths = (ticks * 100UL) / (unsigned long)ST_HZ200_TICKS_PER_SEC;
	const unsigned long minutes = hundredths / 6000UL;
	const unsigned long seconds = (hundredths / 100UL) % 60UL;
	const unsigned long frac = hundredths % 100UL;

	con_put_ulong(minutes);
	con_puts(":");
	con_put_ulong_2(seconds);
	con_puts(".");
	con_put_ulong_2(frac);
}

static unsigned long throughput_hundredths(unsigned long bytes, unsigned long ticks)
{
	unsigned long hundredths;
	unsigned long rem;
	unsigned long scaled;

	/* (bytes * 20000) / ticks without a widening multiply. */
	hundredths = (bytes / ticks) * 20000UL;
	rem = bytes % ticks;
	scaled = rem * 200UL;
	hundredths += (scaled / ticks) * 100UL;
	hundredths += ((scaled % ticks) * 100UL) / ticks;
	return hundredths;
}

static void con_put_throughput(unsigned long bytes, unsigned long ticks)
{
	if (ticks == 0UL || bytes == 0UL) {
		con_puts("0.00");
		return;
	}

	con_put_fixed2(throughput_hundredths(bytes, ticks));
}

static int parse_ulong(const char *s, unsigned long *out)
{
	unsigned long v = 0;

	if (!s || !*s)
		return 0;
	while (*s >= '0' && *s <= '9') {
		v = v * 10UL + (unsigned long)(*s - '0');
		++s;
	}
	if (*s)
		return 0;
	*out = v;
	return 1;
}

static const char *opt_value(const char *arg, const char *next_arg, char key)
{
	if (arg[0] != '-' || arg[1] != key)
		return 0;
	if (arg[2] == '\0')
		return next_arg;	/* -b 512 */
	if (arg[2] >= '0' && arg[2] <= '9')
		return arg + 2;	/* -b512 */
	return 0;
}

static int parse_config(int argc, char **argv, Config *cfg)
{
	int i;

	cfg->path = 0;
	cfg->chunk_size = DEFAULT_CHUNK_SIZE;
	cfg->interval = (unsigned long)DEFAULT_INTERVAL;

	for (i = 0; i < argc; ++i) {
		const char *val;
		unsigned long n;

		val = opt_value(argv[i], (i + 1 < argc) ? argv[i + 1] : 0, 'b');
		if (val) {
			if (!parse_ulong(val, &n) || n == 0UL || n > 65536UL)
				return 0;
			cfg->chunk_size = (long)n;
			if (val != argv[i] + 2)
				++i;	/* consumed separate argv slot for -b 512 */
			continue;
		}

		val = opt_value(argv[i], (i + 1 < argc) ? argv[i + 1] : 0, 'i');
		if (val) {
			if (!parse_ulong(val, &n) || n == 0UL)
				return 0;
			cfg->interval = n;
			if (val != argv[i] + 2)
				++i;	/* consumed separate argv slot for -i 4 */
			continue;
		}

		if (argv[i][0] == '-')
			return 0;

		if (!cfg->path)
			cfg->path = argv[i];
	}

	return cfg->path != 0 && cfg->path[0] != '\0';
}

static unsigned long read_hz200(void)
{
	return *_hz_200;
}

static void wait_until(unsigned long deadline)
{
	/* Busy-wait on 200 Hz counter; deadline comparison wraps safely on long horizon. */
	while ((long)(read_hz200() - deadline) < 0)
		;
}

static void print_progress(unsigned long milestone_bytes, unsigned long segment_bytes, unsigned long segment_ticks)
{
	con_puts("Read ");
	con_put_ulong(milestone_bytes >> 10);
	con_puts(" kB. Avg ");
	con_put_throughput(segment_bytes, segment_ticks);
	con_puts(" B/s.");
	con_newline();
}

static void print_read_summary(long full_reads, long partial_reads, long partial_bytes, long chunk_size)
{
	con_put_long(full_reads);
	con_puts(" reads of ");
	con_put_long(chunk_size);
	con_puts(" B");
	if (partial_reads > 0) {
		con_puts(", ");
		con_put_long(partial_reads);
		con_puts(" read of ");
		con_put_long(partial_bytes);
		con_puts(" B");
	}
	con_puts(".");
	con_newline();
}

static void wait_keypress(void)
{
	con_newline();
	con_puts("Press key...");
	(void)Crawcin();
	con_newline();
}

static int build_hist_segments(const unsigned long *hist, int hist_len, HistSeg *segs)
{
	int n = 0;
	int i;

	for (i = 0; i < hist_len; ++i) {
		if (hist[i] == 0UL)
			continue;
		segs[n].tick_lo = i;
		segs[n].tick_hi = i;
		segs[n].count = hist[i];
		++n;
	}
	return n;
}

static void compress_hist_segments(HistSeg *segs, int *pn)
{
	int n = *pn;

	while (n > MAX_HIST_LINES) {
		unsigned long best_sum = 0UL;
		int best_i = 0;
		int i;
		int found = 0;

		/* Merge adjacent pair with lowest combined count until <= MAX_HIST_LINES. */
		for (i = 0; i < n - 1; ++i) {
			const unsigned long sum = segs[i].count + segs[i + 1].count;

			if (!found || sum < best_sum) {
				best_sum = sum;
				best_i = i;
				found = 1;
			}
		}

		segs[best_i].tick_hi = segs[best_i + 1].tick_hi;
		segs[best_i].count = best_sum;
		for (i = best_i + 1; i < n - 1; ++i) {
			segs[i].tick_lo = segs[i + 1].tick_lo;
			segs[i].tick_hi = segs[i + 1].tick_hi;
			segs[i].count = segs[i + 1].count;
		}
		--n;
	}
	*pn = n;
}

static void print_hist_segments(const HistSeg *segs, int n)
{
	int i;

	for (i = 0; i < n; ++i) {
		con_puts("  ");
		con_put_long((long)segs[i].tick_lo);
		if (segs[i].tick_lo != segs[i].tick_hi) {
			con_puts("-");
			con_put_long((long)segs[i].tick_hi);
		}
		con_puts(" ticks: ");
		con_put_ulong(segs[i].count);
		con_puts(" times");
		con_newline();
	}
}

static void usage(void)
{
	con_puts("Usage: strmperf.ttp [-b N] [-i N] <file>");
	con_newline();
	con_puts("  -b  chunk bytes (default 256)");
	con_newline();
	con_puts("  -i  interval ticks (default 4)");
	con_newline();
}

static int run_benchmark(const char *path, long chunk_size, unsigned long interval)
{
	short handle;
	unsigned char *buf;
	unsigned long hist[MAX_HIST_BUCKETS];
	HistSeg segs[MAX_HIST_BUCKETS];
	int n_segs;
	unsigned long total_bytes = 0;
	unsigned long elapsed_ticks;
	unsigned long next_progress;
	unsigned long deadline;
	unsigned long start_ticks;
	unsigned long progress_ticks;
	long full_reads = 0;
	long partial_reads = 0;
	long partial_bytes = 0;
	int i;

	for (i = 0; i < (int)MAX_HIST_BUCKETS; ++i)
		hist[i] = 0UL;

	buf = (unsigned char *)Malloc((long)chunk_size);
	if (!buf) {
		con_puts("error: out of memory");
		con_newline();
		return 1;
	}

	handle = Fopen(path, FO_READ);
	if (handle < 0) {
		con_puts("error: cannot open file");
		con_newline();
		Mfree(buf);
		return 1;
	}

	con_puts("file: ");
	con_puts(path);
	con_newline();
	con_puts("chunk: ");
	con_put_long(chunk_size);
	con_puts(" bytes");
	con_newline();
	con_puts("interval: ");
	con_put_ulong(interval);
	con_puts(" ticks (");
	con_put_ulong(interval * 5UL);
	con_puts(" ms)");
	con_newline();
	con_puts("reading...");
	con_newline();
	con_newline();

	start_ticks = read_hz200();
	deadline = start_ticks;
	progress_ticks = start_ticks;
	next_progress = (unsigned long)PROGRESS_BYTES;

	for (;;) {
		long nread;
		unsigned long read_start;
		unsigned long read_end;
		unsigned long duration;

		wait_until(deadline);
		read_start = read_hz200();

		nread = Fread(handle, chunk_size, buf);
		if (nread <= 0)
			break;

		read_end = read_hz200();
		duration = read_end - read_start;
		if (duration >= (unsigned long)MAX_HIST_BUCKETS)
			duration = (unsigned long)MAX_HIST_BUCKETS - 1UL;
		++hist[duration];

		if (nread == chunk_size)
			++full_reads;
		else {
			partial_reads = 1;
			partial_bytes = nread;	/* short final read at EOF */
		}

		total_bytes += (unsigned long)nread;
		while (total_bytes >= next_progress) {
			const unsigned long now = read_hz200();
			const unsigned long seg_ticks = now - progress_ticks;

			print_progress(next_progress, (unsigned long)PROGRESS_BYTES, seg_ticks);
			progress_ticks = now;
			next_progress += (unsigned long)PROGRESS_BYTES;
		}

		/* Next read at least interval ticks after this read started. */
		deadline = read_start + interval;
	}

	elapsed_ticks = read_hz200() - start_ticks;
	Fclose(handle);
	Mfree(buf);

	con_puts("done.");
	con_newline();
	con_newline();

	print_read_summary(full_reads, partial_reads, partial_bytes, chunk_size);

	con_puts("Total time: ");
	con_put_time(elapsed_ticks);
	con_newline();

	con_puts("Average throughput: ");
	con_put_throughput(total_bytes, elapsed_ticks);
	con_puts(" B/s");
	con_newline();
	con_newline();

	con_puts("histogram:");
	con_newline();
	n_segs = build_hist_segments(hist, (int)MAX_HIST_BUCKETS, segs);
	compress_hist_segments(segs, &n_segs);
	print_hist_segments(segs, n_segs);

	wait_keypress();
	return 0;
}

int app_main(int argc, char **argv)
{
	Config cfg;
	int rc;

	if (!parse_config(argc, argv, &cfg)) {
		usage();
		wait_keypress();
		rc = 1;
	} else {
		rc = run_benchmark(cfg.path, cfg.chunk_size, cfg.interval);
	}

	return rc;
}
