// [except.ctor]/1, [impl.clang] trivial_abi: an argument the function called destroys is the
// caller's to destroy until the call: a later argument (or the callee expression) throwing
// destroys it, once.  Each call that may throw does so in turn.
extern "C" int puts(const char *);
extern "C" int strcmp(const char *, const char *);

static char order[2048];
static int length;
static void add(char c)
{
    order[length++] = c;
}
static void add(const char *p)
{
    while (*p)
        add(*p++);
}

static int step, throw_at;

static void say(char what, int v)
{
    add(what);
    add(static_cast<char>('0' + v));
}
static void may_throw()
{
    if (step++ == throw_at)
        throw 1;
}
static int value(int v)
{
    may_throw();
    return v;
}
struct [[clang::trivial_abi]] A {
    int v;
    A(int x) : v(x) { say('A', v); }
    A(const A &o) : v(o.v) { say('C', v); }
    ~A() { say('~', v); }
};
static void two(A a, A b)
{
    may_throw();
    say('=', a.v + b.v);
}
struct Taking {
    Taking(A a, int b)
    {
        may_throw();
        say('K', a.v + b);
    }
    void member(A a, int b)
    {
        may_throw();
        say('M', a.v + b);
    }
    virtual void member_virtual(A a, int b)
    {
        may_throw();
        say('V', a.v + b);
    }
};
struct Placed {
    Placed() { may_throw(); }
};
alignas(Placed) static char storage[sizeof(Placed)];
void *operator new(decltype(sizeof 0), A a, int b)
{
    say('N', a.v + b);
    return storage;
}
void operator delete(void *, A a, int b) { say('D', a.v + b); }
using Function = void (*)(A, A);
static Function chosen()
{
    may_throw();
    return two;
}
static void calls()
{
    two(A(1), A(value(2)));
    two(A(value(3)), A(4));
    Taking t(A(1), value(2));
    t.member(A(3), value(4));
    t.member_virtual(A(5), value(1));
    chosen()(A(1), A(value(2)));
    for (int i = 0; i < 1; two(A(2), A(value(3))))
        i++;
    new (A(1), value(2)) Placed;
}

int main()
{
    for (int k = 0;; k++) {
        step = 0;
        throw_at = k;
        try {
            calls();
        } catch (int) {
            add("! ");
            continue;
        }
        break;
    }
    puts(order);
    return strcmp(order, "A1~1! A1A2~2~1! A1A2=3~2~1! A1A2=3~2~1A3A4~4~3! A1A2=3~2~1A3A4=7~4~3A1~1! A1A2=3~2~1A3A4=7~4~3A1~1! A1A2=3~2~1A3A4=7~4~3A1K3~1A3~3! A1A2=3~2~1A3A4=7~4~3A1K3~1A3~3! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5~5! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5~5! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5V6~5! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5V6~5A1~1! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5V6~5A1A2~2~1! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5V6~5A1A2=3~2~1A2~2! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5V6~5A1A2=3~2~1A2A3~3~2! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5V6~5A1A2=3~2~1A2A3=5~3~2A1~1! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5V6~5A1A2=3~2~1A2A3=5~3~2A1N3~1D3~1! A1A2=3~2~1A3A4=7~4~3A1K3~1A3M7~3A5V6~5A1A2=3~2~1A2A3=5~3~2A1N3~1") != 0;
}
