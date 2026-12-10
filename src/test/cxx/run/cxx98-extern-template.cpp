/* cxx-run-flags: -std=c++98 -Wno-c++11-extensions */
/* extern template before C++11, as clang accepts it. */
template <class T> struct A {
    static int f() { return 1; }
};
template <class T> int g(T) { return 2; }
extern template struct A<int>;
extern template int g<int>(int);
template struct A<int>;
template int g<int>(int);
int main() { return A<int>::f() + g(0) - 3; }
