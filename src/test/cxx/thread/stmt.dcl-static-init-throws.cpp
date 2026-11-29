// [stmt.dcl]/3: a block static whose initialization throws is not initialized:
// the next pass tries again (__cxa_guard_abort).
static int tries = 0, destroyed = 0;

struct S {
    int n;
    S() : n(++tries)
    {
        if (n < 3)
            throw n;
    }
    ~S() {}
};

static int make(int k)
{
    if (k < 5)
        throw k;
    return k;
}

static int object()
{
    static S s;
    return s.n;
}

static int scalar(int k)
{
    static int v = make(k);
    return v;
}

int main()
{
    int thrown = 0;
    for (int i = 0; i < 5; i++) {
        try {
            if (object() != 3)
                return 1;
        } catch (int n) {
            thrown += n;
        }
    }
    if (thrown != 3 || tries != 3)
        return 2;
    try {
        scalar(1);
        return 3;
    } catch (int) {
    }
    if (scalar(7) != 7 || scalar(1) != 7)
        return 4;
    return 0;
}
