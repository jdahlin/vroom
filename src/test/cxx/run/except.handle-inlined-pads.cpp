/* [except.throw]/2-3, [except.ctor]/1-2: functions with cleanups and handlers of their own, called
   where an exception goes on to a cleanup or handler of the caller.  Inlined (vir/inline.cpp) the
   callee's landing pads catch what the caller's do too, and its cleanup hands the exception on
   with the selector of the pad it landed in, whatever its cleanups caught in between. */
//% flags -fexceptions
extern "C" int printf(const char *, ...);

struct Base {
    int v;
};
struct Derived : Base {
};
struct Other {
    int v;
};

static int trace;

[[gnu::noinline]] static void raise(int kind)
{
    if (kind == 1)
        throw 11;
    if (kind == 2)
        throw Derived{{22}};
    if (kind == 3)
        throw Other{33};
    if (kind == 4)
        throw 4.5;
}

struct Plain {
    int id;
    ~Plain()
    {
        trace = trace * 10 + id;
    }
};

/* its destructor catches an exception of its own, of a type that the callers catch too */
struct Catches {
    int id;
    ~Catches()
    {
        try {
            raise(id);
        } catch (int) {
            trace = trace * 10 + 7;
        } catch (const Base &) {
            trace = trace * 10 + 8;
        }
    }
};

inline int cleans(int kind)
{
    Plain p{1};
    raise(kind);
    return 100;
}

inline int cleans_and_catches(int kind)
{
    Catches c{2};
    raise(kind);
    return 200;
}

inline int handles_some(int kind)
{
    Plain p{3};
    try {
        return cleans(kind);
    } catch (Other &o) {
        return o.v;
    }
}

inline int rethrows(int kind)
{
    try {
        return cleans_and_catches(kind);
    } catch (int) {
        trace = trace * 10 + 9;
        throw;
    }
}

template <int (*F)(int)> inline int around(int kind)
{
    Plain p{4};
    try {
        return F(kind);
    } catch (int i) {
        return i;
    } catch (Base &b) {
        return b.v;
    }
}

template <int (*F)(int)> static int outermost(int kind)
{
    trace = 0;
    try {
        Plain p{5};
        return around<F>(kind);
    } catch (Other &o) {
        return -o.v;
    } catch (...) {
        return -1;
    }
}

/* two calls that share the caller's pad, and an exception at each */
static int shared(int first, int second)
{
    trace = 0;
    try {
        Plain p{6};
        int a = cleans(first);
        return a + handles_some(second);
    } catch (int i) {
        return i;
    } catch (Derived &d) {
        return d.v + 1;
    } catch (double d) {
        return static_cast<int>(d * 2);
    }
}

int main()
{
    for (int kind = 0; kind < 5; kind++) {
        int r = outermost<cleans>(kind);
        printf("%d: cleans %d %d", kind, r, trace);
        r = outermost<cleans_and_catches>(kind);
        printf(", catches %d %d", r, trace);
        r = outermost<handles_some>(kind);
        printf(", handles %d %d", r, trace);
        r = outermost<rethrows>(kind);
        printf(", rethrows %d %d\n", r, trace);
    }
    for (int kind = 0; kind < 5; kind++) {
        int r = shared(0, kind);
        printf("shared 0 %d: %d %d\n", kind, r, trace);
        if (kind != 3) {
            r = shared(kind, 3);
            printf("shared %d 3: %d %d\n", kind, r, trace);
        }
    }
    return 0;
}
