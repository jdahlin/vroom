/* A loop over a state leaves when it is ss_done, so that the case for it in the switch behind the body is never
 * taken: Linux's scoped_seqlock_read calls a function that is nowhere defined there.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * FLAGS: -ftrivial-auto-var-init=zero
 * NO-MATCH: f: bug
 */
enum ss_state { ss_done = 0, ss_lock, ss_lock_irqsave, ss_lockless };
struct ss_tmp { enum ss_state state; unsigned long data; int *lock, *lock_irqsave; };
extern void bug(void), invalid(void), lock_(int *), unlock_(int *), restore(int *, unsigned long);
extern unsigned long save(int *); extern unsigned begin(int *); extern int retry(int *, unsigned); extern void body(int);
static inline __attribute__((always_inline)) void cleanup(struct ss_tmp *s)
{ if (s->lock) unlock_(s->lock); if (s->lock_irqsave) restore(s->lock_irqsave, s->data); }
static inline __attribute__((always_inline)) void cleanup2(struct ss_tmp **s) {}
static inline __attribute__((always_inline)) void next(struct ss_tmp *s, int *lock, enum ss_state target)
{
	switch (s->state) {
	case ss_done: bug(); return;
	case ss_lock: case ss_lock_irqsave: s->state = ss_done; return;
	case ss_lockless: if (!retry(lock, s->data)) { s->state = ss_done; return; } break;
	}
	switch (target) {
	case ss_done: invalid(); return;
	case ss_lock: s->lock = lock; lock_(s->lock); s->state = ss_lock; return;
	case ss_lock_irqsave: s->lock_irqsave = lock; s->data = save(s->lock_irqsave); s->state = ss_lock_irqsave; return;
	case ss_lockless: s->data = begin(lock); return;
	}
}
void f(int *l, int n)
{
	for (struct ss_tmp s __attribute__((cleanup(cleanup))) = { .state = ss_lockless, .data = begin(l) },
	     *c __attribute__((cleanup(cleanup2))) = (struct ss_tmp *)l; s.state != ss_done; next(&s, l, ss_lock_irqsave))
		for (int i = 0; i < n; i++) body(i);
}
