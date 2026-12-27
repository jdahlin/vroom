/*% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32 */
/* Switches whose dense jump table wraps past the top of the selector's type: case -1 with the
   bytes after it (a lexer's EOF and characters, as nlohmann/json's scan_string), negative and
   positive values around zero, and the same in 64 bits.  Each value from well below to well
   above the cases is checked against a second, chain-shaped switch of the same cases. */
#include <stdio.h>

__attribute__((noinline)) static int lexer(int c)
{
    switch (c) {
    case -1: return 100;
    case 0: return 1;
    case 1: return 2;
    case 2: return 3;
    case 3: return 4;
    case 5: return 6;
    case 6: return 7;
    case 7: return 8;
    case 9: return 10;
    case 10: return 11;
    default: return 0;
    }
}

__attribute__((noinline)) static int around(int c)
{
    switch (c) {
    case -4: return 40;
    case -3: return 30;
    case -2: return 20;
    case 0: return 5;
    case 1: return 1;
    case 2: return 2;
    case 4: return 4;
    default: return -1;
    }
}

__attribute__((noinline)) static long wide(long c)
{
    switch (c) {
    case -3: return 13;
    case -2: return 12;
    case -1: return 11;
    case 0: return 10;
    case 1: return 9;
    case 2: return 8;
    case 3: return 7;
    default: return 0;
    }
}

__attribute__((noinline)) static unsigned top(unsigned c)
{
    switch (c) {
    case 0xfffffffdu: return 1;
    case 0xfffffffeu: return 2;
    case 0xffffffffu: return 3;
    case 0: return 4;
    case 1: return 5;
    case 2: return 6;
    default: return 0;
    }
}

static int lexer_ref(int c)
{
    if (c == -1)
        return 100;
    if (c >= 0 && c <= 10 && c != 4 && c != 8)
        return c + 1;
    return 0;
}

static int around_ref(int c)
{
    if (c >= -4 && c <= -2)
        return -10 * c;
    if (c == 0)
        return 5;
    if (c == 1 || c == 2 || c == 4)
        return c;
    return -1;
}

int main(void)
{
    int bad = 0;
    for (int c = -300; c <= 300; c++) {
        if (lexer(c) != lexer_ref(c))
            printf("lexer %d: %d\n", c, lexer(c)), bad++;
        if (around(c) != around_ref(c))
            printf("around %d: %d\n", c, around(c)), bad++;
        long w = 0;
        if (c >= -3 && c <= 3)
            w = 10 - c;
        if (wide(c) != w)
            printf("wide %d: %ld\n", c, wide(c)), bad++;
    }
    long far[] = {-0x7fffffffffffffffL - 1, -0x100000000L, 0x100000000L, 0x7fffffffffffffffL};
    for (int i = 0; i < 4; i++)
        if (wide(far[i]) != 0)
            printf("wide far %d\n", i), bad++;
    unsigned tops[] = {0xfffffffcu, 0xfffffffdu, 0xfffffffeu, 0xffffffffu, 0, 1, 2, 3, 0x80000000u};
    unsigned want[] = {0, 1, 2, 3, 4, 5, 6, 0, 0};
    for (int i = 0; i < 9; i++)
        if (top(tops[i]) != want[i])
            printf("top %u: %u\n", tops[i], top(tops[i])), bad++;
    printf("%d\n", bad);
    return bad != 0;
}
