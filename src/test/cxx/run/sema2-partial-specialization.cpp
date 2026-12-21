/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: <type_traits>'s building blocks: class template partial
   specializations ([temp.class.spec], chosen by [temp.class.spec.match],
   the most specialized by [temp.class.order]), a non-type parameter of
   an earlier parameter's type ([basic.scope.pdecl]/12), static data
   members of class templates instantiated ([temp.inst]/3), alias
   templates ([temp.alias]), typename-specifiers and dependent
   qualified-ids ([temp.res]/5, [temp.dep.expr]/3), mangled in a
   function template's signature (NT_4typeE) */
namespace lib {
template <class T, T v> struct integral_constant {
    static constexpr T value = v;
    using value_type = T;
    using type = integral_constant;
};
template <bool B> using bool_constant = integral_constant<bool, B>;
using true_type = bool_constant<true>;
using false_type = bool_constant<false>;

template <class T> struct is_pointer : false_type {};
template <class T> struct is_pointer<T *> : true_type {};
template <class T> struct is_reference : false_type {};
template <class T> struct is_reference<T &> : true_type {};
template <class T> struct is_reference<T &&> : true_type {};
template <class T, class U> struct is_same : false_type {};
template <class T> struct is_same<T, T> : true_type {};

template <bool, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;

template <class T> struct remove_pointer { using type = T; };
template <class T> struct remove_pointer<T *> { using type = T; };
template <class T> struct remove_pointer<T *const> { using type = T; };
template <class T> using remove_pointer_t = typename remove_pointer<T>::type;

template <class T> struct rank : integral_constant<int, 0> {};
template <class T, int N> struct rank<T[N]>
    : integral_constant<int, 1 + rank<T>::value> {};

/* two matching: the more specialized is chosen */
template <class T> struct depth { static const int value = 0; };
template <class T> struct depth<T *> { static const int value = 1; };
template <class T> struct depth<T **> { static const int value = 2; };
} // namespace lib

template <class T> struct box { using type = T; };

/* a dependent name in a function template's signature */
template <class T> typename T::type unbox(typename T::type x) { return x + 1; }

int main()
{
    static_assert(lib::is_pointer<int *>::value && !lib::is_pointer<int>::value);
    static_assert(lib::is_reference<int &>::value && lib::is_reference<int &&>::value);
    static_assert(lib::is_same<int, int>::value && !lib::is_same<int, long>::value);
    static_assert(lib::is_same<lib::remove_pointer_t<int *const>, int>::value);
    static_assert(lib::is_same<lib::true_type::type, lib::true_type>::value);
    static_assert(lib::rank<int[2][3]>::value == 2);
    static_assert(lib::depth<int>::value == 0 && lib::depth<int *>::value == 1 &&
                  lib::depth<int **>::value == 2);
    lib::enable_if_t<true, int> a = 3;
    lib::remove_pointer<long *>::type b = 4;
    int c = unbox<box<int>>(5);
    if (a + b + c != 13)
        return 1;
    return lib::integral_constant<int, 7>::value - 7;
}
