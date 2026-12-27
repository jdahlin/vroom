/* [impl.clang] [abi:mangle.abi-tag]: a name has the tags of its type that its
   encoding does not write.  A specialization's signature is its template's
   (Da, Dc, T_, a member of a dependent class), so a tag of the type deduced or
   substituted there is not written, and a static in the function has it; a
   template that is a member of a class or namespace has none from its type */
extern "C" int printf(const char *, ...);

struct [[gnu::abi_tag("A")]] A {
    int n = 0;
};
struct [[gnu::abi_tag("B")]] B {
    int n = 0;
};
inline namespace [[gnu::abi_tag("space")]] v1
{
struct Text {
    int n = 0;
};
} // namespace v1

template <class T> int next(T &object) { return ++object.n; }
template <class T> struct Member {
    using type = A;
};

struct Registry {
    template <class T> auto &slot(T)
    {
        static A kept;
        return kept;
    }
    template <class T> decltype(auto) deduced(T)
    {
        static A kept;
        return (kept);
    }
};
template <class T> int parameter(T, typename Member<T>::type)
{
    static A kept;
    return next(kept);
}
template <class T> auto global_deduced(T)
{
    static A kept;
    static B other;
    next(kept);
    next(other);
    return kept;
}
template <class T> A written(T)
{
    static A kept;
    static B other;
    next(other);
    next(kept);
    return kept;
}
template <class T> T passed(T)
{
    static A kept;
    static Text text;
    next(kept);
    next(text);
    return T();
}
template <class... T> int pack(T...)
{
    static A kept;
    static B other;
    return next(kept) + next(other);
}
namespace app
{
template <class T> A name = {1};
template A name<int>;
template <class T> auto deduced(T)
{
    static A kept;
    next(kept);
    return kept;
}
} // namespace app
template <class T> A global_name = {2};
template A global_name<int>;
template <class T> Text global_text = {3};
template Text global_text<int>;
struct Holder {
    template <class T> static A held;
};
template <class T> A Holder::held = {4};
template A Holder::held<int>;

inline auto generic = [](auto value) {
    static Text kept;
    auto inner = [](Text t) {
        static Text last;
        last.n += t.n;
        return last;
    };
    next(kept);
    (void)value;
    return inner(kept);
};
struct Runner {
    template <class T> auto run(T)
    {
        auto inner = [](const Text &t) -> Text {
            static Text last;
            last.n += t.n + 1;
            return last;
        };
        return inner(Text());
    }
};

template <class T>
concept Small = sizeof(T) < sizeof(Text) * 2;
/* a closure type with a constrained parameter as a return type alone */
inline auto constrained()
{
    return []<Small T>(T value) { return value; };
}

int main()
{
    Registry registry;
    int sum = next(registry.slot(1)) + next(registry.slot(A())) +
              next(registry.deduced(1));
    printf("%d %d %d\n", sum, parameter(1, A()), parameter(A(), A()));
    printf("%d %d %d\n", global_deduced(1).n, global_deduced(A()).n,
           written(1).n);
    printf("%d %d %d\n", passed(A()).n, passed(Text()).n, passed(1));
    printf("%d %d %d\n", pack(), pack(1, A()), pack(B()));
    printf("%d %d %d %d %d\n", app::name<int>.n, app::deduced(1).n,
           global_name<int>.n, global_text<int>.n, Holder::held<int>.n);
    printf("%d %d %d %d\n", generic(1).n, generic(1).n, generic(Text()).n,
           Runner().run(1).n);
    printf("%d\n", constrained()(5));
    return 0;
}
