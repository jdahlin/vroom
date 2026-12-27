// [temp.dep.candidate]/1: argument-dependent lookup at the point of
// instantiation finds a better function declared after the template
// (WebKit's RefPtr: adopted)
namespace N {
inline int adopted(const void *) { return 1; }
template <class T> int adopt(T *p) { return adopted(p); }
template <class T> int adopt_auto(T *p)
{
    auto q = p;
    return adopted(q);
}
struct counted {};
inline int adopted(counted *) { return 5; }
}

int main()
{
    N::counted c;
    int i = 0;
    return N::adopt(&c) + N::adopt_auto(&c) + N::adopt(&i) - 11;
}
