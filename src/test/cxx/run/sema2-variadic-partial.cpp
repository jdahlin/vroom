/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.class.spec], [temp.deduct.type]/9: partial specializations of a
   template parameter pack, taking the rest of the arguments */
template<class... T> struct Count { static int of() { return 0; } };
template<class H, class... T> struct Count<H, T...> {
    static int of() { return 1 + Count<T...>::of(); }
};
template<class T> struct Kind { static int of() { return 1; } };
template<class... A> struct List {};
template<class... A> struct Kind<List<A...>> {
    static int of() { return 2 + Count<A...>::of(); }
};
/* [temp.class.spec.mfunc]/1: a partial specialization's member function
   has its parameters, not the primary's */
template<class T> struct Size { static int of() { return int(sizeof(T)); } };
template<class T> struct Held { static int of() { return 0; } };
template<class A> struct Held<List<A>> {
    static int of() { return Size<A>::of(); }
};
int main() {
    if (Held<List<long>>::of() != int(sizeof(long))) return 4;
    if (Count<>::of() != 0 || Count<int, char, long>::of() != 3) return 1;
    if (Kind<int>::of() != 1 || Kind<List<>>::of() != 2) return 2;
    if (Kind<List<int, int>>::of() != 4) return 3;
    return 0;
}
