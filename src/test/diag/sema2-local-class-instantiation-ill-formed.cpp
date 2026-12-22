/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [impl.clang]: a local class of a template is instantiated with its
   function, its members' default arguments, initializers and exception
   specifications too */
template <typename T> void argument()
{
    struct S {
        void g(int n = T::error);
    };
}
template void argument<int>();

template <typename T> void specification()
{
    struct S {
        void g() noexcept(T::error);
    };
}
template void specification<int>();

template <typename T> void initializer()
{
    class S {
        int value = T::error;
    };
}
template void initializer<int>();

template <typename T> void nested()
{
    class S {
        void get()
        {
            class Inner {
                void g(int n = T::error);
            };
        }
    };
}
template void nested<int>();

/* one error for the pattern's own */
template <typename T> void pattern()
{
    struct S {
        void g() noexcept(undefined);
    };
}
template void pattern<int>();
template <typename> class Itself : public Itself<int> {};
template <typename T> void derived()
{
    struct S : Itself<T> {};
}
template void derived<int>();

/* [dcl.fct]/13 */
template <typename T> void parameter()
{
    void g(struct In {} x);
}

/* [dcl.constexpr]/3, [class.copy.assign]/10 */
struct Base {};
struct Virtual : virtual Base {
    constexpr int member() const { return 0; }
    static constexpr int none() { return 0; }
};
struct NotLiteral {
    NotLiteral();
    constexpr NotLiteral &operator=(const NotLiteral &) = default;
};
struct Plain {
    friend bool operator==(Plain, Plain) { return true; }
};
template <typename T> struct Compared {
    T value;
    constexpr bool operator==(const Compared &) const = default;
};
Compared<Plain> compared;
