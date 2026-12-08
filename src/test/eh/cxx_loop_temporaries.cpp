// [except.ctor]/1, [class.temporary]: the temporaries of a loop's condition and step are destroyed
// when an exception passes.  Each call that may throw does so in turn.
extern "C" int puts(const char *);
extern "C" int strcmp(const char *, const char *);

static char order[1024];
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
struct T {
    int v;
    T(int x) : v(x)
    {
        may_throw();
        say('T', v);
    }
    ~T() { say('~', v); }
};
static int use(const T &a)
{
    may_throw();
    return a.v;
}
static void loops()
{
    for (int i = 0; i < use(T(2)); i += use(T(1)))
        may_throw();
    int n = 0;
    while (n < use(T(3)))
        n += 3;
    do
        n--;
    while (n > use(T(4)) - 3);
}

int main()
{
    for (int k = 0;; k++) {
        step = 0;
        throw_at = k;
        try {
            loops();
        } catch (int) {
            add("! ");
            continue;
        }
        break;
    }
    puts(order);
    return strcmp(order, "! T2~2! T2~2! T2~2! T2~2T1~1! T2~2T1~1! T2~2T1~1T2~2! T2~2T1~1T2~2! T2~2T1~1T2~2! T2~2T1~1T2~2T1~1! T2~2T1~1T2~2T1~1! T2~2T1~1T2~2T1~1T2~2! T2~2T1~1T2~2T1~1T2~2! T2~2T1~1T2~2T1~1T2~2T3~3! T2~2T1~1T2~2T1~1T2~2T3~3! T2~2T1~1T2~2T1~1T2~2T3~3T3~3! T2~2T1~1T2~2T1~1T2~2T3~3T3~3! T2~2T1~1T2~2T1~1T2~2T3~3T3~3T4~4! T2~2T1~1T2~2T1~1T2~2T3~3T3~3T4~4! T2~2T1~1T2~2T1~1T2~2T3~3T3~3T4~4T4~4! T2~2T1~1T2~2T1~1T2~2T3~3T3~3T4~4T4~4") != 0;
}
