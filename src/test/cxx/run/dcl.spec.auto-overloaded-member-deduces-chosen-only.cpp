/* [dcl.spec.auto.general]/12, [temp.inst]/4: a member function whose
   return type is deduced is instantiated where its type is needed: the
   one overload resolution chooses, not the other candidates (LLVM's
   ThreadSafeAllocator::Allocate(N), whose body does not compile for an
   allocator with only Allocate(size, align)) */
struct Mock {
    int calls = 0;
    void *Allocate(unsigned long size, unsigned long align)
    {
        calls += static_cast<int>(size + align);
        return this;
    }
};

template <class A> struct Locked {
    template <class F> auto apply(F f)
    {
        return f(value);
    }
    auto Allocate(unsigned long n)
    {
        return apply([n](A &a) { return a.Allocate(n); });
    }
    auto Allocate(unsigned long size, unsigned long align)
    {
        return apply([size, align](A &a) { return a.Allocate(size, align); });
    }
    A value;
};

struct P {
    auto g(int x)
    {
        return x;
    }
    auto g(int x, int y)
    {
        return static_cast<long>(x) + y;
    }
};

template <class T> auto h(T &p)
{
    return p.g(1, 2);
}

int main()
{
    Locked<Mock> t;
    void *q = t.Allocate(4, 8);
    static_assert(__is_same(decltype(t.Allocate(4, 8)), void *), "");
    P p;
    static_assert(__is_same(decltype(p.g(1)), int), "");
    static_assert(__is_same(decltype(p.g(1, 2)), long), "");
    static_assert(__is_same(decltype(h(p)), long), "");
    if (q != &t.value || t.value.calls != 12)
        return 1;
    if (p.g(1) != 1 || p.g(1, 2) != 3 || h(p) != 3)
        return 2;
    return 0;
}
