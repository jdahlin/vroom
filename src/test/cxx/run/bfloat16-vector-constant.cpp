//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
// __bf16 vector lanes fold as floating-point, not as integers of no width.
typedef __bf16 v4 __attribute__((vector_size(8)));
constexpr v4 one = __builtin_bit_cast(v4, 0x3f803f803f803f80ULL);
constexpr v4 two = one + one;
static_assert(__builtin_bit_cast(unsigned long long, two) ==
              0x4000400040004000ULL);

int main()
{
    return 0;
}
