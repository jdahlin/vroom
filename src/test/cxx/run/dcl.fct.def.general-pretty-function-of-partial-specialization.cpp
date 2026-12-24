//% flags -std=c++20
/* [ext:gnu_function_names]: __PRETTY_FUNCTION__ of members whose class is a
   specialization of a template with no definition of its own (assert in
   OpenTTD's script API stopped the compile) */
template <template <class> class C, class T> struct TT {
    static const char *f() { return __PRETTY_FUNCTION__; }
};
template <class T> struct Declared;
template <class T> struct Holder {
    template <class U> struct In;
};
template <class T> template <class U> struct Holder<T>::In {
    static const char *f() { return __PRETTY_FUNCTION__; }
};
template <class T, class = void> struct Part;
template <class T> struct Part<T *, void> {
    static const char *f() { return __PRETTY_FUNCTION__; }
};
template <> struct Declared<int> {
    template <int N> static const char *f() { return __PRETTY_FUNCTION__; }
};

static bool same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

int main()
{
    if (!same(TT<Declared, int>::f(),
              "static const char *TT<Declared, int>::f() [C = Declared, "
              "T = int]"))
        return 1;
    if (!same(Holder<int>::In<char>::f(),
              "static const char *Holder<int>::In<char>::f() [T = int, "
              "U = char]"))
        return 2;
    if (!same(Part<int *>::f(),
              "static const char *Part<int *>::f() [T = int *]"))
        return 3;
    if (!same(Declared<int>::f<3>(),
              "static const char *Declared<int>::f() [N = 3]"))
        return 4;
    return 0;
}
