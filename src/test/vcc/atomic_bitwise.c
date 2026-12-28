/* The bitwise atomic operations of each size, which WebAssembly with atomics
 * has as instructions: what they return and leave. */

#define TEST(name, type)                                                       \
    static int name(type start, type with)                                     \
    {                                                                          \
        type object = start;                                                   \
        if (__atomic_fetch_and(&object, with, 5) != start ||                   \
            object != (type)(start & with))                                    \
            return 1;                                                          \
        object = start;                                                        \
        if (__atomic_or_fetch(&object, with, 5) != (type)(start | with) ||     \
            object != (type)(start | with))                                    \
            return 2;                                                          \
        object = start;                                                        \
        if (__sync_fetch_and_xor(&object, with) != start ||                    \
            __sync_xor_and_fetch(&object, with) != start || object != start)   \
            return 3;                                                          \
        return 0;                                                              \
    }
TEST(bytes, signed char)
TEST(halves, unsigned short)
TEST(words, int)
TEST(longs, long long)

int main(void)
{
    int failed = bytes(-7, 0x55) * 1000 + halves(0xfff1, 0x8123) * 100 +
                 words(-123456, 0x7ff00ff0) * 10 +
                 longs(-0x123456789abcLL, 0x7ff00ff00ff00ff0LL);
    return failed != 0;
}
