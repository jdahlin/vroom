/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct]/8, [temp.alias]/3: a function template's alias arguments
   that its types leave out still remove it from overload resolution: in
   the return type, a default template argument and a member template */
template<class> using Void = void;
template<class...> using Voids = void;
template<class T, class...> using First = T;

template<class T> First<int, typename T::x> result(T, int) { return 1; }
template<class T> int result(T, long) { return 2; }

template<class T, class = Void<typename T::x>> int defaulted(T, int) {
    return 1;
}
template<class T> int defaulted(T, long) { return 2; }

struct S {
    template<class T> First<int, typename T::x> of(T, int) { return 1; }
    template<class T> int of(T, long) { return 2; }
};

struct X {
    typedef int x;
};

int main() {
    S s;
    return result(1, 0) == 2 && result(X(), 0) == 1 &&
                   defaulted(1, 0) == 2 && defaulted(X(), 0) == 1 &&
                   s.of(1, 0) == 2 &&
                   s.of(X(), 0) == 1
               ? 0
               : 1;
}
