// No include guard: one function per ADDED_TARGET it is included with, as
// a library compiled once per instruction set.
#ifndef ADDED_TARGET
#define ADDED_TARGET plain
#endif
namespace ADDED_TARGET
{
inline int width()
{
    return sizeof(int) * ADDED_WIDTH;
}
} // namespace ADDED_TARGET
#undef ADDED_TARGET
