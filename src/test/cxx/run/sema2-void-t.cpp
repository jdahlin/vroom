/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.alias]/3, [temp.deduct]/8: an alias template's arguments that its
   type leaves out still decide whether a partial specialization matches
   (the detection idiom), with a parameter pack or without */
template<class> using Void = void;
template<class...> using Voids = void;
template<class T, class...> using First = T;

template<class T, class = void> struct HasX {
    int of() { return 0; }
};
template<class T> struct HasX<T, Void<typename T::x>> {
    int of() { return 1; }
};
template<class T, class = Voids<>> struct HasXY {
    int of() { return 0; }
};
template<class T> struct HasXY<T, Voids<typename T::x, typename T::y>> {
    int of() { return 1; }
};

struct None {};
struct X {
    typedef int x;
};
struct XY {
    typedef int x;
    typedef int y;
};

int main() {
    HasX<int> a;
    HasX<X> b;
    HasXY<None> c;
    HasXY<X> d;
    HasXY<XY> e;
    First<int, None, X> f = 5;
    return a.of() == 0 && b.of() == 1 && c.of() == 0 && d.of() == 0 &&
                   e.of() == 1 && f == 5
               ? 0
               : 1;
}
