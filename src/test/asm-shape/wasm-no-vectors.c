/* Without simd128 a loop on WebAssembly stays scalar, as clang's: an operation
 * on a vector would be one on each lane, and take more loops besides.  At most
 * five is the loop unrolled to four, and its rest.
 *
 * TARGET: wasm32-unknown-emscripten
 * LEVEL: -O2
 * COUNT: sum: i32.load: 1..5
 * COUNT: sum: loop: 1..4
 * COUNT: scale: i32.store: 1..5
 * COUNT: scale: loop: 1..4
 * COUNT: bytes: loop: 1..4
 */
int sum(const int *a, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += a[i];
    return s;
}
void scale(int *a, int n)
{
    for (int i = 0; i < n; i++)
        a[i] *= 3;
}
void bytes(unsigned char *a, int n)
{
    for (int i = 0; i < n; i++)
        a[i] ^= 85;
}
