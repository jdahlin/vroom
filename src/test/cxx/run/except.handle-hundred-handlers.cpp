/* cxx-run-flags: -fexceptions */
/* [except.handle]/3, [except.throw]/2: a call has as many handlers around it as the source gives it.  A hundred nested
   try blocks and a hundred handlers of one, in one function: the type table's indices pass 63 and 127, where a
   filter of the action table becomes longer than a byte */
template <int> struct Nested {
    int value;
};
template <int> struct Listed {
    int value;
};
struct Unlisted {
    int value;
};

int destroyed;
struct Counts {
    ~Counts()
    {
        destroyed++;
    }
};

[[gnu::noinline]] void throws(int kind, int number)
{
#define ONE(n)                                                                 \
    case n:                                                                    \
        if (kind == 0)                                                         \
            throw Nested<n>{n + 1000};                                         \
        throw Listed<n>{n + 2000};
#define TEN(t)                                                                 \
    ONE(t##0) ONE(t##1) ONE(t##2) ONE(t##3) ONE(t##4)                          \
    ONE(t##5) ONE(t##6) ONE(t##7) ONE(t##8) ONE(t##9)
#define HUNDRED TEN() TEN(1) TEN(2) TEN(3) TEN(4) TEN(5) TEN(6) TEN(7) TEN(8) TEN(9)
    if (kind == 2)
        throw Unlisted{number};
    if (kind == 3)
        return;
    switch (number) {
        HUNDRED
    }
#undef ONE
}

/* Nested<0>'s handler is the innermost, Nested<99>'s the outermost */
#define OPEN try {
#define OPEN_TEN OPEN OPEN OPEN OPEN OPEN OPEN OPEN OPEN OPEN OPEN
#define OPEN_HUNDRED                                                           \
    OPEN_TEN OPEN_TEN OPEN_TEN OPEN_TEN OPEN_TEN                               \
    OPEN_TEN OPEN_TEN OPEN_TEN OPEN_TEN OPEN_TEN

int caught(int kind, int number)
{
    Counts outside;
    OPEN_HUNDRED
        Counts inside;
        try {
            throws(kind, number);
        }
#define ONE(n)                                                                 \
    catch (const Listed<n> &e)                                                 \
    {                                                                          \
        return e.value * 1000 + n;                                             \
    }
        HUNDRED
#undef ONE
#define ONE(n)                                                                 \
    }                                                                          \
    catch (const Nested<n> &e)                                                 \
    {                                                                          \
        return e.value * 1000 + n;                                             \
    }
    HUNDRED
#undef ONE
    return -1;
}

/* the same type at every level: each handler throws it on to the next one */
int passed_on()
{
    int handlers = 0;
    try {
        OPEN_HUNDRED
            throw 1;
#define ONE(n)                                                                 \
    }                                                                          \
    catch (int)                                                                \
    {                                                                          \
        handlers = handlers * (handlers == n) + 1;                             \
        throw;                                                                 \
    }
        HUNDRED
#undef ONE
    } catch (...) {
        return handlers;
    }
    return -1;
}

int main()
{
    for (int number = 0; number < 100; number++) {
        destroyed = 0;
        if (caught(0, number) != (number + 1000) * 1000 + number ||
            destroyed != 2)
            return 1;
        if (caught(1, number) != (number + 2000) * 1000 + number ||
            destroyed != 4)
            return 2;
    }
    /* past all of them, and no exception */
    destroyed = 0;
    try {
        caught(2, 7);
        return 3;
    } catch (const Unlisted &e) {
        if (e.value != 7 || destroyed != 2)
            return 4;
    }
    if (caught(3, 0) != -1 || destroyed != 4)
        return 5;
    if (passed_on() != 100)
        return 6;
    return 0;
}
