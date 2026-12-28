/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
/* preserve_most and preserve_all definitions (preserve.h) built by one compiler and called by the
   other: the registers they keep, their results and their arguments */
/* vcc-skip-win64: vcc refuses preserve_most and preserve_all for x86_64-w64-mingw32 (clang has
   them with the Win64 callee-saved set), and the trampoline is System V assembly */
#include <stdio.h>
#include "preserve.h"

#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); bad++; } } while (0)

static int bad;

/* loads `in` into the registers, calls function, stores them into `out` */
void trampoline(void (*function)(void), const struct registers *in, struct registers *out);
/* the assembly's label: Mach-O symbols carry a leading underscore */
#ifdef __APPLE__
#define TRAMPOLINE "_trampoline"
#else
#define TRAMPOLINE "trampoline"
#endif

#ifdef __x86_64__
__asm__(
	".text\n"
	TRAMPOLINE ":\n"
	"	pushq %rbx\n	pushq %r14\n	pushq %r15\n"
	"	movq %rdi, %rbx\n	movq %rsi, %r14\n	movq %rdx, %r15\n"
#define X(n) "	movups 64+16*" #n "(%r14), %xmm" #n "\n"
	X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15)
#undef X
	"	movq 0(%r14), %rax\n	movq 8(%r14), %rcx\n	movq 16(%r14), %rdx\n"
	"	movq 24(%r14), %rsi\n	movq 32(%r14), %rdi\n	movq 40(%r14), %r8\n"
	"	movq 48(%r14), %r9\n	movq 56(%r14), %r10\n"
	"	callq *%rbx\n"
	"	movq %rax, 0(%r15)\n	movq %rcx, 8(%r15)\n	movq %rdx, 16(%r15)\n"
	"	movq %rsi, 24(%r15)\n	movq %rdi, 32(%r15)\n	movq %r8, 40(%r15)\n"
	"	movq %r9, 48(%r15)\n	movq %r10, 56(%r15)\n"
#define X(n) "	movups %xmm" #n ", 64+16*" #n "(%r15)\n"
	X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15)
#undef X
	"	popq %r15\n	popq %r14\n	popq %rbx\n"
	"	retq\n");

void clobber(void)
{
	__asm__ volatile(
		"movq $-1, %%rax\n movq $-1, %%rcx\n movq $-1, %%rdx\n movq $-1, %%rsi\n"
		"movq $-1, %%rdi\n movq $-1, %%r8\n movq $-1, %%r9\n movq $-1, %%r10\n"
		"movq $-1, %%r11\n"
		"pcmpeqd %%xmm0, %%xmm0\n pcmpeqd %%xmm1, %%xmm1\n pcmpeqd %%xmm2, %%xmm2\n"
		"pcmpeqd %%xmm3, %%xmm3\n pcmpeqd %%xmm4, %%xmm4\n pcmpeqd %%xmm5, %%xmm5\n"
		"pcmpeqd %%xmm6, %%xmm6\n pcmpeqd %%xmm7, %%xmm7\n pcmpeqd %%xmm8, %%xmm8\n"
		"pcmpeqd %%xmm9, %%xmm9\n pcmpeqd %%xmm10, %%xmm10\n pcmpeqd %%xmm11, %%xmm11\n"
		"pcmpeqd %%xmm12, %%xmm12\n pcmpeqd %%xmm13, %%xmm13\n pcmpeqd %%xmm14, %%xmm14\n"
		"pcmpeqd %%xmm15, %%xmm15\n"
		::: "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11",
		"xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8",
		"xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15");
}

/* the registers by index in struct registers */
enum { RAX, RCX, RDX, RSI, RDI, R8, R9, R10 };
/* preserve_most keeps these (r11 never), preserve_all the vector registers too */
enum { KEPT_FIRST = 0, KEPT_LAST = 7, KEPT_VECTOR_FIRST = 0 };
#define RESULT_ONE (1u << RAX)
#define RESULT_TWO (1u << RAX | 1u << RDX)
#else
__asm__(
	".text\n"
	".p2align 2\n"
	TRAMPOLINE ":\n"
	"	stp x29, x30, [sp, #-112]!\n"
	"	stp x19, x20, [sp, #16]\n	stp x21, x22, [sp, #32]\n"
	"	stp d8, d9, [sp, #48]\n	stp d10, d11, [sp, #64]\n"
	"	stp d12, d13, [sp, #80]\n	stp d14, d15, [sp, #96]\n"
	"	mov x19, x0\n	mov x20, x1\n	mov x21, x2\n"
#define V(n) "	ldr q" #n ", [x20, #128+16*" #n "]\n"
#define EACH(M) M(0) M(1) M(2) M(3) M(4) M(5) M(6) M(7) M(8) M(9) M(10) M(11) M(12) M(13) M(14) M(15) \
	M(16) M(17) M(18) M(19) M(20) M(21) M(22) M(23) M(24) M(25) M(26) M(27) M(28) M(29) M(30) M(31)
	EACH(V)
#undef V
	"	ldr x8, [x20, #64]\n"
	"	ldp x0, x1, [x20]\n	ldp x2, x3, [x20, #16]\n	ldp x4, x5, [x20, #32]\n"
	"	ldp x6, x7, [x20, #48]\n	ldp x9, x10, [x20, #72]\n	ldp x11, x12, [x20, #88]\n"
	"	ldp x13, x14, [x20, #104]\n	ldr x15, [x20, #120]\n"
	"	blr x19\n"
	"	stp x0, x1, [x21]\n	stp x2, x3, [x21, #16]\n	stp x4, x5, [x21, #32]\n"
	"	stp x6, x7, [x21, #48]\n	str x8, [x21, #64]\n"
	"	stp x9, x10, [x21, #72]\n	stp x11, x12, [x21, #88]\n"
	"	stp x13, x14, [x21, #104]\n	str x15, [x21, #120]\n"
#define V(n) "	str q" #n ", [x21, #128+16*" #n "]\n"
	EACH(V)
#undef V
	"	ldp d8, d9, [sp, #48]\n	ldp d10, d11, [sp, #64]\n"
	"	ldp d12, d13, [sp, #80]\n	ldp d14, d15, [sp, #96]\n"
	"	ldp x19, x20, [sp, #16]\n	ldp x21, x22, [sp, #32]\n"
	"	ldp x29, x30, [sp], #112\n"
	"	ret\n");

