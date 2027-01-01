// <stdexcept> [stdexcept.syn].  The classes are ours, not libc++abi's, whose layout is libc++'s.
#pragma once
#include <__v/exception.h>
#include <__v/string.h>

namespace std
{
inline namespace __v1
{

// a text that copies share, since a copy of an exception may not throw ([exception]/2)
class __shared_text
{
    char *__p;

  public:
    explicit __shared_text(const char *, size_t);
    __shared_text(const __shared_text &) noexcept;
    __shared_text &operator=(const __shared_text &) noexcept;
    ~__shared_text();
    const char *__text() const noexcept
    {
        return __p;
    }
};

class logic_error : public exception
{
    __shared_text __t;

  public:
    explicit logic_error(const string &__s) : __t(__s.data(), __s.size())
    {
    }
    explicit logic_error(const char *__s) : __t(__s, __builtin_strlen(__s))
    {
    }
    logic_error(const logic_error &) noexcept = default;
    logic_error &operator=(const logic_error &) noexcept = default;
    ~logic_error() noexcept override;
    const char *what() const noexcept override;
};
class runtime_error : public exception
{
    __shared_text __t;

  public:
    explicit runtime_error(const string &__s) : __t(__s.data(), __s.size())
    {
    }
    explicit runtime_error(const char *__s) : __t(__s, __builtin_strlen(__s))
    {
    }
    runtime_error(const runtime_error &) noexcept = default;
    runtime_error &operator=(const runtime_error &) noexcept = default;
    ~runtime_error() noexcept override;
    const char *what() const noexcept override;
};
#define _VXX_ERROR(__name, __base)                                             \
    class __name : public __base                                               \
    {                                                                          \
      public:                                                                  \
        explicit __name(const string &__s) : __base(__s)                       \
        {                                                                      \
        }                                                                      \
        explicit __name(const char *__s) : __base(__s)                         \
        {                                                                      \
        }                                                                      \
        __name(const __name &) noexcept = default;                             \
        __name &operator=(const __name &) noexcept = default;                  \
        ~__name() noexcept override;                                           \
    };
_VXX_ERROR(domain_error, logic_error)
_VXX_ERROR(invalid_argument, logic_error)
_VXX_ERROR(length_error, logic_error)
_VXX_ERROR(out_of_range, logic_error)
_VXX_ERROR(range_error, runtime_error)
_VXX_ERROR(overflow_error, runtime_error)
_VXX_ERROR(underflow_error, runtime_error)
#undef _VXX_ERROR

} // namespace __v1
} // namespace std
