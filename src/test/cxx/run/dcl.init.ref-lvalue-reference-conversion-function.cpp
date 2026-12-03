// [dcl.init.ref]/5.1.2, [over.match.ref]/1: a non-const lvalue reference to a
// scalar binds the lvalue a class's conversion function yields; an rvalue
// reference binds no lvalue ([dcl.init.ref]/5.4.4), so the deleted overload
// is not chosen (std::reference_wrapper's pattern).
template <class T> T &&declval();

template <class T> struct wrapper {
    T *p;
    operator T &() const { return *p; }

    static int chosen;
    static void fun(T &) { chosen = 1; }
    static void fun(T &&) = delete;
};
template <class T> int wrapper<T>::chosen = 0;

template <class T, class = decltype(wrapper<T>::fun(declval<wrapper<T> &>()))>
constexpr bool callable(int)
{
    return true;
}
template <class T> constexpr bool callable(long)
{
    return false;
}

int main()
{
    unsigned u = 1;
    wrapper<unsigned> w{&u};
    wrapper<unsigned>::fun(w);
    if (wrapper<unsigned>::chosen != 1)
        return 1;
    static_assert(callable<unsigned>(0), "");
    static_assert(callable<int *>(0), "");
    return 0;
}
