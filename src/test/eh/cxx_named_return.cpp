// [class.copy.elision]/1.1 elides a return's copy only: a named return variable left any other way is
// destroyed, by the end of its scope ([stmt.jump]/2) or by an exception ([except.ctor]/1).  vcc leaked it.
static int live;
struct T {
    int v;
    T(int v) : v(v) { live++; }
    T(const T &o) : v(o.v) { live++; }
    ~T() { live--; }
};
static void maybe(bool b)
{
    if (b)
        throw 1;
}
static T in_loop(int n)
{
    for (int i = 0; i < 3; i++) {
        T x(i);
        if (i == n)
            return x;
        if (i == 1)
            continue;
        if (n < 0)
            break;
    }
    throw 1;
}
static T jumped(int n)
{
    T a(1);
    {
        T x(2);
        if (n)
            goto out;
        return x;
    }
out:
    throw 2;
}
static T unwound(bool b)
{
    T a(1);
    maybe(b);
    return a;
}
int main()
{
    int n = 0;
    for (int k = -1; k < 4; k++) {
        try {
            T r = in_loop(k);
            n += r.v;
        } catch (int) {
            n += 100;
        }
        if (live)
            return 1;
    }
    for (int k = 0; k < 2; k++) {
        try {
            T r = jumped(k);
            n += r.v;
        } catch (int) {
        }
        try {
            T r = unwound(k);
            n += r.v;
        } catch (int) {
        }
        if (live)
            return 2;
    }
    return n != 206;
}
