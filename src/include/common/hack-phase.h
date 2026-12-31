#pragma once
/* HACK: inclusive time of a phase, to stderr at exit (one thread) */
#include <stdio.h>
static inline unsigned long long hack_clock() { unsigned lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return static_cast<unsigned long long>(hi) << 32 | lo; }
#ifdef HACK_TIMED
struct HackPhase { const char *name; unsigned long long t = 0, n = 0; ~HackPhase() { if (n) fprintf(stderr, "PHASE %s %llu %llu\n", name, t, n); } };
struct HackIn { HackPhase &p; unsigned long long a = hack_clock(); ~HackIn() { p.t += hack_clock() - a; p.n++; } };
#else
struct HackPhase { const char *name; };
struct HackIn { HackPhase &p; };
#endif
