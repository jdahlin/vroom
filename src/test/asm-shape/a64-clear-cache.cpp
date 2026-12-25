/* [ext:gnu_builtins] __builtin___clear_cache: arm64's instruction cache is not coherent, so the call is made.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: _Z5flushPcS_: (.*\n)*?\t(b|bl)\t__clear_cache\n
 */
void flush(char *from, char *to)
{
    __builtin___clear_cache(from, to);
}
