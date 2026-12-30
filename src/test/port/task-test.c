/*
 * Unit test of port/task.c (vtask.h): every index once, nested loops, loops
 * from many outside threads at once, width and budget limits, budget
 * changes at run time, the small-items probe, spawn order and wait, the
 * blocking hand-off, the cpu probe, a small stack.  Exits 0 and prints "task-test: ok".
 *
 *   cmake --build --preset vcc --target task-test && build/linux/src/task-test
 */
#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define setenv(name, value, overwrite) _putenv_s(name, value)
#define unsetenv(name) _putenv_s(name, "")
#endif
#include "common/fail.h"
#include "port/clock.h"
#include "port/fd.h"
#include "port/task.h"
#include "port/thread.h"

#if defined(__SANITIZE_THREAD__)
#define TASK_TEST_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define TASK_TEST_TSAN 1
#endif
#endif
#ifndef TASK_TEST_TSAN
#define TASK_TEST_TSAN 0
#endif

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "task-test:%d: %s\n", __LINE__, #c); failures++; } } while (0)

/* ---- every index exactly once ---- */

typedef struct Counts {
	size_t n;
	std::atomic<int> *seen;
	std::atomic<int> threads_seen[1024];
	std::atomic<int> concurrent, max_concurrent;
	unsigned spin;
} Counts;

static void spin(unsigned k)
{
	volatile unsigned i = 0;
	while (i < k)
		i = i + 1;
}

static void count_item(void *arg, size_t i)
{
	Counts *c = (Counts *)arg;
	int now = std::atomic_fetch_add(&c->concurrent, 1) + 1, m;

	while ((m = std::atomic_load(&c->max_concurrent)) < now && !std::atomic_compare_exchange_weak(&c->max_concurrent, &m, now))
		;
	std::atomic_fetch_add(&c->seen[i], 1);
	std::atomic_fetch_add(&c->threads_seen[port::task_worker_index() + 1], 1);
	spin(c->spin);
	std::atomic_fetch_sub(&c->concurrent, 1);
}

static Counts *counts_new(size_t n, unsigned spin_k)
{
	Counts *c = (Counts *)calloc(1, sizeof(*c));

	c->n = n;
	c->seen = (std::atomic<int> *)calloc(n ? n : 1, sizeof(*c->seen));
	c->spin = spin_k;
	return c;
}

static void counts_check_once(Counts *c)
{
	for (size_t i = 0; i < c->n; i++)
		if (std::atomic_load(&c->seen[i]) != 1) {
			fprintf(stderr, "task-test: index %zu of %zu run %d times\n", i, c->n, std::atomic_load(&c->seen[i]));
			failures++;
			return;
		}
}

static void counts_free(Counts *c)
{
	free(c->seen);
	free(c);
}

static void test_once(void)
{
	static const size_t sizes[] = { 0, 1, 2, 7, 100, 10000, 100000 };

	for (size_t k = 0; k < sizeof sizes / sizeof *sizes; k++)
		for (int width = -1; width <= 9; width += 2)
			for (unsigned flags = 0; flags <= port::VtaskSmallItems; flags++) {
				Counts *c = counts_new(sizes[k], 50);

				port::task_parallel_for(c->n, width, count_item, c, flags);
				counts_check_once(c);
				if (width >= 1)
					CHECK(std::atomic_load(&c->max_concurrent) <= width);
				counts_free(c);
			}
}

/* ---- the budget caps helpers; width 1 and budget 1 are serial ---- */

