// [ext:clang] __builtin_FUNCTION() in an allocation function and in a
// destructor gives the function's name.
static int equal(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int bad;
static char storage[16];

struct C {
    void *operator new(decltype(sizeof 0))
    {
        if (!equal(__builtin_FUNCTION(), "operator new"))
            bad |= 1;
        return storage;
    }
    void operator delete(void *)
    {
        if (!equal(__builtin_FUNCTION(), "operator delete"))
            bad |= 2;
    }
    ~C()
    {
        if (!equal(__builtin_FUNCTION(), "~C"))
            bad |= 4;
    }
};

int main()
{
    delete new C;
    return bad;
}
