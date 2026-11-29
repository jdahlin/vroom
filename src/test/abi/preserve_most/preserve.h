/* clang's preserve_most and preserve_all: the callee keeps registers a caller of the C
   convention loses.  trampoline (caller.c, assembly) puts values into them, calls and stores
   what it finds after. */
#ifndef PRESERVE_H
#define PRESERVE_H
#define MOST __attribute__((preserve_most))
#define ALL __attribute__((preserve_all))

#ifdef __x86_64__
/* rax rcx rdx rsi rdi r8 r9 r10; xmm0-xmm15 */
enum { GENERAL = 8, VECTOR = 16 };
#else
/* x0-x15; q0-q31 */
enum { GENERAL = 16, VECTOR = 32 };
#endif

struct registers {
	unsigned long general[GENERAL];
	unsigned long vector[VECTOR][2];
};

struct two { long a, b; };
struct big { long a[4]; };

/* callee.c */
MOST void most_void(void);
MOST int most_int(void);
MOST struct two most_two(void);
MOST double most_double(void);
MOST __int128 most_wide(void);
MOST struct big most_big(void);
MOST long most_args(long a, long b, long c, long d, long e, long f, long g, long h);
MOST long most_variadic(int n, ...);
MOST long most_tail(long x);
ALL void all_void(void);
ALL int all_int(void);
ALL double all_double(void);
ALL struct two all_two(void);
ALL long all_args(long a, double b, long c, double d);

/* caller.c: writes junk to every register a C function may */
void clobber(void);
#endif