static void test_limits(void)
{
	Counts *c;

	port::task_budget_set(3);
	c = counts_new(2000, 20000);
	port::task_parallel_for(c->n, 8, count_item, c, 0);
	counts_check_once(c);
	CHECK(std::atomic_load(&c->max_concurrent) <= 3);
	counts_free(c);

	port::task_budget_set(1);
	c = counts_new(500, 2000);
	port::task_parallel_for(c->n, 8, count_item, c, 0);
	counts_check_once(c);
	CHECK(std::atomic_load(&c->max_concurrent) == 1);
	CHECK(std::atomic_load(&c->threads_seen[0]) == 500);	/* all on the caller */
	counts_free(c);

	port::task_budget_set(4);
	c = counts_new(500, 2000);
	port::task_parallel_for(c->n, 1, count_item, c, 0);
	CHECK(std::atomic_load(&c->max_concurrent) == 1);
	counts_free(c);

	/* scale up: more helpers once the budget allows */
	port::task_budget_set(6);
	c = counts_new(3000, 20000);
	port::task_parallel_for(c->n, 0, count_item, c, 0);
	counts_check_once(c);
	CHECK(std::atomic_load(&c->max_concurrent) <= 6);
	CHECK(std::atomic_load(&c->max_concurrent) >= 2);
	counts_free(c);
	CHECK(port::task_stats_get().running == 0);
}

/* ---- small items: tiny loops wake nobody ---- */

static uint64_t now_ns(void)
{
	return (uint64_t)(port::clock_seconds() * 1e9);
}

/*
 * The probe decides by time: the caller runs items for 30 us (task.c's
 * VTASK_PROBE_NS) and wakes helpers only if items are left then.  So a loop
 * that returned within 30 us of its start cannot have woken anyone and ran
 * every item on the caller; a slower round (a preempted caller, a
 * sanitizer) may wake helpers, at most width - 1.  Most rounds must be fast
 * without a sanitizer; under TSan they need not be.
 */
static void test_small_items(void)
{
	int fast = 0;
	Counts *c;

	port::task_budget_set(4);
	for (int r = 0; r < 200; r++) {
		unsigned long w0 = port::task_stats_get().wakes, dw;
		uint64_t t0, el;

		c = counts_new(64, 0);
		t0 = now_ns();
		port::task_parallel_for(c->n, 4, count_item, c, port::VtaskSmallItems);
		el = now_ns() - t0;
		counts_check_once(c);
		dw = port::task_stats_get().wakes - w0;
		CHECK(dw <= 3);
		if (el < 30000) {
			fast++;
			CHECK(std::atomic_load(&c->threads_seen[0]) == 64);
			CHECK(dw == 0);
		}
		counts_free(c);
	}
#if !TASK_TEST_TSAN
	CHECK(fast >= 100);
#endif
	(void)fast;
}

/* ---- nesting: a loop inside an item, outer x inner indices once ---- */

typedef struct Nested {
	std::atomic<int> seen[64][64];
	int width;
} Nested;

typedef struct InnerArg {
	Nested *n;
	size_t outer;
} InnerArg;

static void inner_item(void *arg, size_t j)
{
	InnerArg *a = (InnerArg *)arg;

	std::atomic_fetch_add(&a->n->seen[a->outer][j], 1);
	spin(2000);
}

static void outer_item(void *arg, size_t i)
{
	Nested *n = (Nested *)arg;
	InnerArg a = { n, i };

	port::task_parallel_for(64, n->width, inner_item, &a, 0);
}

static void test_nested(void)
{
	for (int b = 1; b <= 8; b *= 2) {
		Nested *n = (Nested *)calloc(1, sizeof(*n));

		port::task_budget_set(b);
		n->width = 4;
		port::task_parallel_for(64, 0, outer_item, n, 0);
		for (int i = 0; i < 64; i++)
			for (int j = 0; j < 64; j++)
				if (std::atomic_load(&n->seen[i][j]) != 1) {
					fprintf(stderr, "task-test: nested (%d,%d) at budget %d: %d\n", i, j, b,
						std::atomic_load(&n->seen[i][j]));
					failures++;
					i = j = 64;
				}
		free(n);
		CHECK(port::task_stats_get().running == 0);
	}
}

/* ---- many outside threads, each with its loops ---- */

static void outside_main()
{
	for (int r = 0; r < 30; r++) {
		Counts *c = counts_new(997, 300);

		port::task_parallel_for(c->n, 4, count_item, c, r & 1 ? port::VtaskSmallItems : 0);
		counts_check_once(c);
		counts_free(c);
	}
}

static void test_outside_threads(void)
{
	port::OwnedThread th[12];

	port::task_budget_set(4);
	for (int i = 0; i < 12; i++)
		th[i] = port::OwnedThread(outside_main);
	for (int i = 0; i < 12; i++)
		th[i].join();
	CHECK(port::task_stats_get().running == 0);
}

