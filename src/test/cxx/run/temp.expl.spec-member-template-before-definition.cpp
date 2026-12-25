/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.expl.spec]/16: a member template explicitly specialized for a given
// implicit instantiation of its class template, before the member template's
// own definition is seen: the definition is every other specialization's
template <class T> struct Traversal {
    static int first(int n) { return first_template(n); }
    static int next(int n) { return next_template(n) + next_template(n, 1); }

  private:
    template <class C> static int first_template(C c);
    template <class C> static int next_template(C c);
    template <class C> static int next_template(C c, int within);
};
struct Element {
};
struct ElementTraversal : Traversal<Element> {
};
template <>
template <class C>
inline int Traversal<Element>::first_template(C c)
{
    return c + 100;
}
template <>
template <class C>
inline int Traversal<Element>::next_template(C c, int within)
{
    return c + within + 1000;
}
template <class T>
template <class C>
inline int Traversal<T>::first_template(C c)
{
    return c + 1;
}
template <class T>
template <class C>
inline int Traversal<T>::next_template(C c)
{
    return c + 2;
}
template <class T>
template <class C>
inline int Traversal<T>::next_template(C c, int within)
{
    return c + within + 3;
}
// (declared so before the definition, and defined after it)
template <class T> struct Later {
    template <class C> int f(C c);
};
template <> template <class C> int Later<char>::f(C c);
template <class T> template <class C> int Later<T>::f(C c) { return c + 1; }
template <> template <class C> int Later<char>::f(C c) { return c + 2; }
int main()
{
    if (Later<char>().f(1) != 3 || Later<int>().f(1) != 2)
        return 4;
    if (ElementTraversal::first(5) != 105 || Traversal<int>::first(5) != 6)
        return 1;
    if (ElementTraversal::next(5) != 7 + 1006)
        return 2;
    return Traversal<int>::next(5) != 7 + 9;
}
