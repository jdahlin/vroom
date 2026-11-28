/* [except.ctor]/2: "destructors are invoked for all automatic objects constructed since the try block was entered",
   the temporaries of a full-expression among them ([class.temporary]/4): an argument passed by address that
   the callee's throw leaves, an earlier temporary of the expression when a later call throws, one constructed
   in a condition of ?: and one of a declaration's initializer or a return operand.  (Here, not in run/: it
   needs the host's unwinder.) */
extern "C" int printf(const char *, ...);

static int live;

struct T {
    T() { ++live; }
    T(const T &) { ++live; }
    ~T() { --live; }
};

__attribute__((noinline)) static void boom(T) { throw 1; }
__attribute__((noinline)) static int fine(const T &) { return 1; }
__attribute__((noinline)) static T make() { return T(); }
__attribute__((noinline)) static int raise(const T &, bool b)
{
    if (b)
        throw 2;
    return 0;
}

static int by_value()
{
    try {
        boom(T());
    } catch (int) {
        return live;
    }
    return -1;
}

static int later_call_throws()
{
    try {
        fine(T()) + raise(T(), true);
    } catch (int) {
        return live;
    }
    return -1;
}

static int conditional(bool b)
{
    try {
        int x = b ? raise(T(), true) : fine(T());
        (void)x;
    } catch (int) {
        return live;
    }
    return live;
}

static int declaration()
{
    try {
        int x = fine(T()) + raise(T(), true);
        (void)x;
    } catch (int) {
        return live;
    }
    return -1;
}

static int returned()
{
    try {
        return fine(make()) + raise(T(), true);
    } catch (int) {
        return live;
    }
}

int main()
{
    int bad = 0;
    bad += by_value() != 0;
    bad += later_call_throws() != 0;
    bad += conditional(true) != 0;
    bad += conditional(false) != 0;
    bad += declaration() != 0;
    bad += returned() != 0;
    bad += live != 0;
    printf("%d\n", bad);
    return bad;
}
