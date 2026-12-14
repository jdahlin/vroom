// a partial specialization whose argument is a pack pattern (Tail&...): each
// element of the argument deduces against the pattern ([temp.deduct.type]/10)
template <class... T> struct tuple {};
template <class A> struct X {
    static const int value = 0;
};
template <class H, class... Tail> struct X<tuple<H, Tail&...>> {
    static const int value = 2;
};
template <class H, class... Tail> struct X<tuple<H&, Tail&...>> {
    static const int value = 3;
};
template <class... Types> void f0(tuple<Types&...>) {}
int main2() {
    int r = 0;
    r += X<tuple<>>::value;
    r += X<tuple<int>>::value * 10;
    r += X<tuple<int, int>>::value * 100;
    r += X<tuple<int, int &>>::value * 1000;
    r += X<tuple<int &, int &>>::value * 10000;
    f0(tuple<int &, char &>());
    return r == 0 + 20 + 0 + 2000 + 30000 ? 0 : 1;
}

// two packs in one pattern: ElementTypes[Bounds]...
template <unsigned N> struct unsigned_c { static const unsigned value = N; };
template <class... Ts> struct arrays {};
template <class A> struct split_arrays;
template <class... ElementTypes, unsigned... Bounds>
struct split_arrays<arrays<ElementTypes[Bounds]...>> {
    typedef tuple<ElementTypes...> element_types;
    static const unsigned count = sizeof...(Bounds);
    static const unsigned first = unsigned_c<1>::value;
};

int main() {
    typedef split_arrays<arrays<int[1], float[2], double[3]>> S;
    int extra = S::count == 3 ? 0 : 4;
    return main2() + extra;
}
