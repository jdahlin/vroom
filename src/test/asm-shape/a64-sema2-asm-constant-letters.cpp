/* An inline asm's integer constant for arm64's letters I, K, L, M and N is the
 * type's value; for i, n and J the type's bits sign-extended, as clang prints it.
 *
 * Why: "I"((unsigned char)200) printed as -56 is a subtraction of 56, and the
 * assembler says nothing.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: machine_letters: add w0, w0, 200\n
 * MATCH: machine_letters: add w0, w0, 255\n
 * MATCH: machine_letters: add w0, w0, 201\n
 * MATCH: machine_letters: sub w0, w0, #7\n
 * MATCH: machine_letters: and w0, w0, 4294967040\n
 * MATCH: machine_letters: and x0, x0, 4294967280\n
 * MATCH: machine_letters: mov w0, 4294963200\n
 * MATCH: machine_letters: mov x0, 4294959104\n
 * MATCH: machine_letters: add w0, w0, 61440\n
 * MATCH: any_letters: add w0, w0, -56\n
 * MATCH: any_letters: add w0, w0, -2017\n
 * MATCH: any_letters: add w0, w0, 1\n
 */
extern "C" int machine_letters(int x)
{
    __asm__ volatile("add %w0, %w0, %1" : "+r"(x) : "I"((unsigned char)200));
    __asm__ volatile("add %w0, %w0, %1" : "+r"(x) : "I"((signed char)-1));
    __asm__ volatile("add %w0, %w0, %1" : "+r"(x) : "rI"((unsigned char)201));
    __asm__ volatile("sub %w0, %w0, #%n1" : "+r"(x) : "J"(-7));
    __asm__ volatile("and %w0, %w0, %1" : "+r"(x) : "K"(0xffffff00u));
    __asm__ volatile("and %0, %0, %1" : "+r"(x) : "L"(0xfffffff0u));
    __asm__ volatile("mov %w0, %1" : "=r"(x) : "M"(0xfffff000u));
    __asm__ volatile("mov %0, %1" : "=r"(x) : "N"(0xffffe000u));
    __asm__("add %w0, %w0, %1" : "+r"(x) : "Ii"((unsigned short)61440));
    return x;
}
extern "C" int any_letters(int x)
{
    __asm__ volatile("add %w0, %w0, %1" : "+r"(x) : "i"((unsigned char)200));
    __asm__ volatile("add %w0, %w0, %1" : "+r"(x) : "n"(31u - (1u << 11)));
    __asm__ volatile("add %w0, %w0, %1" : "+r"(x) : "i"(true));
    return x;
}
