// [except.handle]/15: a handler's variable of class type is destroyed when the
// handler is left, after its statement, not before it.
static int dtors = 0;

struct T {
    int n;
    T(int n) : n(n) {}
    T(const T &o) : n(o.n + 100) {}
    ~T()
    {
        dtors++;
        n = -1;
    }
};

__attribute__((noinline)) static int use(int k)
{
    try {
        throw T(k);
    } catch (T t) {
        int before = dtors;
        if (k == 2)
            return t.n;
        if (t.n != k + 100 || dtors != before)
            return -2;
    }
    return 0;
}

int main()
{
    if (use(1) != 0)
        return 1;
    if (use(2) != 102)
        return 2;
    int seen = 0;
    try {
        try {
            throw T(4);
        } catch (T t) {
            seen = t.n;
            throw;
        }
    } catch (T &r) {
        if (r.n != 4)
            return 3;
    }
    if (seen != 104)
        return 4;
    return 0;
}
