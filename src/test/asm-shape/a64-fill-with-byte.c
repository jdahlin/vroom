/* A short fill with another byte than zero is stores of a register that holds the byte eight times.
 *
 * Why: the builder makes memset of 64 bytes at most in place, and the lowering had it with zero alone: an error.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O0 -O2
 * MATCH: fill: movk\tx16, #23130, lsl #48
 * MATCH: fill: strb\tw16
 * NO-MATCH: fill: memset
 */
void fill(char *p)
{
    __builtin_memset(p, 0x5a, 23);
}
