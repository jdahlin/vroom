/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.dtor]/15, [expr.new]/10: a new-expression of a single object does not
// invoke its destructor, whose body may be ill-formed there (std::unique_ptr
// of an incomplete type, moved into a buffer), however it is initialized
void *operator new(decltype(sizeof 0), void *p) noexcept
{
    return p;
}

class Incomplete;

template <class T> struct Owner {
    T *p;
    Owner(T *p = nullptr) : p(p)
    {
    }
    Owner(Owner &&o) : p(o.p)
    {
        o.p = nullptr;
    }
    Owner(void *, int) : p(nullptr)
    {
    }
    ~Owner()
    {
        static_assert(sizeof(T) > 0);
        delete p;
    }
};

template <class T> struct Holder {
    int made;
    template <class N> Holder(N n) : made(n)
    {
    }
    ~Holder()
    {
        static_assert(sizeof(T) > 0);
    }
};

template <class T> T *moved(void *at, T &&from)
{
    return new (at) T(static_cast<T &&>(from));
}

int main()
{
    using O = Owner<Incomplete>;
    alignas(16) char a[16], b[16];
    Incomplete *p = reinterpret_cast<Incomplete *>(a);
    O *first = new (a) O(p);
    O *second = moved(b, static_cast<O &&>(*first));
    if (first->p || second->p != p)
        return 1;
    if ((new (a) O{static_cast<O &&>(*second)})->p != p || second->p)
        return 2;
    if ((new (a) O)->p || (new (a) O())->p || (new (a) O{})->p)
        return 3;
    /* a new-expression among the arguments */
    if ((new (a) O(new (b) O(p), 1))->p || second->p != p)
        return 4;
    using H = Holder<Incomplete>;
    return (new (a) H(5))->made + (new (a) H{6})->made - 11;
}
