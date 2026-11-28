/* [dcl.init.aggr]/9 and [except.ctor]/3: when the initialization of an array or aggregate element
   throws, the elements already initialized are destroyed in reverse order; [dcl.init.list]/5: so are those
   of the backing array of a std::initializer_list.  (Here, not in run/: it needs the host's unwinder.) */
extern "C" int printf(const char *, ...);

static int live, copies, limit;

struct T {
    T() { ++live; }
    T(const T &)
    {
        if (copies++ == limit)
            throw 1;
        ++live;
    }
    ~T() { --live; }
};

struct P {
    T a, b, c;
};

namespace std {
template <class E> struct initializer_list {
    const E *first;
    unsigned long count;
};
}

static int sink_count;
static void take(std::initializer_list<T> l) { sink_count += static_cast<int>(l.count); }

static int array_case(const T &x)
{
    copies = 0;
    limit = 1;
    try {
        T arr[3] = {x, x, x};
        (void)arr;
    } catch (int) {
        return live;
    }
    return -1;
}

static int aggregate_case(const T &x)
{
    copies = 0;
    limit = 2;
    try {
        P p{x, x, x};
        (void)p;
    } catch (int) {
        return live;
    }
    return -1;
}

static int list_case(const T &x)
{
    copies = 0;
    limit = 2;
    try {
        take({x, x, x});
    } catch (int) {
        return live;
    }
    return -1;
}

static int nested_case(const T &x)
{
    copies = 0;
    limit = 3;
    try {
        P q[2] = {{x, x, x}, {x, x, x}};
        (void)q;
    } catch (int) {
        return live;
    }
    return -1;
}

__attribute__((noinline)) static void boom(std::initializer_list<T>) { throw 1; }

/* [dcl.init.list]/5-6, [class.temporary]/4: the backing array, fully built, is destroyed when the
   call throws */
static int list_call_throws(const T &x)
{
    copies = 0;
    limit = 1000;
    try {
        boom({x, x});
    } catch (int) {
        return live;
    }
    return -1;
}

int main()
{
    int bad = 0;
    T x;
    int base = live;
    if (array_case(x) != base) {
        printf("array: %d live, want %d\n", live, base);
        bad++;
    }
    if (aggregate_case(x) != base) {
        printf("aggregate: %d live, want %d\n", live, base);
        bad++;
    }
    if (list_case(x) != base) {
        printf("initializer_list: %d live, want %d\n", live, base);
        bad++;
    }
    if (nested_case(x) != base) {
        printf("nested: %d live, want %d\n", live, base);
        bad++;
    }
    if (list_call_throws(x) != base) {
        printf("initializer_list call: %d live, want %d\n", live, base);
        bad++;
    }
    return bad != 0;
}
