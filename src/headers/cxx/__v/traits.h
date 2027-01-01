// <type_traits> [meta.type.synop], and the types of <cstddef> that everything needs.
#pragma once
#include <version>

namespace std
{

using size_t = decltype(sizeof(0));
using ptrdiff_t =
    decltype(static_cast<char *>(nullptr) - static_cast<char *>(nullptr));
using nullptr_t = decltype(nullptr);

inline namespace __v1
{

// [meta.help]
template <class _Tp, _Tp __v> struct integral_constant {
    static constexpr _Tp value = __v;
    using value_type = _Tp;
    using type = integral_constant;
    constexpr operator value_type() const noexcept
    {
        return __v;
    }
    constexpr value_type operator()() const noexcept
    {
        return __v;
    }
};
template <bool __b> using bool_constant = integral_constant<bool, __b>;
using true_type = integral_constant<bool, true>;
using false_type = integral_constant<bool, false>;

// A property that the compiler answers: the class of [meta.rqmts]/1, and its _v
#define _VXX_TRAIT1(__name, ...)                                               \
    template <class _Tp>                                                       \
    struct __name : integral_constant<bool, __VA_ARGS__> {};                   \
    template <class _Tp> inline constexpr bool __name##_v = __VA_ARGS__;
#define _VXX_TRAIT2(__name, ...)                                               \
    template <class _Tp, class _Up>                                            \
    struct __name : integral_constant<bool, __VA_ARGS__> {};                   \
    template <class _Tp, class _Up>                                            \
    inline constexpr bool __name##_v = __VA_ARGS__;

// [meta.unary.cat]
_VXX_TRAIT1(is_void, __is_void(_Tp))
_VXX_TRAIT1(is_null_pointer, __is_same(__remove_cv(_Tp), nullptr_t))
_VXX_TRAIT1(is_integral, __is_integral(_Tp))
_VXX_TRAIT1(is_floating_point, __is_floating_point(_Tp))
_VXX_TRAIT1(is_array, __is_array(_Tp))
_VXX_TRAIT1(is_pointer, __is_pointer(_Tp))
_VXX_TRAIT1(is_lvalue_reference, __is_lvalue_reference(_Tp))
_VXX_TRAIT1(is_rvalue_reference, __is_rvalue_reference(_Tp))
_VXX_TRAIT1(is_member_object_pointer, __is_member_object_pointer(_Tp))
_VXX_TRAIT1(is_member_function_pointer, __is_member_function_pointer(_Tp))
_VXX_TRAIT1(is_enum, __is_enum(_Tp))
_VXX_TRAIT1(is_union, __is_union(_Tp))
_VXX_TRAIT1(is_class, __is_class(_Tp))
_VXX_TRAIT1(is_function, __is_function(_Tp))

// [meta.unary.comp]
_VXX_TRAIT1(is_reference, __is_reference(_Tp))
_VXX_TRAIT1(is_arithmetic, __is_arithmetic(_Tp))
_VXX_TRAIT1(is_fundamental, __is_fundamental(_Tp))
_VXX_TRAIT1(is_object, __is_object(_Tp))
_VXX_TRAIT1(is_scalar, __is_scalar(_Tp))
_VXX_TRAIT1(is_compound, __is_compound(_Tp))
_VXX_TRAIT1(is_member_pointer, __is_member_pointer(_Tp))

// [meta.unary.prop]
_VXX_TRAIT1(is_const, __is_const(_Tp))
_VXX_TRAIT1(is_volatile, __is_volatile(_Tp))
_VXX_TRAIT1(is_trivially_copyable, __is_trivially_copyable(_Tp))
_VXX_TRAIT1(is_trivial, __is_trivial(_Tp))
_VXX_TRAIT1(is_standard_layout, __is_standard_layout(_Tp))
_VXX_TRAIT1(is_pod, __is_pod(_Tp))
_VXX_TRAIT1(is_empty, __is_empty(_Tp))
_VXX_TRAIT1(is_polymorphic, __is_polymorphic(_Tp))
_VXX_TRAIT1(is_abstract, __is_abstract(_Tp))
_VXX_TRAIT1(is_final, __is_final(_Tp))
_VXX_TRAIT1(is_aggregate, __is_aggregate(_Tp))
_VXX_TRAIT1(is_signed, __is_signed(_Tp))
_VXX_TRAIT1(is_unsigned, __is_unsigned(_Tp))
#if __cplusplus < 202002L
_VXX_TRAIT1(is_literal_type, __is_literal_type(_Tp))
#else
_VXX_TRAIT1(is_bounded_array, __is_bounded_array(_Tp))
_VXX_TRAIT1(is_unbounded_array, __is_unbounded_array(_Tp))
#endif
#if __cplusplus > 202002L
_VXX_TRAIT1(is_scoped_enum, __is_scoped_enum(_Tp))
#endif
_VXX_TRAIT1(has_unique_object_representations,
            __has_unique_object_representations(_Tp))
_VXX_TRAIT1(has_virtual_destructor, __has_virtual_destructor(_Tp))

template <class _Tp, class... _Args>
struct is_constructible
    : integral_constant<bool, __is_constructible(_Tp, _Args...)> {};
template <class _Tp, class... _Args>
inline constexpr bool is_constructible_v = __is_constructible(_Tp, _Args...);
template <class _Tp, class... _Args>
struct is_trivially_constructible
    : integral_constant<bool, __is_trivially_constructible(_Tp, _Args...)> {};
template <class _Tp, class... _Args>
inline constexpr bool is_trivially_constructible_v =
    __is_trivially_constructible(_Tp, _Args...);
template <class _Tp, class... _Args>
struct is_nothrow_constructible
    : integral_constant<bool, __is_nothrow_constructible(_Tp, _Args...)> {};
template <class _Tp, class... _Args>
inline constexpr bool is_nothrow_constructible_v =
    __is_nothrow_constructible(_Tp, _Args...);

// (T & and T && are void where a reference cannot be made, and then nothing is constructible from it)
_VXX_TRAIT1(is_default_constructible, __is_constructible(_Tp))
_VXX_TRAIT1(is_trivially_default_constructible,
            __is_trivially_constructible(_Tp))
_VXX_TRAIT1(is_nothrow_default_constructible, __is_nothrow_constructible(_Tp))
_VXX_TRAIT1(is_copy_constructible,
            __is_constructible(_Tp, __add_lvalue_reference(const _Tp)))
_VXX_TRAIT1(is_trivially_copy_constructible,
            __is_trivially_constructible(_Tp,
                                         __add_lvalue_reference(const _Tp)))
_VXX_TRAIT1(is_nothrow_copy_constructible,
            __is_nothrow_constructible(_Tp, __add_lvalue_reference(const _Tp)))
_VXX_TRAIT1(is_move_constructible,
            __is_constructible(_Tp, __add_rvalue_reference(_Tp)))
_VXX_TRAIT1(is_trivially_move_constructible,
            __is_trivially_constructible(_Tp, __add_rvalue_reference(_Tp)))
_VXX_TRAIT1(is_nothrow_move_constructible,
            __is_nothrow_constructible(_Tp, __add_rvalue_reference(_Tp)))

_VXX_TRAIT2(is_assignable, __is_assignable(_Tp, _Up))
_VXX_TRAIT2(is_trivially_assignable, __is_trivially_assignable(_Tp, _Up))
_VXX_TRAIT2(is_nothrow_assignable, __is_nothrow_assignable(_Tp, _Up))
_VXX_TRAIT1(is_copy_assignable,
            __is_assignable(__add_lvalue_reference(_Tp),
                            __add_lvalue_reference(const _Tp)))
_VXX_TRAIT1(is_trivially_copy_assignable,
            __is_trivially_assignable(__add_lvalue_reference(_Tp),
                                      __add_lvalue_reference(const _Tp)))
_VXX_TRAIT1(is_nothrow_copy_assignable,
            __is_nothrow_assignable(__add_lvalue_reference(_Tp),
                                    __add_lvalue_reference(const _Tp)))
_VXX_TRAIT1(is_move_assignable, __is_assignable(__add_lvalue_reference(_Tp),
                                                __add_rvalue_reference(_Tp)))
_VXX_TRAIT1(is_trivially_move_assignable,
            __is_trivially_assignable(__add_lvalue_reference(_Tp),
                                      __add_rvalue_reference(_Tp)))
_VXX_TRAIT1(is_nothrow_move_assignable,
            __is_nothrow_assignable(__add_lvalue_reference(_Tp),
                                    __add_rvalue_reference(_Tp)))

_VXX_TRAIT1(is_destructible, __is_destructible(_Tp))
_VXX_TRAIT1(is_trivially_destructible, __is_trivially_destructible(_Tp))
_VXX_TRAIT1(is_nothrow_destructible, __is_nothrow_destructible(_Tp))

// [meta.unary.prop.query]
template <class _Tp>
struct alignment_of : integral_constant<size_t, alignof(_Tp)> {};
template <class _Tp> inline constexpr size_t alignment_of_v = alignof(_Tp);
template <class _Tp>
struct rank : integral_constant<size_t, __array_rank(_Tp)> {};
template <class _Tp> inline constexpr size_t rank_v = __array_rank(_Tp);
template <class _Tp, unsigned __i = 0>
struct extent : integral_constant<size_t, __array_extent(_Tp, __i)> {};
template <class _Tp, unsigned __i = 0>
inline constexpr size_t extent_v = __array_extent(_Tp, __i);

// [meta.rel]
_VXX_TRAIT2(is_same, __is_same(_Tp, _Up))
_VXX_TRAIT2(is_base_of, __is_base_of(_Tp, _Up))
_VXX_TRAIT2(is_convertible, __is_convertible(_Tp, _Up))
#if __cplusplus >= 202002L
_VXX_TRAIT2(is_nothrow_convertible, __is_nothrow_convertible(_Tp, _Up))
_VXX_TRAIT2(is_layout_compatible, __is_layout_compatible(_Tp, _Up))
_VXX_TRAIT2(is_pointer_interconvertible_base_of,
            __is_pointer_interconvertible_base_of(_Tp, _Up))
#endif
#undef _VXX_TRAIT1
#undef _VXX_TRAIT2

// [meta.trans]
#define _VXX_TRANSFORM(__name, ...)                                            \
    template <class _Tp> struct __name {                                       \
        using type = __VA_ARGS__;                                              \
    };                                                                         \
    template <class _Tp> using __name##_t = __VA_ARGS__;
_VXX_TRANSFORM(remove_const, __remove_const(_Tp))
_VXX_TRANSFORM(remove_volatile, __remove_volatile(_Tp))
_VXX_TRANSFORM(remove_cv, __remove_cv(_Tp))
_VXX_TRANSFORM(add_const, const _Tp)
_VXX_TRANSFORM(add_volatile, volatile _Tp)
_VXX_TRANSFORM(add_cv, const volatile _Tp)
_VXX_TRANSFORM(remove_reference, __remove_reference_t(_Tp))
_VXX_TRANSFORM(add_lvalue_reference, __add_lvalue_reference(_Tp))
_VXX_TRANSFORM(add_rvalue_reference, __add_rvalue_reference(_Tp))
_VXX_TRANSFORM(make_signed, __make_signed(_Tp))
_VXX_TRANSFORM(make_unsigned, __make_unsigned(_Tp))
_VXX_TRANSFORM(remove_extent, __remove_extent(_Tp))
_VXX_TRANSFORM(remove_all_extents, __remove_all_extents(_Tp))
_VXX_TRANSFORM(remove_pointer, __remove_pointer(_Tp))
_VXX_TRANSFORM(add_pointer, __add_pointer(_Tp))
_VXX_TRANSFORM(decay, __decay(_Tp))
#if __cplusplus >= 202002L
_VXX_TRANSFORM(remove_cvref, __remove_cvref(_Tp))
template <class _Tp> struct type_identity {
    using type = _Tp;
};
template <class _Tp> using type_identity_t = typename type_identity<_Tp>::type;
#endif
#undef _VXX_TRANSFORM

template <class _Tp, bool = __is_enum(_Tp)> struct __underlying {};
template <class _Tp> struct __underlying<_Tp, true> {
    using type = __underlying_type(_Tp);
};
template <class _Tp> struct underlying_type : __underlying<_Tp> {};
template <class _Tp>
using underlying_type_t = typename underlying_type<_Tp>::type;

template <bool, class _Tp = void> struct enable_if {};
template <class _Tp> struct enable_if<true, _Tp> {
    using type = _Tp;
};
template <bool __b, class _Tp = void>
using enable_if_t = typename enable_if<__b, _Tp>::type;

// (the alias goes through a class of the condition alone, so it makes two classes in all)
template <bool> struct __select {
    template <class _Tp, class> using __type = _Tp;
};
template <> struct __select<false> {
    template <class, class _Up> using __type = _Up;
};
template <bool __b, class _Tp, class _Up>
using conditional_t = typename __select<__b>::template __type<_Tp, _Up>;
template <bool __b, class _Tp, class _Up> struct conditional {
    using type = conditional_t<__b, _Tp, _Up>;
};

template <class...> using void_t = void;

// [declval]
template <class _Tp> __add_rvalue_reference(_Tp) declval() noexcept;

// [meta.trans.other]: common_type
struct __no_type {};
template <class _Tp> struct __type_is {
    using type = _Tp;
};
template <class...> struct common_type;
template <class... _Tp>
using common_type_t = typename common_type<_Tp...>::type;
template <class... _Tp>
struct common_type
    : __builtin_common_type<common_type_t, __type_is, __no_type, _Tp...> {};

#if __cplusplus >= 202002L
// [meta.trans.other]/3: common_reference.  The names are its paragraphs'
template <class _From, class _To> struct __cv_as {
    using type = _To;
};
template <class _From, class _To> struct __cv_as<const _From, _To> {
    using type = const _To;
};
template <class _From, class _To> struct __cv_as<volatile _From, _To> {
    using type = volatile _To;
};
template <class _From, class _To> struct __cv_as<const volatile _From, _To> {
    using type = const volatile _To;
};
template <class _Xp, class _Yp>
using __cond_res =
    decltype(false ? declval<_Xp (&)()>()() : declval<_Yp (&)()>()());
template <class, class> struct __common_ref {};
template <class _Ap, class _Bp>
using __common_ref_t = typename __common_ref<_Ap, _Bp>::type;
template <class _Xp, class _Yp>
    requires __is_reference
(__cond_res<typename __cv_as<_Xp, _Yp>::type &,
            typename __cv_as<_Yp, _Xp>::type &>) struct __common_ref<_Xp &,
                                                                     _Yp &> {
    using type = __cond_res<typename __cv_as<_Xp, _Yp>::type &,
                            typename __cv_as<_Yp, _Xp>::type &>;
};
template <class _Xp, class _Yp>
    requires __is_convertible
(_Xp &&, __remove_reference_t(__common_ref_t<_Xp &, _Yp &>) &&) &&
    __is_convertible(_Yp &&, __remove_reference_t(__common_ref_t<_Xp &, _Yp &>)
                                 &&) struct __common_ref<_Xp &&, _Yp &&> {
    using type = __remove_reference_t(__common_ref_t<_Xp &, _Yp &>) &&;
};
template <class _Xp, class _Yp>
    requires __is_convertible
(_Xp &&,
 __common_ref_t<const _Xp &, _Yp &>) struct __common_ref<_Xp &&, _Yp &> {
    using type = __common_ref_t<const _Xp &, _Yp &>;
};
template <class _Xp, class _Yp>
struct __common_ref<_Xp &, _Yp &&> : __common_ref<_Yp &&, _Xp &> {};

template <class _Tp>
struct __ref_as { // the qualifiers and the reference of _Tp
    template <class _Up> using __on = typename __cv_as<_Tp, _Up>::type;
};
template <class _Tp> struct __ref_as<_Tp &> {
    template <class _Up> using __on = typename __cv_as<_Tp, _Up>::type &;
};
template <class _Tp> struct __ref_as<_Tp &&> {
    template <class _Up> using __on = typename __cv_as<_Tp, _Up>::type &&;
};
template <class _Tp, class _Up, template <class> class, template <class> class>
struct basic_common_reference {};

template <class...> struct common_reference {};
template <class... _Tp>
using common_reference_t = typename common_reference<_Tp...>::type;
template <class _Tp> struct common_reference<_Tp> {
    using type = _Tp;
};
template <class _Tp, class _Up>
using __basic_common_ref =
    typename basic_common_reference<__remove_cvref(_Tp), __remove_cvref(_Up),
                                    __ref_as<_Tp>::template __on,
                                    __ref_as<_Up>::template __on>::type;
template <class _Tp, class _Up> struct __common_ref2 {};
template <class _Tp, class _Up>
    requires requires { typename common_type_t<_Tp, _Up>; }
struct __common_ref2<_Tp, _Up> {
    using type = common_type_t<_Tp, _Up>;
};
template <class _Tp, class _Up>
struct common_reference<_Tp, _Up> : __common_ref2<_Tp, _Up> {};
template <class _Tp, class _Up>
    requires(__is_same(_Tp, _Up) &&
             (__is_reference(_Tp) || __is_same(_Tp, __remove_cv(_Tp))))
struct common_reference<_Tp, _Up> {
    using type = _Tp;
};
template <class _Tp, class _Up>
    requires(!__is_same(_Tp, _Up) && __is_reference(_Tp) &&
             __is_reference(_Up) &&
             requires { typename __common_ref_t<_Tp, _Up>; })
struct common_reference<_Tp, _Up> : __common_ref<_Tp, _Up> {};
template <class _Tp, class _Up>
    requires(!__is_same(_Tp, _Up) &&
             !(__is_reference(_Tp) && __is_reference(_Up) &&
               requires { typename __common_ref_t<_Tp, _Up>; }) &&
             requires { typename __basic_common_ref<_Tp, _Up>; })
struct common_reference<_Tp, _Up> {
    using type = __basic_common_ref<_Tp, _Up>;
};
template <class _Tp, class _Up>
    requires(
        !__is_same(_Tp, _Up) &&
        !(__is_reference(_Tp) && __is_reference(_Up) &&
          requires { typename __common_ref_t<_Tp, _Up>; }) &&
        !requires { typename __basic_common_ref<_Tp, _Up>; } &&
        requires { typename __cond_res<_Tp, _Up>; })
struct common_reference<_Tp, _Up> {
    using type = __cond_res<_Tp, _Up>;
};
template <class _Tp, class _Up, class _Vp, class... _Wp>
    requires requires { typename common_reference_t<_Tp, _Up>; }
struct common_reference<_Tp, _Up, _Vp, _Wp...>
    : common_reference<common_reference_t<_Tp, _Up>, _Vp, _Wp...> {};
#endif

// [meta.trans.other]: aligned_storage, aligned_union (deprecated in C++23)
template <size_t __n, size_t __align = __BIGGEST_ALIGNMENT__>
struct aligned_storage {
    struct type {
        alignas(__align) unsigned char __data[__n];
    };
};
template <size_t __n, size_t __align = __BIGGEST_ALIGNMENT__>
using aligned_storage_t = typename aligned_storage<__n, __align>::type;
template <size_t... __n> constexpr size_t __largest_of()
{
    size_t __m = 0;
    ((__m = __n > __m ? __n : __m), ...);
    return __m;
}
template <size_t __n, class... _Tp> struct aligned_union {
    static constexpr size_t alignment_value =
        __v1::__largest_of<alignof(_Tp)...>();
    using type = aligned_storage_t<__v1::__largest_of<__n, sizeof(_Tp)...>(),
                                   alignment_value>;
};
template <size_t __n, class... _Tp>
using aligned_union_t = typename aligned_union<__n, _Tp...>::type;

// [meta.logical]: the first that decides is the base, those behind it are not looked into
template <class...> struct conjunction : true_type {};
template <class _Bp> struct conjunction<_Bp> : _Bp {};
template <class _Bp, class... _Bn>
struct conjunction<_Bp, _Bn...>
    : conditional_t<bool(_Bp::value), conjunction<_Bn...>, _Bp> {};
template <class... _Bn>
inline constexpr bool conjunction_v = conjunction<_Bn...>::value;
template <class...> struct disjunction : false_type {};
template <class _Bp> struct disjunction<_Bp> : _Bp {};
template <class _Bp, class... _Bn>
struct disjunction<_Bp, _Bn...>
    : conditional_t<bool(_Bp::value), _Bp, disjunction<_Bn...>> {};
template <class... _Bn>
inline constexpr bool disjunction_v = disjunction<_Bn...>::value;
template <class _Bp>
struct negation : integral_constant<bool, !bool(_Bp::value)> {};
template <class _Bp> inline constexpr bool negation_v = !bool(_Bp::value);

// [func.require], [meta.rel]: INVOKE is the compiler's, members and all
template <class _Void, class _Fn, class... _Args> struct __invoke_answer {
    static constexpr bool __valid = false, __nothrow = false;
};
template <class _Fn, class... _Args>
struct __invoke_answer<
    void_t<decltype(__builtin_invoke(declval<_Fn>(), declval<_Args>()...))>,
    _Fn, _Args...> {
    static constexpr bool __valid = true;
    static constexpr bool __nothrow =
        noexcept(__builtin_invoke(declval<_Fn>(), declval<_Args>()...));
    using type =
        decltype(__builtin_invoke(declval<_Fn>(), declval<_Args>()...));
};
template <class _Rp, class _Answer, bool = _Answer::__valid>
struct __invoke_gives {
    static constexpr bool __valid = false, __nothrow = false;
};
template <class _Rp, class _Answer> struct __invoke_gives<_Rp, _Answer, true> {
    using _From = typename _Answer::type;
    static constexpr bool __valid =
        __is_void(_Rp) || __is_convertible(_From, _Rp);
    static constexpr bool __nothrow =
        _Answer::__nothrow &&
        (__is_void(_Rp) || __is_nothrow_convertible(_From, _Rp));
};
template <class _Fn, class... _Args>
struct invoke_result : __invoke_answer<void, _Fn, _Args...> {};
template <class _Fn, class... _Args>
using invoke_result_t = typename __invoke_answer<void, _Fn, _Args...>::type;
#if __cplusplus < 202002L
template <class> struct result_of;
template <class _Fn, class... _Args>
struct result_of<_Fn(_Args...)> : invoke_result<_Fn, _Args...> {};
template <class _Tp> using result_of_t = typename result_of<_Tp>::type;
#endif
template <class _Fn, class... _Args>
inline constexpr bool is_invocable_v =
    __invoke_answer<void, _Fn, _Args...>::__valid;
template <class _Fn, class... _Args>
inline constexpr bool is_nothrow_invocable_v =
    __invoke_answer<void, _Fn, _Args...>::__nothrow;
template <class _Rp, class _Fn, class... _Args>
inline constexpr bool is_invocable_r_v =
    __invoke_gives<_Rp, __invoke_answer<void, _Fn, _Args...>>::__valid;
template <class _Rp, class _Fn, class... _Args>
inline constexpr bool is_nothrow_invocable_r_v =
    __invoke_gives<_Rp, __invoke_answer<void, _Fn, _Args...>>::__nothrow;
template <class _Fn, class... _Args>
struct is_invocable : integral_constant<bool, is_invocable_v<_Fn, _Args...>> {};
template <class _Fn, class... _Args>
struct is_nothrow_invocable
    : integral_constant<bool, is_nothrow_invocable_v<_Fn, _Args...>> {};
template <class _Rp, class _Fn, class... _Args>
struct is_invocable_r
    : integral_constant<bool, is_invocable_r_v<_Rp, _Fn, _Args...>> {};
template <class _Rp, class _Fn, class... _Args>
struct is_nothrow_invocable_r
    : integral_constant<bool, is_nothrow_invocable_r_v<_Rp, _Fn, _Args...>> {};

#if __cplusplus >= 202002L
// [meta.const.eval]
constexpr bool is_constant_evaluated() noexcept
{
    return __builtin_is_constant_evaluated();
}
#endif

// [utility.swap] is here, since is_swappable asks for it.  [swappable.requirements]/3: __swap_answer is of swap(t, u)
// with both of these and what the arguments' namespaces have, so they are declared before it is defined
template <class _Void, class _Tp, class _Up> struct __swap_answer;
template <class _Tp, size_t __n>
constexpr enable_if_t<__swap_answer<void, _Tp &, _Tp &>::__valid> swap(
    _Tp (&__a)[__n],
    _Tp (&__b)[__n]) noexcept(__swap_answer<void, _Tp &, _Tp &>::__nothrow);
template <class _Tp>
constexpr enable_if_t<__is_constructible(_Tp, _Tp &&) &&
                      __is_assignable(_Tp &, _Tp &&)>
swap(_Tp &__a, _Tp &__b) noexcept(__is_nothrow_constructible(_Tp, _Tp &&) &&
                                  __is_nothrow_assignable(_Tp &, _Tp &&))
{
    _Tp __old(static_cast<_Tp &&>(__a));
    __a = static_cast<_Tp &&>(__b);
    __b = static_cast<_Tp &&>(__old);
}

template <class _Void, class _Tp, class _Up> struct __swap_answer {
    static constexpr bool __valid = false, __nothrow = false;
};
template <class _Tp, class _Up>
struct __swap_answer<void_t<decltype(swap(declval<_Tp>(), declval<_Up>())),
                            decltype(swap(declval<_Up>(), declval<_Tp>()))>,
                     _Tp, _Up> {
    static constexpr bool __valid = true;
    static constexpr bool __nothrow =
        noexcept(swap(declval<_Tp>(), declval<_Up>())) &&
        noexcept(swap(declval<_Up>(), declval<_Tp>()));
};
template <class _Tp, size_t __n>
constexpr enable_if_t<__swap_answer<void, _Tp &, _Tp &>::__valid>
swap(_Tp (&__a)[__n],
     _Tp (&__b)[__n]) noexcept(__swap_answer<void, _Tp &, _Tp &>::__nothrow)
{
    for (size_t __i = 0; __i != __n; ++__i)
        swap(__a[__i], __b[__i]);
}
template <class _Tp, class _Up>
inline constexpr bool is_swappable_with_v =
    __swap_answer<void, _Tp, _Up>::__valid;
template <class _Tp, class _Up>
inline constexpr bool is_nothrow_swappable_with_v =
    __swap_answer<void, _Tp, _Up>::__nothrow;
template <class _Tp>
inline constexpr bool is_swappable_v =
    __swap_answer<void, __add_lvalue_reference(_Tp),
                  __add_lvalue_reference(_Tp)>::__valid;
template <class _Tp>
inline constexpr bool is_nothrow_swappable_v =
    __swap_answer<void, __add_lvalue_reference(_Tp),
                  __add_lvalue_reference(_Tp)>::__nothrow;
template <class _Tp, class _Up>
struct is_swappable_with
    : integral_constant<bool, is_swappable_with_v<_Tp, _Up>> {};
template <class _Tp, class _Up>
struct is_nothrow_swappable_with
    : integral_constant<bool, is_nothrow_swappable_with_v<_Tp, _Up>> {};
template <class _Tp>
struct is_swappable : integral_constant<bool, is_swappable_v<_Tp>> {};
template <class _Tp>
struct is_nothrow_swappable
    : integral_constant<bool, is_nothrow_swappable_v<_Tp>> {};

} // namespace __v1
} // namespace std
