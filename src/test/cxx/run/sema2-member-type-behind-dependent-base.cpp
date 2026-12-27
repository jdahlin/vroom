/* cxx-run-flags: -std=c++20 */
/* [temp.dep.type]/4: a member of a specialization that the parser finds
   nothing for behind a dependent base whose template it knows (the base's
   explicit specialization has it) is a type where only a type can stand:
   the first parameter of a pointer to function's declarator (Boost.Mpl's
   MPL_ASSERT, `(void (*)(has_key<m, int>::type))0`) */
template <class T> struct A {};
template <> struct A<int> {
    typedef int c;
};
template <class T> struct G : A<T> {};

int twice(int v)
{
    return 2 * v;
}

int main()
{
    G<int>::c v = 2;
    int (*k)(G<int>::c) = (int (*)(G<int>::c))nullptr;
    k = twice;
    return k(v) != 4;
}
