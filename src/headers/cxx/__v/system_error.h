// <system_error> [system.error.syn].
#pragma once
#include <__v/stdexcept.h>
#include <errno.h>

namespace std
{
inline namespace __v1
{

enum class errc {
    address_family_not_supported = EAFNOSUPPORT,
    address_in_use = EADDRINUSE,
    address_not_available = EADDRNOTAVAIL,
    already_connected = EISCONN,
    argument_list_too_long = E2BIG,
    argument_out_of_domain = EDOM,
    bad_address = EFAULT,
    bad_file_descriptor = EBADF,
    bad_message = EBADMSG,
    broken_pipe = EPIPE,
    connection_aborted = ECONNABORTED,
    connection_already_in_progress = EALREADY,
    connection_refused = ECONNREFUSED,
    connection_reset = ECONNRESET,
    cross_device_link = EXDEV,
    destination_address_required = EDESTADDRREQ,
    device_or_resource_busy = EBUSY,
    directory_not_empty = ENOTEMPTY,
    executable_format_error = ENOEXEC,
    file_exists = EEXIST,
    file_too_large = EFBIG,
    filename_too_long = ENAMETOOLONG,
    function_not_supported = ENOSYS,
    host_unreachable = EHOSTUNREACH,
    identifier_removed = EIDRM,
    illegal_byte_sequence = EILSEQ,
    inappropriate_io_control_operation = ENOTTY,
    interrupted = EINTR,
    invalid_argument = EINVAL,
    invalid_seek = ESPIPE,
    io_error = EIO,
    is_a_directory = EISDIR,
    message_size = EMSGSIZE,
    network_down = ENETDOWN,
    network_reset = ENETRESET,
    network_unreachable = ENETUNREACH,
    no_buffer_space = ENOBUFS,
    no_child_process = ECHILD,
    no_link = ENOLINK,
    no_lock_available = ENOLCK,
    no_message_available = ENODATA,
    no_message = ENOMSG,
    no_protocol_option = ENOPROTOOPT,
    no_space_on_device = ENOSPC,
    no_stream_resources = ENOSR,
    no_such_device_or_address = ENXIO,
    no_such_device = ENODEV,
    no_such_file_or_directory = ENOENT,
    no_such_process = ESRCH,
    not_a_directory = ENOTDIR,
    not_a_socket = ENOTSOCK,
    not_a_stream = ENOSTR,
    not_connected = ENOTCONN,
    not_enough_memory = ENOMEM,
    not_supported = ENOTSUP,
    operation_canceled = ECANCELED,
    operation_in_progress = EINPROGRESS,
    operation_not_permitted = EPERM,
    operation_not_supported = EOPNOTSUPP,
    operation_would_block = EWOULDBLOCK,
    owner_dead = EOWNERDEAD,
    permission_denied = EACCES,
    protocol_error = EPROTO,
    protocol_not_supported = EPROTONOSUPPORT,
    read_only_file_system = EROFS,
    resource_deadlock_would_occur = EDEADLK,
    resource_unavailable_try_again = EAGAIN,
    result_out_of_range = ERANGE,
    state_not_recoverable = ENOTRECOVERABLE,
    stream_timeout = ETIME,
    text_file_busy = ETXTBSY,
    timed_out = ETIMEDOUT,
    too_many_files_open_in_system = ENFILE,
    too_many_files_open = EMFILE,
    too_many_links = EMLINK,
    too_many_symbolic_link_levels = ELOOP,
    value_too_large = EOVERFLOW,
    wrong_protocol_type = EPROTOTYPE
};
template <class _Tp> struct is_error_code_enum : false_type {};
template <class _Tp> struct is_error_condition_enum : false_type {};
template <> struct is_error_condition_enum<errc> : true_type {};
template <class _Tp>
inline constexpr bool is_error_code_enum_v = is_error_code_enum<_Tp>::value;
template <class _Tp>
inline constexpr bool is_error_condition_enum_v =
    is_error_condition_enum<_Tp>::value;

// [syserr.errcat]
class error_code;
class error_condition;
class error_category
{
  public:
    constexpr error_category() noexcept = default;
    virtual ~error_category();
    error_category(const error_category &) = delete;
    error_category &operator=(const error_category &) = delete;
    virtual const char *name() const noexcept = 0;
    virtual error_condition default_error_condition(int) const noexcept;
    virtual bool equivalent(int, const error_condition &) const noexcept;
    virtual bool equivalent(const error_code &, int) const noexcept;
    virtual string message(int) const = 0;
    bool operator==(const error_category &__x) const noexcept
    {
        return this == &__x;
    }
#if __cplusplus >= 202002L
    strong_ordering operator<=>(const error_category &__x) const noexcept
    {
        return compare_three_way()(this, &__x);
    }
#else
    bool operator!=(const error_category &__x) const noexcept
    {
        return this != &__x;
    }
    bool operator<(const error_category &__x) const noexcept
    {
        return this < &__x;
    }
#endif
};
const error_category &generic_category() noexcept;
const error_category &system_category() noexcept;

// [syserr.errcode], [syserr.errcondition]
class error_condition
{
    int __v;
    const error_category *__c;

  public:
    error_condition() noexcept : __v(0), __c(&__v1::generic_category())
    {
    }
    error_condition(int __x, const error_category &__cat) noexcept
        : __v(__x), __c(&__cat)
    {
    }
    template <class _Ep,
              enable_if_t<is_error_condition_enum<_Ep>::value, int> = 0>
    error_condition(_Ep __e) noexcept
    {
        *this = make_error_condition(__e);
    }
    void assign(int __x, const error_category &__cat) noexcept
    {
        __v = __x;
        __c = &__cat;
    }
    void clear() noexcept
    {
        *this = error_condition();
    }
    int value() const noexcept
    {
        return __v;
    }
    const error_category &category() const noexcept
    {
        return *__c;
    }
    string message() const
    {
        return __c->message(__v);
    }
    explicit operator bool() const noexcept
    {
        return __v;
    }
};
inline error_condition make_error_condition(errc __e) noexcept
{
    return error_condition(static_cast<int>(__e), __v1::generic_category());
}
class error_code
{
    int __v;
    const error_category *__c;

  public:
    error_code() noexcept : __v(0), __c(&__v1::system_category())
    {
    }
    error_code(int __x, const error_category &__cat) noexcept
        : __v(__x), __c(&__cat)
    {
    }
    template <class _Ep, enable_if_t<is_error_code_enum<_Ep>::value, int> = 0>
    error_code(_Ep __e) noexcept
    {
        *this = make_error_code(__e);
    }
    void assign(int __x, const error_category &__cat) noexcept
    {
        __v = __x;
        __c = &__cat;
    }
    void clear() noexcept
    {
        *this = error_code();
    }
    int value() const noexcept
    {
        return __v;
    }
    const error_category &category() const noexcept
    {
        return *__c;
    }
    error_condition default_error_condition() const noexcept
    {
        return __c->default_error_condition(__v);
    }
    string message() const
    {
        return __c->message(__v);
    }
    explicit operator bool() const noexcept
    {
        return __v;
    }
};
inline error_code make_error_code(errc __e) noexcept
{
    return error_code(static_cast<int>(__e), __v1::generic_category());
}
inline bool operator==(const error_code &__x, const error_code &__y) noexcept
{
    return __x.category() == __y.category() && __x.value() == __y.value();
}
inline bool operator==(const error_code &__x,
                       const error_condition &__y) noexcept
{
    return __x.category().equivalent(__x.value(), __y) ||
           __y.category().equivalent(__x, __y.value());
}
inline bool operator==(const error_condition &__x,
                       const error_condition &__y) noexcept
{
    return __x.category() == __y.category() && __x.value() == __y.value();
}
#if __cplusplus >= 202002L
inline strong_ordering operator<=>(const error_code &__x,
                                   const error_code &__y) noexcept
{
    if (auto __c = __x.category() <=> __y.category(); __c != 0)
        return __c;
    return __x.value() <=> __y.value();
}
inline strong_ordering operator<=>(const error_condition &__x,
                                   const error_condition &__y) noexcept
{
    if (auto __c = __x.category() <=> __y.category(); __c != 0)
        return __c;
    return __x.value() <=> __y.value();
}
#else
inline bool operator==(const error_condition &__x,
                       const error_code &__y) noexcept
{
    return __y == __x;
}
#define _VXX_UNEQUAL_CODES(_Xp, _Yp)                                           \
    inline bool operator!=(const _Xp &__x, const _Yp &__y) noexcept            \
    {                                                                          \
        return !(__x == __y);                                                  \
    }
_VXX_UNEQUAL_CODES(error_code, error_code)
_VXX_UNEQUAL_CODES(error_code, error_condition)
_VXX_UNEQUAL_CODES(error_condition, error_code)
_VXX_UNEQUAL_CODES(error_condition, error_condition)
#undef _VXX_UNEQUAL_CODES
inline bool operator<(const error_code &__x, const error_code &__y) noexcept
{
    return __x.category() < __y.category() ||
           (__x.category() == __y.category() && __x.value() < __y.value());
}
inline bool operator<(const error_condition &__x,
                      const error_condition &__y) noexcept
{
    return __x.category() < __y.category() ||
           (__x.category() == __y.category() && __x.value() < __y.value());
}
#endif
template <> struct hash<error_code> {
    size_t operator()(const error_code &__x) const noexcept
    {
        return reinterpret_cast<size_t>(&__x.category()) +
               static_cast<size_t>(__x.value());
    }
};
template <> struct hash<error_condition> {
    size_t operator()(const error_condition &__x) const noexcept
    {
        return reinterpret_cast<size_t>(&__x.category()) +
               static_cast<size_t>(__x.value());
    }
};

// [syserr.syserr]
class system_error : public runtime_error
{
    error_code __c;

  public:
    system_error(error_code __e, const string &__s);
    system_error(error_code __e, const char *__s);
    system_error(error_code __e);
    system_error(int __x, const error_category &__cat, const string &__s)
        : system_error(error_code(__x, __cat), __s)
    {
    }
    system_error(int __x, const error_category &__cat, const char *__s)
        : system_error(error_code(__x, __cat), __s)
    {
    }
    system_error(int __x, const error_category &__cat)
        : system_error(error_code(__x, __cat))
    {
    }
    system_error(const system_error &) noexcept = default;
    system_error &operator=(const system_error &) noexcept = default;
    ~system_error() noexcept override;
    const error_code &code() const noexcept
    {
        return __c;
    }
};
[[noreturn]] void __throw_system_error(int, const char *);

} // namespace __v1
} // namespace std
