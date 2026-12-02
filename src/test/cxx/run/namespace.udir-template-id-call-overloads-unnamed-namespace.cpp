/* [namespace.udir]/6, [temp.arg.explicit]: a call with explicit template
   arguments of a name that namespace scope declares as a template and an
   unnamed namespace declares as another one: both are candidates, each by
   its own parameters (V8's SearchString in string.cc and string-search.h). */
namespace n {
template <class S, class P> int search(S s, P p, int start)
{
    return 1;
}
namespace {
struct Flat {
    int v;
};
template <class T> int search(Flat f, T t, int start)
{
    return 2;
}
} // namespace
int call(Flat f, int x)
{
    return search<int>(f, x, 0);
}
int call_other(int a, int b)
{
    return search<int, int>(a, b, 0);
}
} // namespace n

int main()
{
    n::Flat f{1};
    if (n::call(f, 5) != 2)
        return 1;
    if (n::call_other(1, 2) != 1)
        return 2;
    return 0;
}
