//% skip when=arch:wasm32,wasm64 why=Emscripten's C library has no __memmove_chk
/* cxx-run-requires: os!=windows */ // (its C library has no __memmove_chk either)
// memcpy, memmove and memset of sizes that are known, and their checked forms, are moves (memory-calls); a
// case that copies its own number of bytes is the default's (default-cases).  Overlapping moves both ways.
#ifdef _WIN32 // (whose library has no checked functions, which -O0 calls)
extern "C" void *memmove(void *, const void *, __SIZE_TYPE__);
extern "C" void *__memmove_chk(void *to, const void *from, __SIZE_TYPE__ size, __SIZE_TYPE__)
{
    return memmove(to, from, size);
}
extern "C" void *memset(void *, int, __SIZE_TYPE__);
extern "C" void *__memset_chk(void *to, int byte, __SIZE_TYPE__ size, __SIZE_TYPE__)
{
    return memset(to, byte, size);
}
#endif
namespace
{

unsigned char bytes[64], expected[64];

[[gnu::noinline]] void begin()
{
    for (int i = 0; i < 64; i++)
        bytes[i] = expected[i] = static_cast<unsigned char>(i * 7 + 1);
}

[[gnu::noinline]] bool equal()
{
    for (int i = 0; i < 64; i++)
        if (bytes[i] != expected[i])
            return false;
    return true;
}

[[gnu::noinline]] void expect_move(int to, int from, int size)
{
    unsigned char held[64];
    for (int i = 0; i < size; i++)
        held[i] = expected[from + i];
    for (int i = 0; i < size; i++)
        expected[to + i] = held[i];
}

template <int size> [[gnu::noinline]] void *move(void *to, const void *from)
{
    return __builtin_memmove(to, from, size);
}
template <int size> [[gnu::noinline]] void *move_checked(void *to, const void *from)
{
    return __builtin___memmove_chk(to, from, size, __builtin_object_size(to, 0));
}
template <int size> [[gnu::noinline]] void *fill(void *to, int byte)
{
    return __builtin___memset_chk(to, byte, size, __builtin_object_size(to, 0));
}

template <int size> bool sizes()
{
    static constexpr int places[] = {16, 17, 13, 24};
    static constexpr int fills[] = {0, 0x1a5, -1};
    for (int to : places) {
        begin();
        expect_move(to, 16, size);
        if (move<size>(bytes + to, bytes + 16) != bytes + to || !equal())
            return false;
        begin();
        expect_move(to, 16, size);
        if (move_checked<size>(bytes + to, bytes + 16) != bytes + to || !equal())
            return false;
    }
    for (int byte : fills) {
        begin();
        for (int i = 0; i < size; i++)
            expected[9 + i] = static_cast<unsigned char>(byte);
        if (fill<size>(bytes + 9, byte) != bytes + 9 || !equal())
            return false;
    }
    if constexpr (size > 0)
        return sizes<size - 1>();
    return true;
}

[[gnu::noinline]] int by_size(void *to, const void *from, unsigned long size, int x)
{
    switch (size) {
    case 0:
        return 5;
    case 1:
        __builtin_memcpy(to, from, 1);
        return x;
    case 2:
        __builtin_memcpy(to, from, 2);
        return x;
    case 3: /* (not as the default) */
        __builtin_memcpy(to, from, 4);
        return x;
    case 4:
        __builtin_memcpy(to, from, 4);
        return x + 1;
    default:
        __builtin_memcpy(to, from, size);
        return x;
    }
}

} // namespace

int main()
{
    if (!sizes<40>())
        return 1;
    for (int size = 0; size < 8; size++) {
        begin();
        expect_move(0, 32, size == 3 ? 4 : size);
        const int result = by_size(bytes, bytes + 32, static_cast<unsigned long>(size), 11);
        if (result != (size == 0 ? 5 : size == 4 ? 12 : 11) || !equal())
            return 2 + size;
    }
    return 0;
}
