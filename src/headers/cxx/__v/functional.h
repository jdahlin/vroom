// <functional> [functional.syn].
//
// Not here yet: the searchers, move_only_function.
#pragma once
#include <__v/exception.h>
#include <__v/memory.h>
#include <__v/operations.h>
#include <__v/string_view.h>
#include <__v/tuple.h>

namespace std
{
inline namespace __v1
{

// [func.invoke]
template <class _Fn, class... _Args>
_VXX_CONSTEXPR20 invoke_result_t<_Fn, _Args...>
invoke(_Fn &&__fn,
       _Args &&...__args) noexcept(is_nothrow_invocable_v<_Fn, _Args...>)
{
    return __builtin_invoke(static_cast<_Fn &&>(__fn),
                            static_cast<_Args &&>(__args)...);
}
#if __cplusplus > 202002L
template <class _Rp, class _Fn, class... _Args>
constexpr _Rp invoke_r(_Fn &&__fn, _Args &&...__args) noexcept(
    is_nothrow_invocable_r_v<_Rp, _Fn, _Args...>)
{
    if constexpr (__is_void(_Rp))
        __builtin_invoke(static_cast<_Fn &&>(__fn),
                         static_cast<_Args &&>(__args)...);
    else
        return __builtin_invoke(static_cast<_Fn &&>(__fn),
                                static_cast<_Args &&>(__args)...);
}
#endif
#if __cplusplus >= 202002L
struct identity {
    using is_transparent = void;
    template <class _Tp> constexpr _Tp &&operator()(_Tp &&__t) const noexcept
    {
        return static_cast<_Tp &&>(__t);
    }
};
#endif

// [refwrap]
template <class _Tp> void __reference_to(_Tp &) noexcept;
template <class _Tp> void __reference_to(_Tp &&) = delete;
template <class _Tp> class reference_wrapper
{
    _Tp *__p;

  public:
    using type = _Tp;
    template <class _Up,
              class = enable_if_t<
                  !__is_same(__remove_cvref(_Up), reference_wrapper),
                  decltype(__v1::__reference_to<_Tp>(declval<_Up>()))>>
    _VXX_CONSTEXPR20 reference_wrapper(_Up &&__u) noexcept(
        noexcept(__v1::__reference_to<_Tp>(declval<_Up>())))
    {
        _Tp &__r = static_cast<_Up &&>(__u);
        __p = __builtin_addressof(__r);
    }
    _VXX_CONSTEXPR20
    reference_wrapper(const reference_wrapper &) noexcept = default;
    _VXX_CONSTEXPR20 reference_wrapper &
    operator=(const reference_wrapper &) noexcept = default;
    _VXX_CONSTEXPR20 operator _Tp &() const noexcept
    {
        return *__p;
    }
    _VXX_CONSTEXPR20 _Tp &get() const noexcept
    {
        return *__p;
    }
    template <class... _Args>
    _VXX_CONSTEXPR20 invoke_result_t<_Tp &, _Args...>
    operator()(_Args &&...__args) const
    {
        return __builtin_invoke(*__p, static_cast<_Args &&>(__args)...);
    }
};
template <class _Tp> reference_wrapper(_Tp &) -> reference_wrapper<_Tp>;
template <class _Tp>
_VXX_CONSTEXPR20 reference_wrapper<_Tp> ref(_Tp &__t) noexcept
{
    return reference_wrapper<_Tp>(__t);
}
template <class _Tp>
_VXX_CONSTEXPR20 reference_wrapper<_Tp> ref(reference_wrapper<_Tp> __t) noexcept
{
    return __t;
}
template <class _Tp> void ref(const _Tp &&) = delete;
template <class _Tp>
_VXX_CONSTEXPR20 reference_wrapper<const _Tp> cref(const _Tp &__t) noexcept
{
    return reference_wrapper<const _Tp>(__t);
}
template <class _Tp>
_VXX_CONSTEXPR20 reference_wrapper<const _Tp>
cref(reference_wrapper<_Tp> __t) noexcept
{
    return __t;
}
template <class _Tp> void cref(const _Tp &&) = delete;

// [func.not.fn]
template <class _Fn> struct __not {
    _Fn __fn;
#define _VXX_NOT(__qualifiers, _Ref)                                           \
    template <class... _Args>                                                  \
    _VXX_CONSTEXPR20 auto operator()(_Args &&...__args)                        \
        __qualifiers->decltype(!__builtin_invoke(declval<_Ref>(),              \
                                                 declval<_Args>()...))         \
    {                                                                          \
        return !__builtin_invoke(static_cast<_Ref>(__fn),                      \
                                 static_cast<_Args &&>(__args)...);            \
    }
    _VXX_NOT(&, _Fn &)
    _VXX_NOT(const &, const _Fn &)
    _VXX_NOT(&&, _Fn &&)
    _VXX_NOT(const &&, const _Fn &&)
#undef _VXX_NOT
};
template <class _Fn> _VXX_CONSTEXPR20 __not<__decay(_Fn)> not_fn(_Fn &&__fn)
{
    return {static_cast<_Fn &&>(__fn)};
}
#if __cplusplus < 202002L
// [depr.negators]
template <class _Pred> class unary_negate
{
    _Pred __p;

  public:
    using argument_type = typename _Pred::argument_type;
    using result_type = bool;
    constexpr explicit unary_negate(const _Pred &__x) : __p(__x)
    {
    }
    constexpr bool operator()(const argument_type &__x) const
    {
        return !__p(__x);
    }
};
template <class _Pred> constexpr unary_negate<_Pred> not1(const _Pred &__p)
{
    return unary_negate<_Pred>(__p);
}
template <class _Pred> class binary_negate
{
    _Pred __p;

  public:
    using first_argument_type = typename _Pred::first_argument_type;
    using second_argument_type = typename _Pred::second_argument_type;
    using result_type = bool;
    constexpr explicit binary_negate(const _Pred &__x) : __p(__x)
    {
    }
    constexpr bool operator()(const first_argument_type &__x,
                              const second_argument_type &__y) const
    {
        return !__p(__x, __y);
    }
};
template <class _Pred> constexpr binary_negate<_Pred> not2(const _Pred &__p)
{
    return binary_negate<_Pred>(__p);
}
#endif

// [func.memfn]
template <class _Mp> struct __member_call {
    _Mp __m;
    template <class... _Args>
    _VXX_CONSTEXPR20 auto operator()(_Args &&...__args) const
        noexcept(is_nothrow_invocable_v<const _Mp &, _Args...>)
            -> decltype(__builtin_invoke(declval<const _Mp &>(),
                                         declval<_Args>()...))
    {
        return __builtin_invoke(__m, static_cast<_Args &&>(__args)...);
    }
};
template <class _Rp, class _Tp>
_VXX_CONSTEXPR20 __member_call<_Rp _Tp::*> mem_fn(_Rp _Tp::*__m) noexcept
{
    return {__m};
}

// [func.bind]
template <class> struct is_placeholder : integral_constant<int, 0> {};
template <class _Tp> struct is_placeholder<const _Tp> : is_placeholder<_Tp> {};
template <class _Tp>
inline constexpr int is_placeholder_v = is_placeholder<_Tp>::value;
template <int> struct __placeholder {};
template <int __n>
struct is_placeholder<__placeholder<__n>> : integral_constant<int, __n> {};
namespace placeholders
{
inline constexpr __placeholder<1> _1{};
inline constexpr __placeholder<2> _2{};
inline constexpr __placeholder<3> _3{};
inline constexpr __placeholder<4> _4{};
inline constexpr __placeholder<5> _5{};
inline constexpr __placeholder<6> _6{};
inline constexpr __placeholder<7> _7{};
inline constexpr __placeholder<8> _8{};
inline constexpr __placeholder<9> _9{};
inline constexpr __placeholder<10> _10{};
} // namespace placeholders
template <class> struct is_bind_expression : false_type {};
template <class _Tp>
struct is_bind_expression<const _Tp> : is_bind_expression<_Tp> {};
template <class _Tp>
inline constexpr bool is_bind_expression_v = is_bind_expression<_Tp>::value;
template <class _Bound, class _Args>
constexpr decltype(auto) __bound_argument(_Bound &__b, _Args &__args)
{
    using _Tp = __remove_cv(_Bound);
    if constexpr (is_bind_expression<_Tp>::value)
        return __v1::apply(
            [&](auto &&...__xs) -> decltype(auto) {
                return __b(static_cast<decltype(__xs)>(__xs)...);
            },
            static_cast<_Args &&>(__args));
    else if constexpr (is_placeholder<_Tp>::value != 0)
        return __v1::get<static_cast<size_t>(is_placeholder<_Tp>::value) - 1>(
            static_cast<_Args &&>(__args));
    else if constexpr (!__is_same(__unwrap_decay<_Tp>, _Tp))
        return __b.get();
    else
        return (__b);
}
template <class _Rp, class _Fn, class... _Bound> class __bind
{
    _Fn __fn;
    tuple<_Bound...> __bound;

    template <class _Self, class _Args, size_t... __i>
    static constexpr decltype(auto) __call(_Self &__self, _Args &&__args,
                                           integer_sequence<size_t, __i...>)
    {
        if constexpr (__is_same(_Rp, __no_type))
            return __builtin_invoke(
                __self.__fn, __v1::__bound_argument(
                                 __v1::get<__i>(__self.__bound), __args)...);
        else
            return static_cast<_Rp>(__builtin_invoke(
                __self.__fn, __v1::__bound_argument(
                                 __v1::get<__i>(__self.__bound), __args)...));
    }

  public:
    template <class _Gn, class... _Args>
    constexpr explicit __bind(int, _Gn &&__g, _Args &&...__args)
        : __fn(static_cast<_Gn &&>(__g)),
          __bound(static_cast<_Args &&>(__args)...)
    {
    }
    template <class... _Args>
    _VXX_CONSTEXPR20 auto operator()(_Args &&...__args)
        -> decltype(__bind::__call(*static_cast<__bind *>(nullptr),
                                   tuple<_Args &&...>(declval<_Args>()...),
                                   make_index_sequence<sizeof...(_Bound)>()))
    {
        return __call(*this,
                      tuple<_Args &&...>(static_cast<_Args &&>(__args)...),
                      make_index_sequence<sizeof...(_Bound)>());
    }
    template <class... _Args>
    _VXX_CONSTEXPR20 auto operator()(_Args &&...__args) const
        -> decltype(__bind::__call(*static_cast<const __bind *>(nullptr),
                                   tuple<_Args &&...>(declval<_Args>()...),
                                   make_index_sequence<sizeof...(_Bound)>()))
    {
        return __call(*this,
                      tuple<_Args &&...>(static_cast<_Args &&>(__args)...),
                      make_index_sequence<sizeof...(_Bound)>());
    }
};
template <class _Rp, class _Fn, class... _Bound>
struct is_bind_expression<__bind<_Rp, _Fn, _Bound...>> : true_type {};
template <class _Fn, class... _Bound>
_VXX_CONSTEXPR20 __bind<__no_type, __decay(_Fn), __decay(_Bound)...>
bind(_Fn &&__fn, _Bound &&...__bound)
{
    return __bind<__no_type, __decay(_Fn), __decay(_Bound)...>(
        0, static_cast<_Fn &&>(__fn), static_cast<_Bound &&>(__bound)...);
}
template <class _Rp, class _Fn, class... _Bound>
_VXX_CONSTEXPR20 __bind<_Rp, __decay(_Fn), __decay(_Bound)...>
bind(_Fn &&__fn, _Bound &&...__bound)
{
    return __bind<_Rp, __decay(_Fn), __decay(_Bound)...>(
        0, static_cast<_Fn &&>(__fn), static_cast<_Bound &&>(__bound)...);
}
#if __cplusplus >= 202002L
// [func.bind.partial]
template <bool __after, class _Fn, class _Seq, class... _Bound>
struct __bound_part;
template <bool __after, class _Fn, size_t... __i, class... _Bound>
struct __bound_part<__after, _Fn, integer_sequence<size_t, __i...>, _Bound...> {
    _Fn __fn;
    tuple<_Bound...> __b;
#define _VXX_CALL(__qualifiers)                                                \
    template <class... _Args>                                                  \
        requires(!__after && is_invocable_v<_Fn __qualifiers,                  \
                                            _Bound __qualifiers..., _Args...>) \
    constexpr decltype(auto) operator()(_Args &&...__args) __qualifiers        \
    {                                                                          \
        return __builtin_invoke(                                               \
            static_cast<_Fn __qualifiers>(__fn),                               \
            __v1::get<__i>(                                                    \
                static_cast<tuple<_Bound...> __qualifiers>(__b))...,           \
            static_cast<_Args &&>(__args)...);                                 \
    }                                                                          \
    template <class... _Args>                                                  \
        requires(__after && is_invocable_v<_Fn __qualifiers, _Args...,         \
                                           _Bound __qualifiers...>)            \
    constexpr decltype(auto) operator()(_Args &&...__args) __qualifiers        \
    {                                                                          \
        return __builtin_invoke(                                               \
            static_cast<_Fn __qualifiers>(__fn),                               \
            static_cast<_Args &&>(__args)...,                                  \
            __v1::get<__i>(                                                    \
                static_cast<tuple<_Bound...> __qualifiers>(__b))...);          \
    }
    _VXX_CALL(&)
    _VXX_CALL(const &)
    _VXX_CALL(&&)
    _VXX_CALL(const &&)
#undef _VXX_CALL
};
template <class _Fn, class... _Bound>
constexpr auto bind_front(_Fn &&__fn, _Bound &&...__bound)
{
    return __bound_part<false, __decay(_Fn),
                        make_index_sequence<sizeof...(_Bound)>,
                        __decay(_Bound)...>{
        static_cast<_Fn &&>(__fn),
        tuple<__decay(_Bound)...>(static_cast<_Bound &&>(__bound)...)};
}
#if __cplusplus > 202002L
template <class _Fn, class... _Bound>
constexpr auto bind_back(_Fn &&__fn, _Bound &&...__bound)
{
    return __bound_part<true, __decay(_Fn),
                        make_index_sequence<sizeof...(_Bound)>,
                        __decay(_Bound)...>{
        static_cast<_Fn &&>(__fn),
        tuple<__decay(_Bound)...>(static_cast<_Bound &&>(__bound)...)};
}
#endif
#endif

// [func.wrap.func]: an object of three words or less, which moves as its bytes, is in the function itself.  One function
// for each target copies it and ends it, another one calls it
class bad_function_call : public exception
{
  public:
    bad_function_call() noexcept
    {
    }
    bad_function_call(const bad_function_call &) noexcept = default;
    bad_function_call &operator=(const bad_function_call &) noexcept = default;
    ~bad_function_call() noexcept override;
    const char *what() const noexcept override;
};
union __target {
    void *__p;
    void *__words[3];
};
struct __target_type {
    // a copy of what is in `from` to `to`; without a `to`, the end of it
    void (*__manage)(__target *__to, __target *__from);
    const void *(*__type)() noexcept; // its type_info
};
template <class _Fn>
inline constexpr bool __is_held =
    sizeof(_Fn) <= sizeof(__target) && alignof(_Fn) <= alignof(__target) &&
    __is_relocatable<_Fn>;
template <class _Fn> void __manage_target(__target *__to, __target *__from)
{
    if constexpr (__is_held<_Fn>) {
        _Fn *__f = reinterpret_cast<_Fn *>(__from);
        if (__to)
            ::new (static_cast<void *>(__to)) _Fn(*__f);
        else
            __f->~_Fn();
    } else {
        _Fn *__f = static_cast<_Fn *>(__from->__p);
        if (__to)
            __to->__p = new _Fn(*__f);
        else
            delete __f;
    }
}
template <class _Fn> const void *__type_of_target() noexcept
{
#ifdef __cpp_rtti
    return &typeid(_Fn);
#else
    return nullptr;
#endif
}
template <class _Fn>
inline constexpr __target_type __target_of = {
    (__is_held<_Fn> && __is_trivially_copyable(_Fn)) ? nullptr
                                                     : &__manage_target<_Fn>,
    &__type_of_target<_Fn>};

template <class> class function;
template <class _Tp> inline constexpr bool __is_function_object = false;
template <class _Sig>
inline constexpr bool __is_function_object<function<_Sig>> = true;
template <class _Rp, class _Fn, class... _Args>
_Rp __call_target(const __target &__t, _Args... __args)
{
    _Fn *__f;
    if constexpr (__is_held<_Fn>)
        __f = reinterpret_cast<_Fn *>(const_cast<__target *>(&__t));
    else
        __f = static_cast<_Fn *>(__t.__p);
    if constexpr (__is_void(_Rp))
        __builtin_invoke(*__f, static_cast<_Args &&>(__args)...);
    else
        return __builtin_invoke(*__f, static_cast<_Args &&>(__args)...);
}
template <class _Rp, class... _Args> class function<_Rp(_Args...)>
{
    __target __t;
    _Rp (*__call)(const __target &, _Args...) = nullptr;
    const __target_type *__of = nullptr;

    void __drop() noexcept
    {
        if (__of && __of->__manage)
            __of->__manage(nullptr, &__t);
    }

  public:
    using result_type = _Rp;

    function() noexcept
    {
    }
    function(nullptr_t) noexcept
    {
    }
    function(const function &__x)
    {
        if (__x.__of && __x.__of->__manage)
            __x.__of->__manage(&__t, const_cast<__target *>(&__x.__t));
        else
            __t = __x.__t;
        __call = __x.__call;
        __of = __x.__of;
    }
    function(function &&__x) noexcept
        : __t(__x.__t), __call(__x.__call), __of(__x.__of)
    {
        __x.__call = nullptr;
        __x.__of = nullptr;
    }
    template <class _Fn, class _Dn = __decay(_Fn),
              enable_if_t<!__is_same(_Dn, function) &&
                              is_invocable_r_v<_Rp, _Dn &, _Args...>,
                          int> = 0>
    function(_Fn &&__fn)
    {
        static_assert(__is_constructible(_Dn, const _Dn &),
                      "a target can be copied [func.wrap.func.con]/8");
        if constexpr (__is_pointer(_Dn) || __is_member_pointer(_Dn) ||
                      __is_function_object<_Dn>)
            if (!__fn)
                return;
        if constexpr (__is_held<_Dn>)
            ::new (static_cast<void *>(&__t)) _Dn(static_cast<_Fn &&>(__fn));
        else
            __t.__p = new _Dn(static_cast<_Fn &&>(__fn));
        __call = &__call_target<_Rp, _Dn, _Args...>;
        __of = &__target_of<_Dn>;
    }
    ~function()
    {
        __drop();
    }
    function &operator=(const function &__x)
    {
        function(__x).swap(*this);
        return *this;
    }
    function &operator=(function &&__x) noexcept
    {
        function(static_cast<function &&>(__x)).swap(*this);
        return *this;
    }
    function &operator=(nullptr_t) noexcept
    {
        __drop();
        __call = nullptr;
        __of = nullptr;
        return *this;
    }
    template <class _Fn, class _Dn = __decay(_Fn),
              enable_if_t<!__is_same(_Dn, function) &&
                              is_invocable_r_v<_Rp, _Dn &, _Args...>,
                          int> = 0>
    function &operator=(_Fn &&__fn)
    {
        function(static_cast<_Fn &&>(__fn)).swap(*this);
        return *this;
    }
    template <class _Fn>
    function &operator=(reference_wrapper<_Fn> __fn) noexcept
    {
        function(__fn).swap(*this);
        return *this;
    }
    void swap(function &__x) noexcept
    {
        const __target __old = __t;
        __t = __x.__t;
        __x.__t = __old;
        __v1::swap(__call, __x.__call);
        __v1::swap(__of, __x.__of);
    }
    explicit operator bool() const noexcept
    {
        return __call;
    }
    _Rp operator()(_Args... __args) const
    {
        if (!__call)
            __v1::__throw_bad_function_call();
        return __call(__t, static_cast<_Args &&>(__args)...);
    }
#ifdef __cpp_rtti
    const type_info &target_type() const noexcept
    {
        return __of ? *static_cast<const type_info *>(__of->__type())
                    : typeid(void);
    }
    template <class _Tp> _Tp *target() noexcept
    {
        if (!__of || !(target_type() == typeid(_Tp)))
            return nullptr;
        if constexpr (__is_held<_Tp>)
            return reinterpret_cast<_Tp *>(&__t);
        else
            return static_cast<_Tp *>(__t.__p);
    }
    template <class _Tp> const _Tp *target() const noexcept
    {
        return const_cast<function *>(this)->template target<_Tp>();
    }
#endif
};
template <class _Sig>
inline constexpr bool __is_relocatable<function<_Sig>> = true;
template <class _Rp, class... _Args>
function(_Rp (*)(_Args...)) -> function<_Rp(_Args...)>;
template <class> struct __signature {};
#define _VXX_SIGNATURE(...)                                                    \
    template <class _Rp, class _Tp, class... _Args>                            \
    struct __signature<_Rp (_Tp::*)(_Args...) __VA_ARGS__> {                   \
        using type = _Rp(_Args...);                                            \
    };
_VXX_SIGNATURE()
_VXX_SIGNATURE(const)
_VXX_SIGNATURE(&)
_VXX_SIGNATURE(const &)
_VXX_SIGNATURE(noexcept)
_VXX_SIGNATURE(const noexcept)
_VXX_SIGNATURE(& noexcept)
_VXX_SIGNATURE(const & noexcept)
#undef _VXX_SIGNATURE
template <class _Fn>
function(_Fn)
    -> function<typename __signature<decltype(&_Fn::operator())>::type>;
template <class _Rp, class... _Args>
bool operator==(const function<_Rp(_Args...)> &__f, nullptr_t) noexcept
{
    return !__f;
}
#if __cplusplus < 202002L
template <class _Rp, class... _Args>
bool operator==(nullptr_t, const function<_Rp(_Args...)> &__f) noexcept
{
    return !__f;
}
template <class _Rp, class... _Args>
bool operator!=(const function<_Rp(_Args...)> &__f, nullptr_t) noexcept
{
    return static_cast<bool>(__f);
}
template <class _Rp, class... _Args>
bool operator!=(nullptr_t, const function<_Rp(_Args...)> &__f) noexcept
{
    return static_cast<bool>(__f);
}
#endif
template <class _Rp, class... _Args>
void swap(function<_Rp(_Args...)> &__x, function<_Rp(_Args...)> &__y) noexcept
{
    __x.swap(__y);
}

} // namespace __v1
} // namespace std
