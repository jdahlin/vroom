// [dcl.fct]/13: a typedef of function type declares a function template
// (template<class T> ftype f;), which a later definition with the same
// type defines.
typedef int ftype(int);
template <class T> ftype f;
template <class T> int f(int x) { return x + static_cast<int>(sizeof(T)); }
typedef void vtype();
template <class T> vtype g;
int g_calls;
template <class T> void g() { g_calls += static_cast<int>(sizeof(T)); }
int main()
{
    if (f<char>(1) != 2 || f<int>(1) != 5)
        return 1;
    g<short>();
    g<char>();
    int (*p)(int) = &f<char>;
    if (p(3) != 4 || g_calls != 3)
        return 2;
    return 0;
}