/* ---- jobs: FIFO start, budget, wait_idle, nested loops in jobs ---- */

static std::atomic<int> job_order[400], job_next, job_concurrent, job_max;

static void job_fn(void *arg)
{
	int k = (int)(intptr_t)arg, now = std::atomic_fetch_add(&job_concurrent, 1) + 1, m;

	while ((m = std::atomic_load(&job_max)) < now && !std::atomic_compare_exchange_weak(&job_max, &m, now))
		;
	std::atomic_store(&job_order[std::atomic_fetch_add(&job_next, 1)], k);
	if (k % 5 == 0) {
		Counts *c = counts_new(300, 1000);

		port::task_parallel_for(c->n, 0, count_item, c, 0);
		counts_check_once(c);
		counts_free(c);
	} else {
		spin(20000);
	}
	std::atomic_fetch_sub(&job_concurrent, 1);
}

static void test_jobs(void)
{
	port::task_budget_set(3);
	for (int k = 0; k < 400; k++)
		port::task_spawn(job_fn, (void *)(intptr_t)k);
	port::task_wait_idle();
	CHECK(std::atomic_load(&job_next) == 400);
	CHECK(std::atomic_load(&job_max) <= 3);
	CHECK(port::task_stats_get().running == 0);

	/*
	 * FIFO: with one job running at a time the recorded order is the queue's
	 * (with more, a thread preempted between taking a job and recording it
	 * can record arbitrarily late).
	 */
	port::task_budget_set(1);
	std::atomic_store(&job_next, 0);
	for (int k = 1; k < 200; k += 5)	/* no nested loops: k % 5 != 0 */
		port::task_spawn(job_fn, (void *)(intptr_t)k);
	port::task_wait_idle();
	CHECK(std::atomic_load(&job_next) == 40);
	for (int i = 0; i < 40; i++)
		CHECK(std::atomic_load(&job_order[i]) == 1 + 5 * i);
	CHECK(port::task_stats_get().running == 0);
}

/* ---- blocking: a blocked job gives its slot to the next ---- */

static std::atomic<int> gate_open;
static std::atomic<int> second_ran;

static void blocked_job(void *arg)
{
	(void)arg;
	port::task_blocking_begin();
	while (!std::atomic_load(&gate_open))
		port::sleep_microseconds(100);
	port::task_blocking_end();
}

static void second_job(void *arg)
{
	(void)arg;
	std::atomic_store(&second_ran, 1);
	/* the first job waits for this one: it may open the gate */
	std::atomic_store(&gate_open, 1);
}

static void test_blocking(void)
{
	port::task_budget_set(1);
	port::task_spawn(blocked_job, NULL);
	port::task_spawn(second_job, NULL);	/* with budget 1: only runs because the first blocks */
	port::task_wait_idle();
	CHECK(std::atomic_load(&second_ran));
	CHECK(port::task_stats_get().running == 0);
	CHECK(port::task_stats_get().blocked == 0);
	/* nested regions and regions on threads the budget does not count */
	port::task_blocking_begin();
	port::task_blocking_begin();
	port::task_blocking_end();
	port::task_blocking_end();
	CHECK(port::task_stats_get().running == 0);
}

/* ---- an item that fails is the job's failure, on whichever thread ---- */

typedef struct Failing {
	std::atomic<int> run;
	bool on_helper, internal, blocking, locks;
	port::Mutex outer, inner;
} Failing;

static void failing_item(void *arg, size_t)
{
	Failing *f = (Failing *)arg;

	std::atomic_fetch_add(&f->run, 1);
	spin(20000);
	if (f->locks) {	/* every item takes them: one left locked stops the loop for ever */
		port::mutex_lock(&f->outer);
		port::mutex_lock(&f->inner);
	}
	if (f->on_helper != (port::task_worker_index() >= 0)) {
		if (f->locks) {
			port::mutex_unlock(&f->outer);	/* (in either order) */
			port::mutex_unlock(&f->inner);
		}
		return;
	}
	if (f->blocking)
		port::task_blocking_begin();
	if (f->internal)
		VBUG("task-test: expected");
	common::job_fail("task-test: expected");
}

