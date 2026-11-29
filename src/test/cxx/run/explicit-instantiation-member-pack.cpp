// [temp.explicit], [temp.deduct.decl]: an explicit instantiation of a member
// function template with some arguments written and a trailing pack deduced
// (partition_alloc's FreeInline)
extern "C" int printf(const char *, ...);
struct root {
    template <int F = 0, class... H> int release(void *, H... hint);
    template <int F, class T> static int twice(T t);
};
template <int F, class... H> int root::release(void *, H... hint)
{
    return F * 100 + static_cast<int>(sizeof...(hint));
}
template <int F, class T> int root::twice(T t)
{
    return F * static_cast<int>(t);
}
template int root::release<1>(void *);
template int root::release<2>(void *, int);
template int root::release<3>(void *, int, char);
template int root::twice<2>(int);
int main()
{
    root r;
    int a = r.release<1>(nullptr), b = r.release<2>(nullptr, 1),
        c = r.release<3>(nullptr, 1, 'a'), d = root::twice<2>(21);
    printf("%d %d %d %d\n", a, b, c, d);
    return a != 100 || b != 201 || c != 302 || d != 42;
}
