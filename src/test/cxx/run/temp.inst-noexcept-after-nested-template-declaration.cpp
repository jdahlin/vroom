// [temp.inst]/15: a specialization's noexcept-specifier is known although
// analysing it instantiates a class that declares a template with a
// value-dependent specifier of its own (libc++'s std::apply in V8).

template <class T> struct Wrapper {
    template <class U> static void probe(U u) noexcept(noexcept(U(u)));
    static constexpr bool value = true;
};

template <class T> int impl(T t) noexcept(Wrapper<T>::value) { return t; }

template <class T> int apply(T t) noexcept(noexcept(impl(t))) { return impl(t); }

int main()
{
    static_assert(noexcept(apply(0)));
    return apply(0);
}
