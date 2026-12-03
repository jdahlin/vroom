// [over.call.object]/2-3, [over.ics.rank]/3.3: a call on an object whose
// class has a forwarding operator() template and a conversion to a function
// pointer: the surrogate call function needs a user-defined conversion for
// the object, the operator() binds each argument exactly, so the operator()
// is called (LLVM's callable_detail::Callable in mapped_iterator).

template <bool B, class T = int> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <class T> T &&declval();
template <class T> struct ptr_callable {
    T func = nullptr;
    ptr_callable(T f) : func(f) {}
    template <class... P, typename enable_if<sizeof(declval<T>()(declval<P>()...)) != 0>::type = 0>
    decltype(auto) operator()(P &&...p) const { return func(static_cast<P &&>(p)...); }
    operator T const &() const { return func; }
};
template <class F> struct mapped {
    ptr_callable<F> f;
    int *i;
    int operator*() const { return f(*i); }
};
int twice(int x) { return 2 * x; }
int main() {
    int v = 4;
    mapped<int (*)(int)> m{ptr_callable<int (*)(int)>(twice), &v};
    return *m != 8;
}
