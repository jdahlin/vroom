/* What a branch decided earlier has changed is read behind the later one, by a jump that passes it
   on: the value is the one of the way taken (thread-branches; a jump's argument list was renamed on
   into the list behind it, and `u ^= 5` was lost).  Each row is against the same function whose
   conditions are read anew. */
static unsigned long mixed;

[[gnu::noinline]] static void mix(unsigned long v)
{
    mixed = (mixed ^ v) * 31;
}

/* `Flag` is bool, or a volatile one that no test can be left out for */
template <class Flag>
[[gnu::noinline]] static int passed_on(int a, int b, int c, unsigned u, long l)
{
    Flag p = a < b, q = b > c;
    switch (a & 3) {
    case 1:
        if (!p)
            u ^= 5;
        if (p)
            l = a + 2;
        q = c <= a;
    }
    mix(static_cast<unsigned long>(l));
    mix(u);
    return a;
}

int main()
{
    for (int a = 0; a < 4; a++)
        for (int b = 0; b < 4; b++) {
            mixed = 1;
            passed_on<bool>(a, b, 1, 7, 9);
            const unsigned long found = mixed;
            mixed = 1;
            passed_on<volatile bool>(a, b, 1, 7, 9);
            if (found != mixed)
                return 1 + a * 4 + b;
        }
    return 0;
}
