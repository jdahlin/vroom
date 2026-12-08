// x86-64: the trampoline of asm goto stores no vector register, so a vector
// output is refused (bench/vcc-vir-x86.py).
double vector_goto(double d)
{
    asm goto("" : "+x"(d) : : : out);
    return d;
out:
    return d + 1;
}
