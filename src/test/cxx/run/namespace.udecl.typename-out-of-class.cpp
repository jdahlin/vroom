/* cxx-run-flags: -std=c++20 -fsema2 */
/* [namespace.udecl]/20: `typename Box<B>::unit`, of the class template
   itself, is the type its member `using typename B::unit` names: a member
   defined outside the class is the one declared with `unit` */
extern "C" int printf(const char *, ...);

struct Word {
    struct unit {
        int word;
        struct Part {
            int half;
        };
    };
};

template <class B> struct Box : B {
    using typename B::unit;
    unit made(int);
};
template <class B> typename Box<B>::unit Box<B>::made(int v) { return unit{v}; }

template <class... B> struct Store : B... {
    using typename B::unit...;
    typename unit::Part part;
    unit made(int);
    static unit shared;
    friend unit of(Store) { return {4}; }
    template <class T> unit sum(T, unit);
};
template <class... B> typename Store<B...>::unit Store<B...>::made(int v)
{
    return unit{v};
}
template <class... B> typename Store<B...>::unit Store<B...>::shared = {1};
template <class... B>
template <class T>
typename Store<B...>::unit Store<B...>::sum(T t, typename Store<B...>::unit v)
{
    return unit{t + v.word};
}

int main()
{
    Box<Word> box;
    Store<Word> store{};
    store.part.half = 5;
    printf("%d %d %d\n", box.made(2).word, store.made(3).word, store.part.half);
    printf("%d %d %d\n", store.shared.word, of(store).word,
           store.sum(6, {7}).word);
}
