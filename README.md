# strmperf

Tiny Atari ST benchmark for scheduled file reads. Instead of reading for maximum throughput, it pulls small chunks from a file at a fixed minimum rate using GEMDOS `Fread`. Useful for comparing floppy drives, hard disks, RAM disks, or TOS/MiNT setups when data must arrive at a steady pace (for example, streaming audio).

Console output uses TOS calls only (`Cconws`, `Crawcin`) — no MiNT libc stdio. The stripped binary is less than **3 KB**.

## Usage

```
strmperf.ttp [-b N] [-i N] <file>
```

| Option | Meaning | Default |
|--------|---------|---------|
| `-b N` | Read chunk size in bytes | 256 |
| `-i N` | Minimum interval between read *starts*, in 200 Hz ticks | 4 (20 ms) |

Examples:

```
strmperf.ttp D:\DATA\GENERAL.MIX
strmperf.ttp -b512 -i8 C:\TEMP\TEST.BIN
```

### Scheduling

Each read is scheduled one interval after the previous read *started* (`deadline = read_start + interval`). Pacing is measured from read starts, not read ends.

- If a read finishes in less than one interval, the loop waits until the deadline before starting the next read.
- If a read lasts at least one interval, the deadline is already past when the loop continues, so the next read begins as soon as the current one finishes.
- Missed slots are not replayed — there is no burst of extra reads to catch up.

The first read starts immediately.

## Output

On start:

```
file: D:\DATA\GENERAL.MIX
chunk: 256 bytes
interval: 4 ticks (20 ms)
reading...
```

Every 128 kB while reading (throughput for that block only):

```
Read 128 kB. Avg 2560.25 B/s.
Read 256 kB. Avg 2571.00 B/s.
```

At EOF:

```
done.

3280 reads of 256 B.
Total time: 01:24.62
Average throughput: 9927.18 B/s

histogram:
  0 ticks: 2712 times
  1-2 ticks: 1612 times
  ...
```

The histogram shows how long each `Fread` took, in 200 Hz ticks (capped at 255). If more than 18 buckets would be printed, adjacent pairs with the lowest combined count are merged until the list fits on screen.

The program waits for a key press before exiting so the summary stays visible:

```
Press key...
```

## Build

Requires [m68k-atari-mint](https://github.com/m68k-atari-mint/m68k-atari-mint) GCC:

```bash
make
```

Defaults:

- `CROSS_PREFIX=$(HOME)/opt/cross-mint/bin`
- `-Os`, `-nostartfiles`, stripped `strmperf.ttp`

Override the toolchain path if needed:

```bash
make CROSS_PREFIX=/path/to/cross-mint/bin
```

Remove build artifacts with `make clean`.

## How it works

1. **`start.c`** — Minimal TOS entry (`Mshrink`, stack setup, `Supexec`). Parses `p_cmdlin` into `argc`/`argv` and calls `app_main()`. An asm `_start` stub must stay first in the text segment so it is not reordered ahead of the real entry point.
2. **`strmperf.c`** — Benchmark loop: wait until the scheduled tick, time each `Fread`, update progress and histogram, advance the deadline.

The entry point is named **`app_main`** instead of `main` so GCC does not inject the hosted `__main` hook (which would pull in most of MiNT libc and inflate the binary to ~50 KB).

`start.c` is reusable boilerplate for other small Atari ST tools (`st_set_basepage`, `st_main_super`, `st_program_start`).

Supervisor mode is entered via `Supexec` because the 200 Hz system timer at `$4BA` is not readable from user mode on MiNT.

## License

[The Unlicense](LICENSE) — public domain. Use for any purpose with no conditions.
