/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [ext:gnu_attributes] abi_tag in names (its own and those of a
   type it has), using_if_exists, clang's nullability qualifiers, and member
   templates declared with leading attributes */
struct __attribute__((abi_tag("t"))) S {
    int x;
    int get() const { return x; }
};
S make() { return S{1}; }
S global;
S *array[2];
template <class T> S templated(T) { return S{2}; }
struct Outer {
    S member() { return S{3}; }
    static S shared;
};
S Outer::shared;
namespace named { S inside; }
int take(S s) { return s.x; }
inline namespace v2 __attribute__((abi_tag("v2"))) {
struct Versioned {
    int y;
};
}
Versioned versioned() { return {4}; }

struct Holder {
    template <class T> [[nodiscard]] static int declared(T x);
    template <class T>
    __attribute__((abi_tag("m"))) int tagged(T &value) const;
    template <class T> [[maybe_unused]] static constexpr int size = sizeof(T);
};
template <class T> int Holder::declared(T x) { return x; }
template <class T> int Holder::tagged(T &value) const { return value; }

namespace source {
int one() { return 1; }
}
using source::one __attribute__((using_if_exists));
using source::none __attribute__((using_if_exists));

int read(int *_Nonnull const p, int **_Nullable *_Nonnull q)
{
    return *p + (q ? 0 : 1);
}
static_assert(__is_same(int *, int *_Nullable));

int main()
{
    Holder holder;
    Outer outer;
    int value = 5;
    global.x = make().get() + templated(0).x + outer.member().x;
    Outer::shared.x = named::inside.x = take(global);
    int sum = take(Outer::shared) + versioned().y + Holder::declared(value) +
              holder.tagged(value) + Holder::size<int> + one() +
              read(&value, 0 ? nullptr : nullptr) + (array[0] == nullptr);
    return sum == 32 ? 0 : sum;
}
