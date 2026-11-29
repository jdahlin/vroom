// [dcl.attr.grammar]/6: clang::exclude_from_explicit_instantiation in the
// standard syntax means what __attribute__ of its name does (a newer
// libc++'s members), before constructors too; [[clang::not_tail_called]] and
// __attribute__((not_tail_called)) change no behaviour of the program
// (partition_alloc).
template <class T> struct holder {
    T value;
    [[clang::exclude_from_explicit_instantiation]] [[clang::noinline]]
    holder()
        : value(3)
    {
    }
    [[clang::exclude_from_explicit_instantiation]] T get() const
    {
        return value;
    }
    [[clang::exclude_from_explicit_instantiation]] static int one()
    {
        return 1;
    }
};
template struct holder<long>;

struct report {
    [[noreturn]] [[clang::not_tail_called]] static void stop(int);
    __attribute__((not_tail_called)) static int add(int a, int b)
    {
        return a + b;
    }
};

int main()
{
    holder<int> h;
    if (h.get() + holder<int>::one() != 4)
        return 1;
    holder<long> l;
    if (l.get() != 3)
        return 2;
    if (report::add(2, 3) != 5)
        return 3;
    return 0;
}
