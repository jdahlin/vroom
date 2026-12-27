/* Mach-O: what lies between two symbols is an atom, which the linker may move,
   drop or replace, so a reference from one to another is a relocation. */
__attribute__((weak, noinline)) int replaceable(void)
{
    return 1;
}

__attribute__((noinline)) int calls_weak(void)
{
    return replaceable() + 1;
}

__attribute__((used)) static int kept(void)
{
    return 3;
}

int plain;

__asm__("\t.globl\t_fixed\n\t.set\t_fixed, 0x1234\n");

/* a jump table's entries stay inside the function */
int choose(int n, int a)
{
    switch (n) {
    case 0:
        return a * 3;
    case 1:
        return a ^ 77;
    case 2:
        return a / 5;
    case 3:
        return a << 3;
    case 4:
        return a - 9;
    case 5:
        return a % 11;
    case 6:
        return ~a;
    }
    return 0;
}
