/* A vector of up to 32 bool is an argument in a general register, as clang's.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * WITH: "?pass@@YAXPEAT?$__vector@_N$0CA@@__clang@@@Z": ldr
 * TEXT: "?pass@@YAXPEAT?$__vector@_N$0CA@@__clang@@@Z": ldr\tw0, \[x0\]
 */
typedef bool Mask __attribute__((ext_vector_type(32)));
void take(Mask);
void pass(Mask *p)
{
    take(*p);
}
