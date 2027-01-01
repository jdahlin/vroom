// The owners of a shared_ptr's object.
#include <memory>

namespace std
{
inline namespace __v1
{

bad_weak_ptr::~bad_weak_ptr() noexcept = default;
const char *bad_weak_ptr::what() const noexcept
{
    return "bad_weak_ptr";
}
void __throw_bad_weak_ptr()
{
    throw bad_weak_ptr();
}

void __owners::__unhold() noexcept
{
    if (__atomic_fetch_sub(&__held, 1, __ATOMIC_ACQ_REL) == 1)
        __act(this, __end_record, nullptr);
}
void __owners::__unshare() noexcept
{
    if (__atomic_fetch_sub(&__shared, 1, __ATOMIC_ACQ_REL) != 1)
        return;
    __act(this, __end_object, nullptr);
    __unhold();
}
bool __owners::__lock() noexcept
{
    int count = __atomic_load_n(&__shared, __ATOMIC_RELAXED);
    while (count)
        if (__atomic_compare_exchange_n(&__shared, &count, count + 1, true,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
            return true;
    return false;
}

} // namespace __v1
} // namespace std
