//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
// [ext:clang_vectors]: __builtin_convertvector of halves to integers, which goes through float.
typedef short S8 __attribute__((vector_size(16)));
typedef _Float16 H8 __attribute__((vector_size(16)));

[[gnu::noinline]] static S8 whole(H8 h)
{
    return __builtin_convertvector(h, S8);
}

int main()
{
    S8 s = whole(H8{1.5f, -2.5f, 300, 4, 5, 6, 7, -8.75f});
    const short integers[8] = {1, -2, 300, 4, 5, 6, 7, -8};
    for (int i = 0; i < 8; i++)
        if (s[i] != integers[i])
            return 1 + i;
    return 0;
}
