/* cxx-run-flags: -std=c++20 */
/* [temp.class.order], P3310 as clang has it: L<T, traits<T>, alloc<T>> is more
   specialized than L<T, traits<T>>, whose L is deduced with the further
   argument as its default (Boost.Core's type_name of a basic_string) */
template <class T> struct traits {};
template <class T> struct alloc {};
template <class C, class T = traits<C>, class A = alloc<C>> struct string {};
template <class C, class T = traits<C>> struct view {};
template <class T> struct Kind { static constexpr int value = 0; };
template <template <class, class, class> class L, class C>
struct Kind<L<C, traits<C>, alloc<C>>> { static constexpr int value = 3; };
template <template <class, class> class L, class C>
struct Kind<L<C, traits<C>>> { static constexpr int value = 2; };
template <template <class...> class L, class... T>
struct Kind<L<T...>> { static constexpr int value = 1; };
static_assert(Kind<string<int>>::value == 3);
static_assert(Kind<view<int>>::value == 2);
static_assert(Kind<string<int, int>>::value == 1);
int main() { return 0; }
