// eh-std: -std=c++20
// eh-vflags: -fvir-cxx=only
// eh-prebuilt: _ZL5blocki
// eh-prebuilt: _ZL10rethrowingi
// eh-prebuilt: _ZL5wholei
// eh-prebuilt: _ZL10constructsii
// eh-prebuilt: _ZN3TwoC2Ei
// [except.handle], [except.pre]/1: catch (...) around a try block and as a
// function-try-block, built straight to VIR (-fvir-cxx=only): what was made
// inside is destroyed before the handler, a constructed member before a
// constructor's handler, which rethrows ([except.handle]/14); the handler is
// left by falling through, return, break and a throw
static int trace;

struct Note {
    int id;
    ~Note() { trace = trace * 10 + id; }
};

static void may_throw(int k)
{
    if (k)
        throw k;
}

__attribute__((noinline)) static int block(int k)
{
    Note outer{1};
    int r = 0;
    for (int i = 0; i < 2; i++) {
        try {
            Note inner{2};
            switch (k) {
            case 0:
                r += 3;
                break;
            default:
                may_throw(k);
            }
        } catch (...) {
            r += 5;
            if (k == 2)
                return r;
            if (k == 3)
                break;
        }
    }
    return r;
}

__attribute__((noinline)) static int rethrowing(int k)
{
    try {
        try {
            may_throw(k);
        } catch (...) {
            Note n{4};
            may_throw(k + 1);
        }
    } catch (...) {
        return 7;
    }
    return 6;
}

__attribute__((noinline)) static int whole(int k)
try {
    Note n{5};
    may_throw(k);
    return 1;
} catch (...) {
    return 2;
}

struct Member {
    Member(int k) { may_throw(k == 1); }
    ~Member() { trace = trace * 10 + 8; }
};

struct Two {
    Member a, b;
    __attribute__((noinline)) Two(int k)
    try : a(0), b(k) {
        may_throw(k == 2);
    } catch (...) {
        trace = trace * 10 + 9;
    }
};

__attribute__((noinline)) static bool constructs(int k, int expected)
{
    trace = 0;
    bool caught = false;
    try {
        Two t(k);
    } catch (...) {
        caught = true;
    }
    return caught == (k != 0) && trace == expected;
}

static bool traced(int got, int result, int expected)
{
    bool ok = got == result && trace == expected;
    trace = 0;
    return ok;
}

int main()
{
    if (!traced(block(0), 6, 221) || !traced(block(1), 10, 221) ||
        !traced(block(2), 5, 21) || !traced(block(3), 5, 21))
        return 1;
    if (!traced(rethrowing(0), 6, 0) || !traced(rethrowing(1), 7, 4))
        return 2;
    if (!traced(whole(0), 1, 5) || !traced(whole(1), 2, 5))
        return 3;
    if (!constructs(0, 88) || !constructs(1, 89) || !constructs(2, 889))
        return 4;
    return 0;
}
