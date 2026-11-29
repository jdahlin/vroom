// [ext:clang_type_traits] __builtin_is_cpp_trivially_relocatable of a class
// with constructor templates: its implicit move constructor is preferred to
// any specialization, as clang answers.
extern "C" int printf(const char *, ...);

struct plain {
    int v;
    template <class T> plain(T t) : v(t) {}
};
struct forwarding {
    int v;
    forwarding() : v(0) {}
    template <class T> forwarding(T &&) : v(1) {}
};
template <class A> struct wrapper {
    A a;
    template <class... T> wrapper(T &&...t) : a(static_cast<T &&>(t)...) {}
};
struct with_destructor {
    ~with_destructor() {}
    template <class T> with_destructor(T) {}
};
struct with_move {
    with_move(with_move &&) {}
    template <class T> with_move(T) {}
};
struct holds_destructor {
    with_destructor d;
    template <class T> holds_destructor(T t) : d(t) {}
};
struct holds_const {
    const int c;
    template <class T> holds_const(T t) : c(t) {}
};
struct derived : plain {
    template <class T> derived(T t) : plain(t) {}
};

template <class T> int relocatable()
{
    return __builtin_is_cpp_trivially_relocatable(T);
}

int main()
{
    printf("%d %d %d %d\n", relocatable<plain>(), relocatable<forwarding>(),
           relocatable<wrapper<int>>(), relocatable<wrapper<plain>>());
    printf("%d %d %d %d %d %d\n", relocatable<with_destructor>(),
           relocatable<with_move>(), relocatable<holds_destructor>(),
           relocatable<holds_const>(), relocatable<derived>(),
           relocatable<wrapper<with_destructor>>());
}
