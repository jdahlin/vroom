//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* cxx-run-flags: -std=c++20 */
/* sema2: [ext:clang_float16] _Float16 and __bf16 as types: typedefs,
   pointers, mangled DF16_ and DF16b (their values are not lowered yet) */
typedef _Float16 half;
using brain = __bf16;
_Float16 *first(_Float16 *p) { return p; }
brain *second(brain *p) { return p; }
const half *both(const half *p, __bf16 *) { return p; }
int main()
{
    return (bool)first(0) + (bool)second(0) + (bool)both(0, 0);
}
