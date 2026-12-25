/* A function that saves a register has a frame, also when nothing else asks for one.  Whether the
 * body does without was settled before the save slots were given out, and a function with an
 * exception table whose calls were all inlined (it keeps %rbp) saved below its caller's %rbp and
 * returned with the stack pointer lowered (arch/x64/codegen/lower.cpp,
 * x64_allocated_registers_save).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: handler: pushq\t%rbp
 * TEXT: handler: movq\t%rsp, %rbp
 * TEXT: handler: movq\t%rbx, -\d+\(%rbp\)
 * TEXT: handler: popq\t%rbp
 */
typedef unsigned long long Word;
static Word square(Word x)
{
    if (x == 0)
        throw 1;
    return x * x;
}
extern "C" Word handler(Word a, Word b, Word c, Word d, Word e, Word f)
{
    Word g = a * b, h = c * d, i = e * f, j = a ^ c, k = b ^ d;
    try {
        g += square(5);
    } catch (...) {
        g = 1;
    }
    return (g ^ h) + (h ^ i) * (i ^ j) + (j ^ k) * (g + k) + a + b + c + d + e + f;
}
