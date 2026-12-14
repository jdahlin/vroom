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
int main() {
    int r = 0;
    r += X<tuple<>>::value;
    r += X<tuple<int>>::value * 10;
    r += X<tuple<int, int>>::value * 100;
    r += X<tuple<int, int &>>::value * 1000;
    r += X<tuple<int &, int &>>::value * 10000;
    f0(tuple<int &, char &>());
    return r == 0 + 20 + 0 + 2000 + 30000 ? 0 : 1;
}
