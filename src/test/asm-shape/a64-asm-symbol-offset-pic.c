/* asm-symbol-offset-pic.c on arm64: a symbol and an offset under -fPIC is an operand of constraint "S".
 *
 * Why: from -O1 the sum was an instruction of its own, and the statement was refused.
 *
 * TARGET: aarch64-linux-gnu
 * FLAGS: -fPIC
 * LEVEL: -O0 -O1 -O2 -O3
 * MATCH: symbol: adrp\tx9, table\+8
 */
int table[4];
void symbol(void)
{
    __asm__("adrp\tx9, %0" : : "S"(&table[2]) : "x9");
}
