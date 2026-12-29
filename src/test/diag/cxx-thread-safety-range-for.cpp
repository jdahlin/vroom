/* diag-vxx-flags: -Wthread-safety -std=c++23 */
/* diag-mode: -fsyntax-only */
/* [impl.clang] -Wthread-safety: a range-based for, with and without an init-statement (Abseil's raw_hash_set.cc) */
struct [[clang::capability("mutex")]] M {
    void lock() __attribute__((acquire_capability()));
    void unlock() __attribute__((release_capability()));
};
M m;
int d __attribute__((guarded_by(m)));
int values[3] __attribute__((guarded_by(m)));
int others[3];
void held() { m.lock(); for (int v : values) d += v; m.unlock(); }
void in_range() { for (int v : values) (void)v; }
void in_body() { for (int v : others) d += v; }
void in_init() { for (int first = d; int v : others) (void)(first + v); }
void kept() { for (int v : others) { m.lock(); if (v) break; m.unlock(); } }
