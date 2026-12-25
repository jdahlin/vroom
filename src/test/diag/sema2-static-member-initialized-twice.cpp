/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.static.data]/4: the definition of a static data member that is
   initialized in its class has no initializer */
struct S {
    static const int a = 1;
    static const int b = 2;
    static const int c;
};
const int S::a;
const int S::b = 3;
const int S::c = 4;
template <class T> struct P {
    static const int a = 1;
    static const int b = 2;
};
template <class T> const int P<T>::a;
template <class T> const int P<T>::b = 3;
template <> const int P<char>::a = 4;
