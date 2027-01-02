// What <vector> does for all types alike.
#include <vector>

namespace std
{
inline namespace __v1
{

void *__moved_bytes(void *p, size_t used, size_t room, size_t to)
{
    void *const made = __builtin_operator_new(to);
    if (p) {
        __builtin_memcpy(made, p, used);
        __builtin_operator_delete(p, room);
    }
    return made;
}

} // namespace __v1
} // namespace std
