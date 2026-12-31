#pragma once
/* HACK: inclusive time of a phase, to stderr at exit (one thread) */
#include <stdio.h>
#ifdef HACK_TIMED
struct HackPhase { const char *name; unsigned long long t = 0, n = 0; ~HackPhase() { if (n) fprintf(stderr, "PHASE %s %llu %llu\n", name, t, n); } };
struct HackIn { HackPhase &p; unsigned long long a = __builtin_ia32_rdtsc(); ~HackIn() { p.t += __builtin_ia32_rdtsc() - a; p.n++; } };
#else
struct HackPhase { const char *name; };
struct HackIn { HackPhase &p; };
#endif
