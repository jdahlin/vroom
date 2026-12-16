/* cxx-run-flags: -std=c++20 */
/* [over.match.best.general]/2.6, [special]/6: a satisfied constrained
   defaulted copy or move constructor beats an unconstrained one with the same
   parameter-type-list, whatever its exception specification (libstdc++'s
   _Optional_base: std::optional<uint8_t> at C++20). */
int user_calls = 0;
template <class T> struct Base {
    Base() = default;
    Base(const Base &o) noexcept(true) : p(o.p) { user_calls++; }
    Base(Base &&o) noexcept(false) : p(o.p) { user_calls++; }
    Base(const Base &) requires __is_trivially_constructible(T, const T &) = default;
    Base(Base &&) requires __is_trivially_constructible(T, T &&) = default;
    T p = 0;
};
template <class T> struct Opt : private Base<T> {
    Opt() = default;
    void set(T v) { this->p = v; }
    T get() const { return this->p; }
};
int main()
{
    Opt<int> a;
    a.set(7);
    Opt<int> b = a;
    Opt<int> c = static_cast<Opt<int> &&>(b);
    if (c.get() != 7)
        return 1;
    return user_calls;
}
