// A class object built in a temporary and copied into the function's result
// (a tuple-like wrapper's member initialized from a by-value argument): VIR
// stores its members straight into the result, and drops the temporary's
// lifetime mark (which covers its padding, more than the copy).
struct data {
    int move, value, eval, depth, bound;
    bool pv;
    data(int m, int v, int e, int d, int b, bool p)
        : move(m), value(v), eval(e), depth(d), bound(b), pv(p) {}
};
struct leaf {
    data d;
    leaf(data &&x) : d(static_cast<data &&>(x)) {}
};
struct result {
    bool hit;
    leaf l;
    const short *where;
    result(bool h, data &&x, const short *w)
        : hit(h), l(static_cast<data &&>(x)), where(w) {}
};

__attribute__((noinline)) result probe(const short *e, short key) {
    for (int i = 0; i < 3; ++i)
        if (e[3 * i] == key)
            return {e[3 * i + 1] != 0,
                    data(e[3 * i + 2], i, -i, e[3 * i + 1] - 3, i & 3, (i & 1) != 0),
                    &e[3 * i]};
    return {false, data(0, 1, 1, -3, 0, false), e};
}

int main() {
    short e[9] = {5, 2, 70, 9, 0, 80, 13, 7, 90};
    int sum = 0;
    for (short k = 0; k < 16; k++) {
        result r = probe(e, k);
        sum = sum * 3 + r.hit + r.l.d.move + r.l.d.value * 7 + r.l.d.eval * 11 +
              r.l.d.depth * 13 + r.l.d.bound + r.l.d.pv + int(r.where - e);
    }
    return sum == 0 ? 1 : (sum & 0x7f) == 0 ? 2 : 0;
}
