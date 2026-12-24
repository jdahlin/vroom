/* diag-vxx-flags: -fsema2 -std=c++20 -fsyntax-only */
/* what the parse once kept as tokens without a diagnostic */
template <class T, class U> int pair = 0;
pair<, > auto equal = 0;
struct S {
    S(int);
    S();
    ~S();
    void own() { S::~S(); }
};
void constructor_named(int a) { S::S(a); }
void no_object() { S::~S(); }
namespace ns
{
struct B;
}
ns::B<int> *no_template;
template <int... a> constexpr auto capture = [z = a...](auto f) { return f(z...); };
struct Two {
    int a, b;
};
void pointers(Two s)
{
    auto *[x, y] = s;
    auto *const [k, l] = s;
    auto Two::*[m, n] = s;
    x = y;
}
template <typename T> __attribute__((unused)) concept C = true;
template <typename T> struct R {
    R(T);
};
template <typename T> R(T) requires true->R<T>;
[[deprecated]] using Alias = int;