void clobber(void)
{
	__asm__ volatile(
		"mov x0, #-1\n mov x1, #-1\n mov x2, #-1\n mov x3, #-1\n mov x4, #-1\n"
		"mov x5, #-1\n mov x6, #-1\n mov x7, #-1\n mov x9, #-1\n mov x10, #-1\n"
		"mov x11, #-1\n mov x12, #-1\n mov x13, #-1\n mov x14, #-1\n mov x15, #-1\n"
#define V(n) "movi v" #n ".16b, #0xff\n"
		V(0) V(1) V(2) V(3) V(4) V(5) V(6) V(7) V(16) V(17) V(18) V(19) V(20) V(21)
		V(22) V(23) V(24) V(25) V(26) V(27) V(28) V(29) V(30) V(31)
#undef V
		::: "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x9", "x10", "x11", "x12",
		"x13", "x14", "x15", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v16",
		"v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27",
		"v28", "v29", "v30", "v31");
}

/* preserve_most keeps x9-x15, preserve_all q8-q31 too; the results are in x0, x1 */
enum { KEPT_FIRST = 9, KEPT_LAST = 15, KEPT_VECTOR_FIRST = 8 };
#define RESULT_ONE 0u
#define RESULT_TWO 0u
#endif

static struct registers in, out;

static void fill(void)
{
	for (int i = 0; i < GENERAL; i++)
		in.general[i] = 0x1010101010101010ul * (i % 15 + 1) + i;
	for (int i = 0; i < VECTOR; i++) {
		in.vector[i][0] = 0x0102030405060708ul + i;
		in.vector[i][1] = 0x1112131415161718ul + i;
	}
}

/* every register the convention keeps, but those the result is in, came back */
static void check(int line, unsigned result, unsigned vector_result, int vectors)
{
	for (int i = KEPT_FIRST; i <= KEPT_LAST; i++)
		if (!(result >> i & 1) && in.general[i] != out.general[i]) {
			printf("line %d: general register %d lost\n", line, i);
			bad++;
		}
	for (int i = KEPT_VECTOR_FIRST; vectors && i < VECTOR; i++)
		if (!(vector_result >> i & 1) &&
		    (in.vector[i][0] != out.vector[i][0] || in.vector[i][1] != out.vector[i][1])) {
			printf("line %d: vector register %d lost\n", line, i);
			bad++;
		}
}

#define KEPT(function, result, vector_result, vectors) \
	do { fill(); trampoline((void (*)(void))function, &in, &out); \
	     check(__LINE__, result, vector_result, vectors); } while (0)

int main(void)
{
	KEPT(most_void, 0u, 0u, 0);
	KEPT(most_int, RESULT_ONE, 0u, 0);
	CHECK((int)out.general[0] == 41);
	KEPT(most_two, RESULT_TWO, 0u, 0);
	CHECK(out.general[0] == 11);
	KEPT(most_double, 0u, 0u, 0);
	KEPT(most_wide, RESULT_TWO, 0u, 0);
	CHECK(out.general[0] == 6);
	KEPT(most_tail, RESULT_ONE, 0u, 0);
	KEPT(all_void, 0u, 0u, 1);
	KEPT(all_int, RESULT_ONE, 0u, 1);
	CHECK((int)out.general[0] == 42);
	KEPT(all_double, 0u, 1u, 1);
	KEPT(all_two, RESULT_TWO, 0u, 1);

	/* the results and arguments as through the C convention */
	most_void();
	all_void();
	CHECK(most_int() == 41 && all_int() == 42);
	CHECK(most_two().a == 11 && most_two().b == 12);
	CHECK(all_two().a == 13 && all_two().b == 14);
	CHECK(most_double() == 2.5 && all_double() == 3.5);
	CHECK(most_wide() == ((__int128)5 << 64) + 6);
	struct big b = most_big();
	CHECK(b.a[0] == 1 && b.a[3] == 4);
	CHECK(most_args(1, 2, 3, 4, 5, 6, 7, 8) == 204);
	CHECK(most_variadic(4, 1L, 2L, 3L, 4L) == 1234);
	CHECK(all_args(1, 2.5, 3, 4.5) == 1 + 5 + 9 + 18);
	long (MOST *indirect)(long) = most_tail;
	CHECK(indirect(10) == 11 + 30 + 15 + 3 + 40 + 11 + 59);
	if (!bad)
		printf("ok\n");
	return bad != 0;
}
