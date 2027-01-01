// exception_ptr and its like, on the functions of the Itanium C++ ABI's run time that libc++abi adds for them.
#include <__v/exception.h>

extern "C" {
unsigned __cxa_uncaught_exceptions() noexcept;
void *__cxa_current_primary_exception() noexcept;
void __cxa_rethrow_primary_exception(void *);
void __cxa_increment_exception_refcount(void *) noexcept;
void __cxa_decrement_exception_refcount(void *) noexcept;
}

namespace std
{
inline namespace __v1
{

int uncaught_exceptions() noexcept
{
    return static_cast<int>(__cxa_uncaught_exceptions());
}
bool uncaught_exception() noexcept
{
    return __cxa_uncaught_exceptions() != 0;
}

void exception_ptr::__hold() const noexcept
{
    __cxa_increment_exception_refcount(__thrown);
}
void exception_ptr::__drop() const noexcept
{
    __cxa_decrement_exception_refcount(__thrown);
}
exception_ptr current_exception() noexcept
{
    exception_ptr result;
    result.__thrown = __cxa_current_primary_exception();
    return result;
}
void rethrow_exception(exception_ptr thrown)
{
    __cxa_rethrow_primary_exception(thrown.__thrown);
    terminate(); // (a null one: no exception is there to throw)
}

nested_exception::~nested_exception() = default;
void nested_exception::rethrow_nested() const
{
    if (!__ptr)
        terminate();
    rethrow_exception(__ptr);
}

} // namespace __v1
} // namespace std
