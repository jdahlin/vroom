/* cxx-run-flags: -std=c++20 */
// A compound requirement's `-> C` names a concept of two parameters, the
// second with a default ([temp.param]/4: C<U>): boost cobalt's awaitable_type.
template <class T> struct is_int { static constexpr bool value = false; };
template <> struct is_int<int> { static constexpr bool value = true; };
template <class T, class P = void>
concept int_like = is_int<T>::value;

template <class T>
concept yields_int = requires(T t) {
    { t.get() } -> int_like;
};

struct A { int get(); };
struct B { long get(); };

static_assert(yields_int<A>);
static_assert(!yields_int<B>);

int main() { return 0; }
