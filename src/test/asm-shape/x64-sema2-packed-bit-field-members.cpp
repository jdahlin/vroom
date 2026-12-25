/* sema2: [ext:gnu_attributes] packed and aligned of a bit-field itself: at
 * the next bit or byte asked for, its bits read and written in the bytes
 * that hold them, nine here, and no others.
 *
 * Why: sema2 read a bit-field in the unit of its type, whose bits would be
 * past the ninth byte's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: _Z3getRK7Members: movq	12\(%rdi\)
 * MATCH: _Z3getRK7Members: movzbl	20\(%rdi\)
 * MATCH: _Z3setR7Membersy: movb	%[a-z]+, 20\(%rdi\)
 * MATCH: _Z3setR7Membersy: movq	%[a-z]+, 12\(%rdi\)
 */
struct Members {
    char a;
    int b [[gnu::packed]] : 31;
    unsigned c [[gnu::packed]] : 30;
    char d;
    unsigned e [[gnu::aligned(4)]] : 3;
    unsigned long long f [[gnu::packed]] : 64;
};
static_assert(sizeof(Members) == 24 && alignof(Members) == 4);
void set(Members &m, unsigned long long v) { m.f = v; }
unsigned long long get(const Members &m) { return m.f; }
