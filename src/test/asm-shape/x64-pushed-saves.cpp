/* Callee-saved registers are pushed, not stored into the frame: a push is one or two bytes where a store to
 * rsp + n is five, and so for each return.  In V8's elements.cc that was 5% of the code (1,243,766 bytes to
 * 1,185,826), which a large program pays for in the instruction cache.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 *
 * change: the pushes alone align the stack; a slot is below them; eight bytes are a push of any register,
 * and a pop into rcx unless that holds an argument of the tail call
 * MATCH: _Z5threeiii: pushq(.|\n)*pushq(.|\n)*pushq(.|\n)*callq(.|\n)*popq(.|\n)*popq(.|\n)*popq(.|\n)*retq
 * COUNT: _Z5threeiii: %rsp: 0
 * MATCH: _Z4slotv: subq\t\$24, %rsp
 * COUNT: _Z4slotv: pushq: 0
 * MATCH: _Z5aloneii: pushq\t%rax(.|\n)*popq\t%rcx
 * MATCH: _Z4tailiiii: pushq\t%rax(.|\n)*addq\t\$8, %rsp(.|\n)*jmp
 *
 * the rows of the unwind table follow each one
 * MATCH: _Z5threeiii: pushq\t%rbx\n\t\.cfi_def_cfa_offset 16\n\t\.cfi_offset %rbx, -16\n\tpushq\t%rbp\n\t\.cfi_def_cfa_offset 24\n\t\.cfi_offset %rbp, -24
 * MATCH: _Z5threeiii: popq\t%rbx\n\t\.cfi_def_cfa_offset 8\n\tretq
 *
 * nothing is behind the last tail call (movl $2 was taken for a jump to label 2)
 * COUNT: _Z4lastv: retq: 0
 */
int f(int);
void use(int *);
int three(int x, int y, int z)
{
    f(y);
    f(z);
    return f(x) + x + y + z;
}
int slot()
{
    int s[4];
    use(s);
    return s[0];
}
int alone(int x, int y)
{
    return f(x + y) + 1;
}
int tail(int, int, int, int);
void last()
{
    f(1);
    f(2);
}
int tail(int a, int b, int c, int d)
{
    extern int next(int, int, int, int);
    const int first = f(1);
    return next(first, 2, 3, 4);
}
