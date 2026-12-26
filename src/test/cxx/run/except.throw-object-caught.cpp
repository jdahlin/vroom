/* cxx-run-flags: -std=c++20 -fexceptions */
/* [except.throw]/3, [except.handle]/3, /14, /16: a handler's reference is
   bound to the exception object itself, which is thrown on as it was changed,
   and destroyed once by the last handler; by value it is a copy, also by a
   constructor with default arguments; pointers converted, member function
   pointers; handlers inside handlers, left by every statement; what alloca
   takes in a try block; the program returns the line of the first wrong
   value */
#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition))                                                      \
            return __LINE__;                                                   \
    } while (0)

int alive, copies;
const void *thrown_at;
struct Counted {
    int value;
    Counted(int value) : value(value)
    {
        alive++;
        thrown_at = this;
    }
    Counted(const Counted &other, int added = 71) : value(other.value + added)
    {
        alive++;
        copies++;
    }
    ~Counted()
    {
        alive--;
    }
};
struct First {
    int first = 1;
};
struct Second {
    int second = 2;
};
struct Shared {
    int shared = 3;
};
struct Whole : First, Second, virtual Shared {
};
struct Hidden : private First {
};
struct Called {
    int value = 4;
    int plain()
    {
        return value;
    }
    virtual int overridden()
    {
        return value + 1;
    }
};

[[gnu::noinline]] void raise(int value)
{
    Counted local(1000);
    throw Counted(value);
}

int object()
{
    try {
        raise(1);
    } catch (const Counted &c) {
        CHECK(&c == thrown_at && copies == 0 && alive == 1);
    }
    CHECK(alive == 0);
    try {
        raise(1);
    } catch (Counted c) {
        CHECK(&c != thrown_at && c.value == 72 && copies == 1 && alive == 2);
    }
    CHECK(alive == 0);
    try {
        try {
            raise(2);
        } catch (Counted &c) {
            c.value = 20;
            throw;
        }
    } catch (Counted &c) {
        CHECK(c.value == 20 && &c == thrown_at && copies == 1 && alive == 1);
    }
    CHECK(alive == 0);
    return 0;
}

int nested()
{
    try {
        raise(3);
    } catch (Counted &outer) {
        try {
            raise(4);
        } catch (Counted &inner) {
            CHECK(outer.value == 3 && inner.value == 4 && alive == 2);
        }
        CHECK(outer.value == 3 && alive == 1);
        try {
            throw;
        } catch (Counted &again) {
            CHECK(&again == &outer && alive == 1);
        }
        CHECK(outer.value == 3 && alive == 1);
    }
    CHECK(alive == 0);
    try {
        try {
            raise(5);
        } catch (Counted &c) {
            Counted local(6);
            throw c.value + local.value;
        }
    } catch (int sum) {
        CHECK(sum == 11 && alive == 0);
    }
    return 0;
}

int conversions()
{
    static Whole whole;
    int found = 0;
    try {
        throw Whole();
    } catch (Shared &s) {
        found = s.shared;
    }
    CHECK(found == 3);
    try {
        throw &whole;
    } catch (Second *p) {
        CHECK(p == &whole);
        found = p->second;
    }
    CHECK(found == 2);
    try {
        throw static_cast<const Whole *>(&whole);
    } catch (Shared *) {
        return __LINE__;
    } catch (const Shared *p) {
        CHECK(p == &whole);
        found = 5;
    }
    CHECK(found == 5);
    try {
        throw static_cast<Whole *>(nullptr);
    } catch (Shared *p) {
        CHECK(!p);
        found = 6;
    }
    CHECK(found == 6);
    try {
        throw Hidden();
    } catch (First &) {
        return __LINE__;
    } catch (Hidden &) {
        found = 7;
    }
    CHECK(found == 7);
    try {
        throw &found;
    } catch (void *p) {
        CHECK(p == &found);
        found = 8;
    }
    CHECK(found == 8);
    Called called;
    try {
        throw &Called::overridden;
    } catch (int (Called::*function)()) {
        found = (called.*function)();
    }
    CHECK(found == 5);
    try {
        throw &Called::plain;
    } catch (int (Called::*const &function)()) {
        found = (called.*function)();
    }
    CHECK(found == 4);
    return 0;
}

/* (the stack of the functions left is free again after each) */
int left()
{
    int sum = 0;
    for (int i = 0; i < 100000; i++) {
        try {
            if (i % 4 == 3)
                continue;
            char space[600];
            space[i % 600] = 1;
            throw i % 4 + space[i % 600];
        } catch (int value) {
            if (value == 1)
                continue;
            sum += value;
            if (i == 99998)
                goto done;
        }
    }
    return __LINE__;
done:
    CHECK(sum == 25000 * 5);
    for (int i = 0; i < 5; i++) {
        try {
            raise(i);
        } catch (Counted &c) {
            if (c.value == 3)
                break;
        }
    }
    CHECK(alive == 0);
    return 0;
}
[[gnu::noinline]] void fill(char *p, int size, int value)
{
    for (int i = 0; i < size; i++)
        p[i] = static_cast<char>(value);
    if (value == 7)
        throw value;
}
int kept(int size)
{
    char *space = nullptr;
    try {
        space = static_cast<char *>(__builtin_alloca(size));
        fill(space, size, 5);
        fill(static_cast<char *>(__builtin_alloca(size)), size, 7);
    } catch (int value) {
        try {
            raise(value);
        } catch (Counted &c) {
            space[1] = static_cast<char>(c.value);
        }
    }
    try {
        raise(1);
    } catch (Counted &) {
    }
    return space[0] + space[1] + space[size - 1];
}
int returned()
{
    try {
        raise(9);
    } catch (Counted &c) {
        return c.value;
    }
    return 0;
}

int main()
{
    if (int line = object())
        return line;
    if (int line = nested())
        return line;
    if (int line = conversions())
        return line;
    if (int line = left())
        return line;
    CHECK(returned() == 9 && alive == 0);
    CHECK(kept(300) == 17 && alive == 0);
    return 0;
}
