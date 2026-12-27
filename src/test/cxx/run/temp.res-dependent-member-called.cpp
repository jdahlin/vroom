/* cxx-run-flags: -std=c++20 */
// [temp.res]/6: M<T>::key() without typename is a call of a member, although
// the primary template's key is a class; an error only when instantiated
// (ANGLE's TMap, whose constructor is never used).
template <class T> struct M {
    struct key {};
    M() = default;
    M(const key &, int) {}
};
template <> struct M<char> {
    static int key() { return 3; }
};
template <class T> struct Derived : M<T> {
    Derived() = default;
    Derived(int n) : M<T>(M<T>::key(), n) {}
};
template <class T> int call() { return M<T>::key() + 1; }
int main()
{
    Derived<int> d;
    (void)d;
    return call<char>() - 4;
}
