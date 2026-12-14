// both X& operator=(const X&) and X& operator=(X&) defaulted: either argument works
struct S {
    int v = 0;
    S() = default;
    S &operator=(const S &) = default;
    S &operator=(S &) = default;
};
struct T {
    int v = 0;
    T() = default;
    T &operator=(T &) = default;
    T &operator=(const T &) = default;
};
int main() {
    S a, b;
    b.v = 5;
    const S c = b;
    a = b;
    int r = a.v;
    a.v = 0;
    a = c;
    r += a.v;
    T d, e;
    e.v = 3;
    const T f = e;
    d = e;
    r += d.v;
    d.v = 0;
    d = f;
    r += d.v;
    return r == 5 + 5 + 3 + 3 ? 0 : 1;
}
