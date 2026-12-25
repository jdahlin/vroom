/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.expl.spec]/2, [temp.spec.partial], [dcl.spec.auto]/4: specializations of
// a variable template declared auto, outside its namespace or class
namespace Web {
template <class> inline constexpr auto variant_like = false;
template <class> struct List {
};
struct Flow {
};
template <class> inline constexpr int offset = 0;
constexpr int base = 7;
}
constexpr int base = 1;
struct Class {
    template <class> static constexpr auto value = 1;
};
template <> inline constexpr auto Web::variant_like<Web::Flow> = true;
template <class T>
inline constexpr auto Web::variant_like<Web::List<T>> = sizeof(T);
template <> constexpr auto Class::value<int> = 2.5;

static_assert(Web::variant_like<Web::Flow> && !Web::variant_like<int>);
static_assert(Class::value<int> == 2.5 && Class::value<char> == 1);

// [basic.lookup.unqual]/14: names after the declarator-id are the namespace's
template <class T> inline constexpr int Web::offset<T *> = base + sizeof(T);
template <> inline constexpr int Web::offset<int> = base;
static_assert(Web::offset<int *> == 11 && Web::offset<int> == 7);

int main()
{
    return Web::variant_like<Web::List<int>> != sizeof(int);
}
