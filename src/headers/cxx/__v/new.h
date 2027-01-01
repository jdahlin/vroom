// <new> [new.syn].
#pragma once
#include <__v/exception.h>

namespace std
{

// (libc++abi has these)
class bad_alloc : public exception
{
  public:
    bad_alloc() noexcept;
    bad_alloc(const bad_alloc &) noexcept = default;
    bad_alloc &operator=(const bad_alloc &) noexcept = default;
    ~bad_alloc() noexcept override;
    const char *what() const noexcept override;
};
class bad_array_new_length : public bad_alloc
{
  public:
    bad_array_new_length() noexcept;
    bad_array_new_length(const bad_array_new_length &) noexcept = default;
    bad_array_new_length &
    operator=(const bad_array_new_length &) noexcept = default;
    ~bad_array_new_length() noexcept override;
    const char *what() const noexcept override;
};

enum class align_val_t : size_t {};
struct nothrow_t {
    explicit nothrow_t() = default;
};
inline constexpr nothrow_t nothrow{};
#if __cplusplus >= 202002L
struct destroying_delete_t {
    explicit destroying_delete_t() = default;
};
inline constexpr destroying_delete_t destroying_delete{};
#endif

using new_handler = void (*)();
new_handler get_new_handler() noexcept;
new_handler set_new_handler(new_handler) noexcept;

inline namespace __v1
{
// [ptr.launder]
template <class _Tp> [[nodiscard]] constexpr _Tp *launder(_Tp *__p) noexcept
{
    return __builtin_launder(__p);
}
// [hardware.interference]
inline constexpr size_t hardware_destructive_interference_size = 64;
inline constexpr size_t hardware_constructive_interference_size = 64;
} // namespace __v1

} // namespace std

[[nodiscard]] void *operator new(std::size_t);
[[nodiscard]] void *operator new(std::size_t, std::align_val_t);
[[nodiscard]] void *operator new(std::size_t, const std::nothrow_t &) noexcept;
[[nodiscard]] void *operator new(std::size_t, std::align_val_t,
                                 const std::nothrow_t &) noexcept;
void operator delete(void *) noexcept;
void operator delete(void *, std::size_t) noexcept;
void operator delete(void *, std::align_val_t) noexcept;
void operator delete(void *, std::size_t, std::align_val_t) noexcept;
void operator delete(void *, const std::nothrow_t &) noexcept;
void operator delete(void *, std::align_val_t, const std::nothrow_t &) noexcept;
[[nodiscard]] void *operator new[](std::size_t);
[[nodiscard]] void *operator new[](std::size_t, std::align_val_t);
[[nodiscard]] void *operator new[](std::size_t,
                                   const std::nothrow_t &) noexcept;
[[nodiscard]] void *operator new[](std::size_t, std::align_val_t,
                                   const std::nothrow_t &) noexcept;
void operator delete[](void *) noexcept;
void operator delete[](void *, std::size_t) noexcept;
void operator delete[](void *, std::align_val_t) noexcept;
void operator delete[](void *, std::size_t, std::align_val_t) noexcept;
void operator delete[](void *, const std::nothrow_t &) noexcept;
void operator delete[](void *, std::align_val_t,
                       const std::nothrow_t &) noexcept;
#if __cplusplus > 202302L
#define _VXX_CONSTEXPR26 constexpr
#else
#define _VXX_CONSTEXPR26
#endif
[[nodiscard]] inline _VXX_CONSTEXPR26 void *operator new(std::size_t,
                                                         void *__p) noexcept
{
    return __p;
}
[[nodiscard]] inline _VXX_CONSTEXPR26 void *operator new[](std::size_t,
                                                           void *__p) noexcept
{
    return __p;
}
inline void operator delete(void *, void *) noexcept
{
}
inline void operator delete[](void *, void *) noexcept
{
}
#undef _VXX_CONSTEXPR26
