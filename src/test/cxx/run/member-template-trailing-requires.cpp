/* [temp.mem]/1, [dcl.decl]/4: a member template, and a function template,
   declared with a trailing requires-clause and defined later; two that
   differ only in it are two templates ([temp.over.link]/7) */
extern "C" int printf(const char *, ...);

template <typename T> concept four = sizeof(T) == 4;
template <typename A, typename B> constexpr bool same = false;
template <typename A> constexpr bool same<A, A> = true;

template <typename T> struct handle {
    using result = int;
    T value;
};

template <typename T> int pick(T) requires four<T>;
template <typename T> int pick(T) requires(!four<T>);

struct S {
    template <typename T> static int f(T) requires four<T>;
    template <typename T> static int f(T) requires(!four<T>);
    template <typename T> int g(T x) requires four<T>;
    template <template <typename> typename H>
    static typename H<long>::result unwrap(H<long> h)
        requires(same<H<long>, handle<long>>);
    template <typename T> S(T) requires four<T>;
    int made;
};

template <typename W> struct Box {
    template <typename T> int size_of(T) requires four<T>
    {
        return sizeof(W) * 10 + sizeof(T);
    }
};

template <typename T> int S::f(T) requires four<T> { return 1; }
template <typename T> int S::f(T) requires(!four<T>) { return 2; }
template <typename T> int S::g(T x) requires four<T> { return x + made; }
template <template <typename> typename H>
typename H<long>::result S::unwrap(H<long> h)
    requires(same<H<long>, handle<long>>)
{
    return static_cast<int>(h.value);
}
template <typename T> S::S(T x) requires four<T> : made(x * 2) {}

template <typename T> int pick(T) requires four<T> { return 3; }
template <typename T> int pick(T) requires(!four<T>) { return 4; }

int main()
{
    S s(5);
    Box<short> b;
    printf("%d %d %d %d\n", S::f(1), S::f('a'), pick(1), pick('a'));
    printf("%d %d %d\n", s.g(7), S::unwrap(handle<long>{42}), b.size_of(1));
    return 0;
}
