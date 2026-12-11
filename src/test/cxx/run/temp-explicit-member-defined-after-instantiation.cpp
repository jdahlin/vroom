/* cxx-run-flags: -std=c++98 */
/* [temp.explicit]/12: a member defined after the class's explicit
   instantiation definition is not instantiated by it, but by its use */
template <typename T> struct A {
    int f();
    int g();
};
template <typename T> int A<T>::g() { return 2; }
template struct A<int>;
template <typename T> int A<T>::f() { return 5; }

int main()
{
    A<int> a;
    if (a.f() + a.g() != 7)
        return 1;
    return 0;
}
