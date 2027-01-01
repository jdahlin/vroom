// <cxxabi.h>: the functions of the C++ ABI's run-time library that a program may call, which every C++ library on an
// Itanium ABI target offers under this name.
#pragma once
#include <cstddef>
#include <typeinfo>

namespace __cxxabiv1
{
struct __cxa_eh_globals;
class __forced_unwind;

extern "C" {
char *__cxa_demangle(const char *__name, char *__buffer, std::size_t *__length,
                     int *__status);

void *__cxa_allocate_exception(std::size_t __size) noexcept;
void __cxa_free_exception(void *__thrown) noexcept;
__cxa_eh_globals *__cxa_get_globals() noexcept;
__cxa_eh_globals *__cxa_get_globals_fast() noexcept;
void *__cxa_get_exception_ptr(void *__unwound) noexcept;
void *__cxa_begin_catch(void *__unwound) noexcept;
void __cxa_end_catch();
std::type_info *__cxa_current_exception_type();
[[noreturn]] void __cxa_rethrow();
[[noreturn]] void __cxa_bad_cast();
[[noreturn]] void __cxa_bad_typeid();
[[noreturn]] void __cxa_throw_bad_array_new_length();
[[noreturn]] void __cxa_pure_virtual();
[[noreturn]] void __cxa_deleted_virtual();

int __cxa_guard_acquire(unsigned long long *__guard);
void __cxa_guard_release(unsigned long long *__guard);
void __cxa_guard_abort(unsigned long long *__guard);

int __cxa_atexit(void (*__call)(void *), void *__argument,
                 void *__object) noexcept;
}
} // namespace __cxxabiv1

namespace abi = __cxxabiv1;
