/* cxx-run-flags: -std=c++20 -fno-sema2 */
// [impl.clang] __PRETTY_FUNCTION__ of a generic lambda in a template: the
// types of the template around it in its parameters, its own as written; of
// a lambda that is no template, as written.
extern "C" int strcmp(const char *, const char *);
extern "C" int puts(const char *);
int wrong;
void same(const char *name, const char *expected)
{
    if (strcmp(name, expected)) {
        puts(name);
        wrong++;
    }
}
template <class T> void g(T t)
{
    [](auto a, const T b, T &c, auto *d) {
        same(__PRETTY_FUNCTION__,
             "auto g(int)::(lambda)::operator()(auto, const int, int &, "
             "auto *) const [a:auto = double, d:auto = int]");
    }(1.0, t, t, &t);
    [](T b) {
        same(__PRETTY_FUNCTION__,
             "auto g(int)::(lambda)::operator()(T) const");
    }(t);
    []<class X>(X x, T b) {
        same(__PRETTY_FUNCTION__,
             "auto g(int)::(lambda)::operator()(X, int) const [X = char]");
    }('x', t);
}
template <class... Ts> void h(Ts... t)
{
    [](auto a, Ts... rest) {
        same(__PRETTY_FUNCTION__,
             "auto h(int, char)::(lambda)::operator()(auto, int, char) const "
             "[a:auto = int]");
    }(1, t...);
}

int main()
{
    g(1);
    h(1, 'c');
    return wrong;
}
