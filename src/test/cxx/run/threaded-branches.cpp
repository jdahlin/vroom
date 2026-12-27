/* Branches that a branch above decided, and jumps past a test of a constant: null pointers and flags
   returned by inlined functions, in and out of loops, with what is read on either side. */
extern "C" int printf(const char *, ...);
struct S { int a; S *next; };
static int log_[64], count_;
[[gnu::noinline]] void note(int x) { log_[count_++ & 63] = x; }
[[gnu::noinline]] bool ok(const S *p) { note(p->a); return p->a != 5; }
static S *find(S *p, int key) { if (!ok(p)) return nullptr; S *q = p->next; if (!q) return nullptr; if (q->a == key) return nullptr; note(100 + q->a); return q; }
[[gnu::noinline]] int use(S *p, int key) { if (S *q = find(p, key)) return q->a + 1; return -key; }
[[gnu::noinline]] int use_twice(S *p, int key) { S *q = find(p, key); int r = 0; if (q) r = q->a; note(r); if (q) return r + q->a; return r - 1; }
struct Pair { int value; bool has; };
static Pair parse(int x) { if (x < 0) return {x, false}; if (x == 7) return {0, false}; return {x * 3, true}; }
[[gnu::noinline]] int parsed(int x) { Pair p = parse(x); if (p.has) return p.value + 1; return -p.value; }
[[gnu::noinline]] int parsed_if(int x) { if (Pair p = parse(x); p.has) return p.value + 1; return 1000; }
[[gnu::noinline]] int repeat(const int *p, int c) { int r = 0; if (c) { r = p[0]; note(r); if (c) r += p[1]; else r += p[2]; if (c == 0) r += 1000; if (c != 0) r += 1; } else { note(9); if (c) r = 77; if (!c) r += 2; } return r; }
[[gnu::noinline]] int loop(S *p, int n) { int r = 0; bool more = true; while (more) { note(r); if (!p) { more = false; } else { r += p->a; p = p->next; if (--n == 0) more = false; } } return r + n; }
[[gnu::noinline]] int search(const S *p, int key) { const S *found = nullptr; for (; p; p = p->next) { if (p->a == key) { found = p; break; } } if (found) return found->a * 2; return 0; }
[[gnu::noinline]] int floats(double x, double y) { bool c = x < y; if (c) { note(1); if (!c) return 7; if (x >= y) return 8; return 3; } note(2); if (c) return 9; if (x >= y) return 4; return 5; }
int main()
{
    S s[5] = {{1, &s[1]}, {5, &s[2]}, {3, &s[3]}, {4, &s[4]}, {6, nullptr}};
    const int v[] = {4, 5, 6};
    const double nan = __builtin_nan("");
    for (S &x : s)
        for (int k = 3; k < 7; k++)
            printf("%d %d %d %d\n", use(&x, k), use_twice(&x, k), loop(&x, k - 2), search(&x, k));
    for (int x = -2; x < 9; x++)
        printf("%d %d\n", parsed(x), parsed_if(x));
    printf("%d %d %d %d\n", repeat(v, 0), repeat(v, 1), repeat(v, -8), loop(nullptr, 3));
    printf("%d %d %d %d\n", floats(1, 2), floats(2, 1), floats(1, 1), floats(nan, 1));
    unsigned hash = 0;
    for (int x : log_) hash = hash * 31 + x;
    printf("%d %u\n", count_, hash);
}
