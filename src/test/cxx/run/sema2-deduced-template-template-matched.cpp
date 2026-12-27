/* cxx-run-flags: -std=c++20 */
/* [temp.arg.template]/3: a template template-parameter is deduced from a
   template that matches it: template <auto...> class L is not list of
   template <class...> struct list, whose list<> has no argument to tell
   (Boost.Mp11's mp_size_impl, mp_rename_impl) */
template <class L> struct size_impl {};
template <template <class...> class L, class... T> struct size_impl<L<T...>> { static const int value = sizeof...(T); };
template <template <auto...> class L, auto... A> struct size_impl<L<A...>> { static const int value = sizeof...(A); };
template <class... T> struct list {};
template <auto... A> struct vlist {};
static_assert(size_impl<list<>>::value == 0);
static_assert(size_impl<list<int>>::value == 1);
static_assert(size_impl<vlist<>>::value == 0);
static_assert(size_impl<vlist<1, 2>>::value == 2);
int main() {}