static void failing_outer_item(void *arg, size_t)
{
	port::task_parallel_for(100000, 4, failing_item, arg, 0);
}

static Failing f;
static jmp_buf job_exit;
static volatile bool failed;

static void test_failure(void)
{
	port::task_budget_set(4);
	port::mutex_init(&f.outer);
	port::mutex_init(&f.inner);
	for (int k = 0; k < 32; k++) {
		std::atomic_store(&f.run, 0);
		f.on_helper = k & 1;
		f.internal = k & 2;
		f.blocking = k & 4;
		f.locks = k & 16;
		failed = false;
		common::job_fail_fd = -1;
		common::job_name = "task-test";
		if (setjmp(job_exit)) {
			failed = true;
		} else {
			common::job_jb = &job_exit;
			if (k & 8)
				port::task_parallel_for(8, 2, failing_outer_item, &f, 0);
			else
				port::task_parallel_for(100000, 4, failing_item, &f, 0);
		}
		CHECK(failed);
		CHECK(common::job_jb == &job_exit);
		common::job_context_set({ .exit = NULL, .fail_fd = 2, .name = NULL });
		CHECK(common::job_failure_status() == (f.internal ? common::internal_error_status : 1));
		/* no further item starts (an inner loop that is already going ends by itself) */
		CHECK((k & 8) || std::atomic_load(&f.run) < 100000);
		CHECK(port::task_stats_get().running == 0);
		CHECK(port::task_stats_get().blocked == 0);
		CHECK(port::mutexes_held() == 0);
		CHECK(port::mutex_trylock(&f.outer) && port::mutex_trylock(&f.inner));
		port::mutex_unlock(&f.inner);
		port::mutex_unlock(&f.outer);

		/* the pool is as before: a loop outside a job runs whole */
		Counts *c = counts_new(1000, 300);
		port::task_parallel_for(c->n, 4, count_item, c, 0);
		counts_check_once(c);
		counts_free(c);
	}
}

/* a thread has the stack it asked for beside the program's thread-local data,
   which glibc puts in it: here there is more of that than stack */
static thread_local volatile char thread_data[512 << 10];

static void *small_stack_run(void *arg)
{
	volatile char used[128 << 10];

	for (size_t i = 0; i < sizeof(used); i += 1024)
		used[i] = 1;
	thread_data[sizeof(thread_data) - 1] = used[0];
	*static_cast<int *>(arg) = thread_data[sizeof(thread_data) - 1];
	return nullptr;
}

static void test_small_stack()
{
	port::Thread t{};
	int ran = 0;
	bool started = port::thread_start(&t, static_cast<size_t>(256) << 10, false, small_stack_run, &ran);

	CHECK(started);
	if (started)
		CHECK(port::thread_join(t));
	CHECK(ran == 1);
}

int main(void)
{
	port::TaskCpus c = port::task_cpus_probe();

	CHECK(c.granted >= 1);
	CHECK(c.performance >= 1 && c.performance <= c.granted);
	CHECK(c.efficiency >= 0 && c.performance + c.efficiency <= c.granted + c.efficiency);
	CHECK(port::task_worker_index() == -1);
	setenv("VCC_JOBS", "5", 1);
	CHECK(port::task_jobs_from_environment(2) == 5);
	setenv("VCC_JOBS", "x", 1);
	CHECK(port::task_jobs_from_environment(2) == 2);
	unsetenv("VCC_JOBS");
	CHECK(port::task_jobs_from_environment(7) == 7);

	test_small_stack();
	test_once();
	test_limits();
	test_small_items();
	test_nested();
	test_outside_threads();
	test_jobs();
	test_blocking();
	test_failure();
	port::task_budget_set(0);
	CHECK(port::task_budget() == c.granted);
	if (failures) {
		fprintf(stderr, "task-test: %d failures\n", failures);
		return 1;
	}
	printf("task-test: ok (%d cores: %d P, %d E; %d pool threads)\n", c.granted, c.performance, c.efficiency,
	       port::task_stats_get().threads);
	return 0;
}
