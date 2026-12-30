/* cxx-run-flags: -std=c++20 -falign-functions=100 */
// [impl.clang]: -falign-functions rounds up to a power of two; an attribute
// may ask for more.
// (a function's address is an index on WebAssembly.)
extern "C" int printf(const char *, ...);
using Address = unsigned long long;
__attribute__((noinline)) int one(int a) { return a + 1; }
__attribute__((noinline)) int two(int a) { return a * 3; }
__attribute__((noinline, aligned(256))) int more(int a) { return a - 1; }
int main()
{
#ifdef __wasm__
    printf("0 0 0\n");
#else
    printf("%d %d %d\n", static_cast<int>(Address(&one) % 128),
           static_cast<int>(Address(&two) % 128),
           static_cast<int>(Address(&more) % 256));
#endif
}
