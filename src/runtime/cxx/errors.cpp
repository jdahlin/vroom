// What the library throws, and <stdexcept>'s classes.
#include <__v/base.h>
#include <new>
#include <stdexcept>
#include <functional>
#include <optional>
#include <variant>

namespace std
{
inline namespace __v1
{

// the text has its count of owners in front
static unsigned &owners(char *text)
{
    return reinterpret_cast<unsigned *>(text)[-1];
}
static constexpr size_t before = 8;

__shared_text::__shared_text(const char *text, size_t length)
    : __p(static_cast<char *>(::operator new(before + length + 1)) + before)
{
    owners(__p) = 1;
    __builtin_memcpy(__p, text, length);
    __p[length] = 0;
}
__shared_text::__shared_text(const __shared_text &other) noexcept
    : __p(other.__p)
{
    __atomic_fetch_add(&owners(__p), 1, __ATOMIC_RELAXED);
}
__shared_text &__shared_text::operator=(const __shared_text &other) noexcept
{
    __shared_text copy(other);
    char *const old = __p;
    __p = copy.__p;
    copy.__p = old;
    return *this;
}
__shared_text::~__shared_text()
{
    if (__atomic_fetch_sub(&owners(__p), 1, __ATOMIC_ACQ_REL) == 1)
        ::operator delete(__p - before);
}

logic_error::~logic_error() noexcept = default;
const char *logic_error::what() const noexcept
{
    return __t.__text();
}
runtime_error::~runtime_error() noexcept = default;
const char *runtime_error::what() const noexcept
{
    return __t.__text();
}
domain_error::~domain_error() noexcept = default;
invalid_argument::~invalid_argument() noexcept = default;
length_error::~length_error() noexcept = default;
out_of_range::~out_of_range() noexcept = default;
range_error::~range_error() noexcept = default;
overflow_error::~overflow_error() noexcept = default;
underflow_error::~underflow_error() noexcept = default;

bad_optional_access::~bad_optional_access() noexcept = default;
const char *bad_optional_access::what() const noexcept
{
    return "bad optional access";
}
bad_variant_access::~bad_variant_access() noexcept = default;
const char *bad_variant_access::what() const noexcept
{
    return "bad variant access";
}
bad_function_call::~bad_function_call() noexcept = default;
const char *bad_function_call::what() const noexcept
{
    return "bad_function_call";
}
void __throw_bad_function_call()
{
    throw bad_function_call();
}
void __throw_bad_optional_access()
{
    throw bad_optional_access();
}
void __throw_bad_variant_access()
{
    throw bad_variant_access();
}

void __throw_length_error(const char *where)
{
    throw length_error(where);
}
void __throw_out_of_range(const char *where)
{
    throw out_of_range(where);
}
void __throw_runtime_error(const char *what)
{
    throw runtime_error(what);
}
void __throw_overflow_error(const char *what)
{
    throw overflow_error(what);
}
void __throw_invalid_argument(const char *where)
{
    throw invalid_argument(where);
}
void __throw_bad_alloc()
{
    throw bad_alloc();
}
void __throw_bad_array_new_length()
{
    throw bad_array_new_length();
}

} // namespace __v1
} // namespace std
