/* Unit test of port/reserve.h: reservations mapped where touched, threads
   touching one range at once, ranges given back and taken again, a low
   ulimit -v.  common-test: no-sanitize (the sanitizers' shadow memory lies
   in the zone, so their builds map reservations whole) */
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#ifndef _WIN32
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "check.h"
#include "common/region.h"
#include "port/memory.h"
#include "port/reserve.h"
#include "port/thread.h"

#define GIB ((size_t)1 << 30)
#define MIB ((size_t)1 << 20)

/* the threads write interleaved 4 KiB stripes of one fresh range */
enum { THREADS = 8, STRIPE = 4096, STRIPES_EACH = 4096 };
static unsigned char *shared_range;

static void stripe_writer(uintptr_t t)
{
	for (size_t i = 0; i < STRIPES_EACH; i++)
		memset(shared_range + (i * THREADS + t) * STRIPE, (int)(t + 1), STRIPE);
}

#ifndef _WIN32

static int child_status(void (*body)(void))
{
	pid_t p = fork();
	int st = 0;

	if (!p) {
		body();
		_exit(0);
	}
	waitpid(p, &st, 0);
	return st;
}

static void null_store(void)
{
	*(volatile int *)(uintptr_t)8 = 1; /* not in the zone: still a crash */
}

#ifndef __APPLE__
static void low_limit(void)
{
	struct rlimit rl = {256 * MIB, 256 * MIB};

	if (setrlimit(RLIMIT_AS, &rl))
		_exit(3);
	unsigned char *p = (unsigned char *)port::vaddress_reserve(64 * GIB);
	if (!p)
		_exit(4);
	memset(p, 7, 32 * MIB); /* front to back, as an arena */
	for (size_t i = 0; i < 64 * GIB; i += 4 * GIB) /* and scattered */
		p[i + 12345] = 1;
	if (p[32 * MIB - 1] != 7 || p[32 * MIB] != 0)
		_exit(5);
	_exit(0);
}
#endif

#endif

int main(void)
{
#ifndef _WIN32
	/* under ulimit -v 256 MiB a 64 GiB reservation works as far as touched
	   (first: the child inherits what the tests below map) */
	int st = 0;
#ifndef __APPLE__
	/* (Darwin does not enforce RLIMIT_AS) */
	puts("reserve-test: low_limit skipped on Darwin");
	st = child_status(low_limit);
	CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
#endif
#endif

	/* a big range reads zero, keeps what is written anywhere in it */
	unsigned char *p = (unsigned char *)port::vaddress_reserve(4 * GIB);
	CHECK(p != NULL);
	p[0] = 1;
	p[2 * GIB + 7] = 2;
	p[4 * GIB - 1] = 3;
	CHECK(p[0] == 1 && p[2 * GIB + 7] == 2 && p[4 * GIB - 1] == 3);
	CHECK(p[1] == 0 && p[GIB] == 0 && p[2 * GIB + 6] == 0);

	/* front to back: an arena */
	memset(p + 64, 0x5a, 96 * MIB);
	CHECK(p[64] == 0x5a && p[64 + 96 * MIB - 1] == 0x5a && p[64 + 96 * MIB] == 0);

	/* given back: reads zero again, the start of the range too */
	port::vaddress_drop(p, 128 * MIB);
	CHECK(p[64] == 0 && p[64 * MIB] == 0);
	p[100] = 9;
	CHECK(p[100] == 9);

#ifndef _WIN32
	/* read(2) into a page not touched fails, after port::vaddress_touch it works */
	int fd[2];
	CHECK(pipe(fd) == 0);
	unsigned char *q = (unsigned char *)port::vaddress_reserve(GIB);
	CHECK(write(fd[1], "hello", 5) == 5);
	port::vaddress_touch(q + 512 * MIB, 5);
	CHECK(read(fd[0], q + 512 * MIB, 5) == 5 && !memcmp(q + 512 * MIB, "hello", 5));
	close(fd[0]);
	close(fd[1]);
#endif

	/* threads touching the same range at once lose no write */
	shared_range = (unsigned char *)port::vaddress_reserve((size_t)THREADS * STRIPES_EACH * STRIPE);
	port::OwnedThread th[THREADS];
	for (uintptr_t t = 0; t < THREADS; t++)
		th[t] = port::OwnedThread(stripe_writer, t);
	for (int t = 0; t < THREADS; t++)
		th[t].join();
	size_t wrong = 0;
	for (size_t s = 0; s < (size_t)THREADS * STRIPES_EACH; s++)
		if (shared_range[s * STRIPE] != (unsigned char)(s % THREADS + 1) ||
		    shared_range[s * STRIPE + STRIPE - 1] != (unsigned char)(s % THREADS + 1))
			wrong++;
	CHECK(wrong == 0);

	/* ranges unmapped by their users are taken again: 64 TiB of 1 GiB
	   ranges does not fit the zone of a 47-bit host without that */
	unsigned char *first = NULL;
	for (int i = 0; i < 65536; i++) {
		unsigned char *r = (unsigned char *)port::vaddress_reserve(GIB);
		if (!r) {
			CHECK(r != NULL);
			break;
		}
		if (!first)
			first = r;
		CHECK(r[GIB / 2] == 0);
		r[GIB / 2] = 1;
		port::memory_unmap(r, GIB);
	}

#ifdef _WIN32
	/* what a region hands out has its pages before the first write, also
	   across and right after the end of a chunk (a read of one's own
	   memory does not fault, so it finds only what is there) */
	common::Region region = {};
	common::region_init(&region, port::vaddress_reserve(16 * MIB), 16 * MIB, "full");
	static const size_t sizes[] = {MIB - 39, 53, MIB - 14, 8, 3 * MIB, 24};
	for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
		const char *p = (const char *)common::region_push(&region, sizes[i], 1);
		char byte = 1;
		CHECK(port::memory_read_own(p, &byte, 1) == 1 && byte == 0);
		CHECK(port::memory_read_own(p + sizes[i] - 1, &byte, 1) == 1 && byte == 0);
	}
#endif

#ifndef _WIN32
	/* a fault outside the zone is still the program's */
	st = child_status(null_store);
	CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV);
#endif

	return check_failures;
}
