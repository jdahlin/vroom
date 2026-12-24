/* An inline asm's integer constant is printed sign-extended from its type's
 * size, an unsigned one too, as clang prints it.
 *
 * Why: liblzma's range decoder has an unsigned "n" displacement of -2017; as
 * 4294965279 it is no 32-bit displacement and the assembler refuses it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: asm_constants: addl \$-2017, %eax
 * MATCH: asm_constants: addb \$-56, %al
 * MATCH: asm_constants: addq \$-1294967296, %rax
 * MATCH: asm_constants: movl \$-294967296, %eax
 * MATCH: asm_constants: movabsq \$4294965279, %rax
 * MATCH: asm_constants: addl \$-1, %eax
 * MATCH: asm_constants: outb %al, \$-128
 * MATCH: asm_constants: roll \$-1, %eax
 * MATCH: asm_constants: movl -4\(%r
 */
extern "C" int asm_constants(int *p)
{
    int r;
    __asm__("addl %0, %%eax" : : "n"(31u - (1u << 11)) : "rax");
    __asm__("addb $%c0, %%al" : : "i"((unsigned char)200) : "rax");
    __asm__("addq %0, %%rax" : : "e"(3000000000u) : "rax");
    __asm__("movl %0, %%eax" : : "Z"(4000000000u) : "rax");
    __asm__("movabsq %0, %%rax" : : "n"(4294965279ul) : "rax");
    __asm__("addl %0, %%eax" : : "e"(true) : "rax");
    __asm__("outb %b0, %1" : : "a"(0), "Nd"((unsigned char)0x80));
    __asm__("roll %0, %%eax" : : "Jr"(true) : "rax");
    __asm__("movl %c1(%q2), %0" : "=r"(r) : "n"(4u - 8u), "r"(p));
    return r;
}
