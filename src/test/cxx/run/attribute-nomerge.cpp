/* [dcl.attr.grammar]/6, clang's [[clang::nomerge]] (changes nothing the
   program does) before function definitions, which have no
   decl-specifier-seq until after their attributes ([dcl.fct.def.general]/1),
   and on statements */
extern "C" int printf(const char *, ...);

static int calls;

static void hit()
{
    ++calls;
}

namespace base {
[[clang::nomerge]]
[[noreturn]] inline void abort_hard()
{
    [[clang::nomerge]]
    __builtin_trap();
}

[[clang::nomerge]] inline void twice()
{
    [[clang::nomerge]] hit();
    [[_Clang::__nomerge__]] hit();
}
} // namespace base

struct counter {
    int value;
    [[clang::nomerge]] counter();
    [[clang::nomerge]] ~counter()
    {
        hit();
    }
    [[clang::nomerge]] int get() const
    {
        return value;
    }
    template <class T> [[clang::nomerge]] int add(T n)
    {
        return value + static_cast<int>(n);
    }
};

[[clang::nomerge]] counter::counter() : value(40)
{
}

template <class T> [[clang::nomerge]] T half(T n)
{
    return n / 2;
}

int main(int argc, char **)
{
    if (argc > 1)
        base::abort_hard();
    base::twice();
    {
        counter c;
        printf("%d %d %d\n", c.get(), c.add(2L), half(c.get()));
    }
    printf("%d\n", calls);
    return calls != 3;
}
