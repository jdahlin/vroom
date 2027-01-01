// <any>: what it throws.
#include <any>

namespace std
{
inline namespace __v1
{

bad_any_cast::~bad_any_cast() noexcept = default;
const char *bad_any_cast::what() const noexcept
{
    return "bad any cast";
}
void __throw_bad_any_cast()
{
#if __cpp_exceptions
    throw bad_any_cast();
#else
    __builtin_abort();
#endif
}

} // namespace __v1
} // namespace std
