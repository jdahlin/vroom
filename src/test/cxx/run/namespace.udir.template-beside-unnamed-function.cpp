/* [namespace.udir]/6, [namespace.unnamed]/1: a function of the unnamed
   namespace and a function template of the enclosing one are one overload
   set */
namespace n {
template <typename T> int copy(T *, const T *, unsigned long)
{
    return 1;
}
namespace {
int copy(const char *, unsigned long)
{
    return 7;
}
}
struct factory {
    int run(const char *p);
};
int factory::run(const char *p)
{
    int r = 0;
    char buffer[4];
    r = copy(p, 3) * 10;
    return r + copy(buffer, p, 3);
}
}

int main()
{
    n::factory f;
    return f.run("abc") != 71;
}
