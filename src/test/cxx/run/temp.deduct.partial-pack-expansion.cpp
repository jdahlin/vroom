/* cxx-run-flags: -std=c++20 */
/* [temp.deduct.type]/9-10 during partial ordering: a trailing pack
   expansion of P takes each remaining argument of A, an expansion of A is
   not matched by an argument of P that is none, and one P has nothing for
   is ignored ([ext:clang_trailing_pack_ordering] orders the ties that
   leaves).  For class partial specializations (V8's union.h ToUnion) and
   function templates */
template <class...> struct L {};

template <class T> struct ToUnion;
template <> struct ToUnion<L<>> {
    static constexpr int value = 1;
};
template <class T> struct ToUnion<L<T>> {
    static constexpr int value = 2;
};
template <class... Ts> struct ToUnion<L<Ts...>> {
    static constexpr int value = 3;
};

template <class T> struct Two;
template <class T, class U> struct Two<L<T, U>> {
    static constexpr int value = 1;
};
template <class T, class... Ts> struct Two<L<T, Ts...>> {
    static constexpr int value = 2;
};
template <class... Ts> struct Two<L<Ts...>> {
    static constexpr int value = 3;
};

/* the primary's own pack */
template <class...> struct Head {
    static constexpr int value = 0;
};
template <class T, class... Z> struct Head<T, Z...> {
    static constexpr int value = 1;
};
template <class T, class U, class... Z> struct Head<T, U, Z...> {
    static constexpr int value = 2;
};
template <class T> struct Head<T> {
    static constexpr int value = 3;
};

/* nested, and in a function type's parameter-type-list */
template <class> struct W {};
template <class T> struct Nested;
template <class T> struct Nested<W<L<T>>> {
    static constexpr int value = 1;
};
template <class T, class... Ts> struct Nested<W<L<T, Ts...>>> {
    static constexpr int value = 2;
};
template <class F> struct Function;
template <class T> struct Function<void (*)(T)> {
    static constexpr int value = 1;
};
template <class T, class... Ts> struct Function<void (*)(T, Ts...)> {
    static constexpr int value = 2;
};

template <class T> int one(L<T>) { return 1; }
template <class... Ts> int one(L<Ts...>) { return 2; }
template <class T> int head(L<T>) { return 1; }
template <class T, class... Ts> int head(L<T, Ts...>) { return 2; }
template <class T> int pointer(L<T> *, int) { return 1; }
template <class T, class... Ts> int pointer(L<T, Ts...> *, long) { return 2; }
template <class T> int reference(const L<T> &) { return 1; }
template <class T, class... Ts> int reference(const L<T, Ts...> &) { return 2; }
template <class T> int callee(void (*)(T)) { return 1; }
template <class T, class... Ts> int callee(void (*)(T, Ts...)) { return 2; }
template <class... As, class... Bs> int both(L<As...>, L<Bs...>) { return 1; }
template <class T, class... As, class... Bs> int both(L<T, As...>, L<Bs...>)
{
    return 2;
}

void takes_int(int) {}

int main()
{
    if (ToUnion<L<>>::value != 1 || ToUnion<L<int>>::value != 2 ||
        ToUnion<L<int, long>>::value != 3)
        return 1;
    if (Two<L<int, int>>::value != 1 || Two<L<int>>::value != 2 ||
        Two<L<int, int, int>>::value != 2 || Two<L<>>::value != 3)
        return 2;
    if (Head<>::value != 0 || Head<int>::value != 3 ||
        Head<int, int>::value != 2 || Head<int, int, int>::value != 2)
        return 3;
    if (Nested<W<L<int>>>::value != 1 || Nested<W<L<int, int>>>::value != 2)
        return 4;
    if (Function<void (*)(int)>::value != 1 ||
        Function<void (*)(int, int)>::value != 2)
        return 5;
    L<int> single;
    L<int, int> pair;
    L<> none;
    if (one(single) != 1 || one(pair) != 2)
        return 6;
    if (head(single) != 1 || head(pair) != 2)
        return 7;
    if (pointer(&single, 0) != 1 || reference(single) != 1 ||
        reference(pair) != 2)
        return 8;
    if (callee(takes_int) != 1)
        return 9;
    if (both(single, none) != 2 || both(none, none) != 1)
        return 10;
    return 0;
}
