// <exception> [exception.syn] and <typeinfo> [typeinfo.syn].  The classes are libc++abi's.
#pragma once
#include <__v/utility.h>
#if __cplusplus >= 202002L
#include <__v/compare.h>
#endif

namespace std
{

class exception
{
  public:
    exception() noexcept
    {
    }
    exception(const exception &) noexcept = default;
    exception &operator=(const exception &) noexcept = default;
    virtual ~exception() noexcept;
    virtual const char *what() const noexcept;
};
class bad_exception : public exception
{
  public:
    bad_exception() noexcept
    {
    }
    bad_exception(const bad_exception &) noexcept = default;
    bad_exception &operator=(const bad_exception &) noexcept = default;
    ~bad_exception() noexcept override;
    const char *what() const noexcept override;
};

using terminate_handler = void (*)();
terminate_handler get_terminate() noexcept;
terminate_handler set_terminate(terminate_handler) noexcept;
[[noreturn]] void terminate() noexcept;

inline namespace __v1
{

int uncaught_exceptions() noexcept;
#if __cplusplus < 202002L
bool uncaught_exception() noexcept;
#endif

// [propagation]
class exception_ptr;
exception_ptr current_exception() noexcept;
[[noreturn]] void rethrow_exception(exception_ptr);
class exception_ptr
{
    void *__thrown = nullptr;
    void __hold() const noexcept;
    void __drop() const noexcept;
    friend exception_ptr current_exception() noexcept;
    friend void rethrow_exception(exception_ptr);

  public:
    exception_ptr() noexcept = default;
    exception_ptr(nullptr_t) noexcept
    {
    }
    exception_ptr(const exception_ptr &__p) noexcept : __thrown(__p.__thrown)
    {
        if (__thrown)
            __hold();
    }
    exception_ptr(exception_ptr &&__p) noexcept : __thrown(__p.__thrown)
    {
        __p.__thrown = nullptr;
    }
    exception_ptr &operator=(exception_ptr __p) noexcept
    {
        void *__old = __thrown;
        __thrown = __p.__thrown;
        __p.__thrown = __old;
        return *this;
    }
    ~exception_ptr()
    {
        if (__thrown)
            __drop();
    }
    explicit operator bool() const noexcept
    {
        return __thrown;
    }
    friend bool operator==(const exception_ptr &__a,
                           const exception_ptr &__b) noexcept
    {
        return __a.__thrown == __b.__thrown;
    }
    friend bool operator!=(const exception_ptr &__a,
                           const exception_ptr &__b) noexcept
    {
        return __a.__thrown != __b.__thrown;
    }
};
template <class _Ep> exception_ptr make_exception_ptr(_Ep __e) noexcept
{
#if __cpp_exceptions
    try {
        throw __e;
    } catch (...) {
        return __v1::current_exception();
    }
#else
    return {};
#endif
}

// [except.nested]
class nested_exception
{
    exception_ptr __ptr = __v1::current_exception();

  public:
    nested_exception() noexcept = default;
    nested_exception(const nested_exception &) noexcept = default;
    nested_exception &operator=(const nested_exception &) noexcept = default;
    virtual ~nested_exception();
    [[noreturn]] void rethrow_nested() const;
    exception_ptr nested_ptr() const noexcept
    {
        return __ptr;
    }
};
template <class _Tp> struct __nested : _Tp, nested_exception {
    explicit __nested(const _Tp &__t) : _Tp(__t)
    {
    }
    explicit __nested(_Tp &&__t) : _Tp(static_cast<_Tp &&>(__t))
    {
    }
};
#if __cpp_exceptions
template <class _Tp> [[noreturn]] void throw_with_nested(_Tp &&__t)
{
    using _Up = __decay(_Tp);
    if constexpr (__is_class(_Up) && !__is_final(_Up) &&
                  !__is_base_of(nested_exception, _Up))
        throw __nested<_Up>(static_cast<_Tp &&>(__t));
    else
        throw static_cast<_Tp &&>(__t);
}
#endif
template <class _Ep> void rethrow_if_nested([[maybe_unused]] const _Ep &__e)
{
    if constexpr (__is_polymorphic(_Ep) &&
                  (!__is_base_of(nested_exception, _Ep) ||
                   __is_convertible(const _Ep *, const nested_exception *))) {
#if __cpp_rtti
        if (auto *__n = dynamic_cast<const nested_exception *>(
                __builtin_addressof(__e)))
            if (__n->nested_ptr())
                __n->rethrow_nested();
#endif
    }
}

} // namespace __v1

// [type.info]
class type_info
{
  protected:
    const char *__type_name;
    explicit type_info(const char *__n) : __type_name(__n)
    {
    }

  public:
    type_info(const type_info &) = delete;
    type_info &operator=(const type_info &) = delete;
    virtual ~type_info();
    const char *name() const noexcept
    {
        return __type_name;
    }
    // (one address for each type: the linker joins the names of all images)
    bool before(const type_info &__t) const noexcept
    {
        return __type_name < __t.__type_name;
    }
    size_t hash_code() const noexcept
    {
        return reinterpret_cast<size_t>(__type_name);
    }
#if __cplusplus > 202002L
    constexpr
#endif
        bool operator==(const type_info &__t) const noexcept
    {
#if __cplusplus > 202002L
        if (__builtin_is_constant_evaluated())
            return this == __builtin_addressof(__t);
#endif
        return __type_name == __t.__type_name;
    }
#if __cplusplus < 202002L
    bool operator!=(const type_info &__t) const noexcept
    {
        return __type_name != __t.__type_name;
    }
#endif
};
class bad_cast : public exception
{
  public:
    bad_cast() noexcept;
    bad_cast(const bad_cast &) noexcept = default;
    bad_cast &operator=(const bad_cast &) noexcept = default;
    ~bad_cast() noexcept override;
    const char *what() const noexcept override;
};
class bad_typeid : public exception
{
  public:
    bad_typeid() noexcept;
    bad_typeid(const bad_typeid &) noexcept = default;
    bad_typeid &operator=(const bad_typeid &) noexcept = default;
    ~bad_typeid() noexcept override;
    const char *what() const noexcept override;
};

} // namespace std
