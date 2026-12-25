/* Tests of a condition that an earlier test on the way has decided, with what stands between them
   read afterwards: each function against the same one whose conditions are read anew each time. */
struct Out {
    int sum = 0;
    int *trace;
    int count = 0;
    void put(int v)
    {
        trace[count++ & 63] = v;
        sum = sum * 31 + v;
    }
};

/* `Flag` is bool, or a volatile one that no test can be left out for */
template <class Flag> [[gnu::noinline]] static int spans(const signed char *w, int n, int mask, Out &o)
{
    int winding = 0, left = -1, closed = 0;
    bool in = false;
    for (int i = 0; i < n; i++) {
        winding += w[i];
        Flag before = in;
        in = (winding & mask) != 0;
        Flag is_left = in && !before;
        Flag is_right = !in && before;
        if (is_right) {
            o.put(i - left);
            closed++;
        } else {
            if (is_left)
                left = i;
            o.put(-i);
        }
        if (is_left)
            o.put(100 + closed);
    }
    if (in)
        o.put(n - left);
    return closed;
}

template <class Flag> [[gnu::noinline]] static int twice(int c, int x, Out &o)
{
    Flag f = c > 3;
    int v = x;
    if (f)
        v = x * 3;
    const int middle = v + c;
    o.put(middle);
    int r = 1;
    if (!f)
        r = middle - 1;
    if (f || x > 5)
        r += middle * 2;
    return r ^ middle ^ v;
}

template <class Flag> [[gnu::noinline]] static int found(const int *p, int n, int key, Out &o)
{
    Flag hit = false;
    int at = 0;
    for (; at < n; at++)
        if (p[at] == key) {
            hit = true;
            break;
        }
    const int next = at + 1;
    if (hit)
        o.put(next);
    if (!hit && n > 2)
        o.put(-next);
    return hit ? next * 2 : next;
}

int main()
{
    int ta[64] = {}, tb[64] = {};
    unsigned seed = 7;
    for (int round = 0; round < 400; round++) {
        signed char w[12];
        int p[6];
        for (signed char &x : w) {
            seed = seed * 1103515245u + 12345u;
            x = static_cast<signed char>(static_cast<int>(seed >> 16) % 3 - 1);
        }
        for (int &x : p) {
            seed = seed * 1103515245u + 12345u;
            x = static_cast<int>(seed >> 16) % 7;
        }
        Out a{.trace = ta}, b{.trace = tb};
        const int n = round % 13, mask = (round & 1) != 0 ? 1 : -1;
        if (spans<bool>(w, n, mask, a) != spans<volatile bool>(w, n, mask, b))
            return 1;
        if (twice<bool>(p[0], p[1] + n, a) != twice<volatile bool>(p[0], p[1] + n, b))
            return 2;
        if (found<bool>(p, round % 7, p[5], a) != found<volatile bool>(p, round % 7, p[5], b))
            return 3;
        if (a.sum != b.sum || a.count != b.count)
            return 4;
    }
    return 0;
}
