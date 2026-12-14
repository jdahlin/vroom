/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* `*p = *p op y` for add, sub, and, or and xor at 1, 2, 4 and 8 bytes: one read-modify-write
 * instruction on x86-64.  The source is a register (a byte one, %sil, needs a REX prefix) or an
 * immediate (small, negative, with the top bit of its width set, and an 8-byte one that does not
 * fit a sign-extended imm32).  Every call runs on a buffer with guard bytes around the element
 * and the whole buffer is printed, so a store of the wrong width, a wrong operand order for
 * sub, a missing carry into the next byte or a changed neighbour shows.  A narrower store
 * of a wider operation writes its low bytes; a volatile access is a load and a store. */
#include <stdio.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;

#define NOINLINE __attribute__((noinline))

#define RMW_OPS(T, tag, smallk, bigk)                                                               \
	static NOINLINE void tag##_add_r(T *p, T v) { *p = *p + v; }                                \
	static NOINLINE void tag##_sub_r(T *p, T v) { *p = *p - v; }                                \
	static NOINLINE void tag##_and_r(T *p, T v) { *p = *p & v; }                                \
	static NOINLINE void tag##_or_r(T *p, T v) { *p = *p | v; }                                 \
	static NOINLINE void tag##_xor_r(T *p, T v) { *p = *p ^ v; }                                \
	static NOINLINE void tag##_add_s(T *p) { *p += (T)(smallk); }                               \
	static NOINLINE void tag##_sub_s(T *p) { *p -= (T)(smallk); }                               \
	static NOINLINE void tag##_and_s(T *p) { *p &= (T)(smallk); }                               \
	static NOINLINE void tag##_or_s(T *p) { *p |= (T)(smallk); }                                \
	static NOINLINE void tag##_xor_s(T *p) { *p ^= (T)(smallk); }                               \
	static NOINLINE void tag##_add_b(T *p) { *p += (T)(bigk); }                                 \
	static NOINLINE void tag##_sub_b(T *p) { *p -= (T)(bigk); }                                 \
	static NOINLINE void tag##_and_b(T *p) { *p &= (T)(bigk); }                                 \
	static NOINLINE void tag##_or_b(T *p) { *p |= (T)(bigk); }                                  \
	static NOINLINE void tag##_xor_b(T *p) { *p ^= (T)(bigk); }                                 \
	static NOINLINE void tag##_inc(T *p) { ++*p; }                                              \
	static NOINLINE void tag##_dec(T *p) { --*p; }                                              \
	static NOINLINE void tag##_idx(T *p, long i, T v) { p[i] += v; p[i + 1] ^= v; p[i - 1] -= v; } \
	static NOINLINE void tag##_all(T *p, T v)                                                   \
	{                                                                                           \
		tag##_add_r(p, v);                                                                  \
		tag##_sub_r(p + 1, v);                                                              \
		tag##_and_r(p + 2, v | 0x0f);                                                       \
		tag##_or_r(p + 3, v);                                                               \
		tag##_xor_r(p + 4, v);                                                              \
		tag##_add_s(p + 5);                                                                 \
		tag##_sub_s(p + 6);                                                                 \
		tag##_and_s(p + 7);                                                                 \
		tag##_or_s(p + 8);                                                                  \
		tag##_xor_s(p + 9);                                                                 \
		tag##_add_b(p + 10);                                                                \
		tag##_sub_b(p + 11);                                                                \
		tag##_and_b(p + 12);                                                                \
		tag##_or_b(p + 13);                                                                 \
		tag##_xor_b(p + 14);                                                                \
		tag##_inc(p + 15);                                                                  \
		tag##_dec(p + 16);                                                                  \
		tag##_idx(p + 20, 2, v);                                                            \
	}

RMW_OPS(u8, b8, 0x7, 0x9c)
RMW_OPS(u16, b16, -3, 0x8123)
RMW_OPS(u32, b32, -3, 0x80000001u)
RMW_OPS(u64, b64, -3, 0x80000000ul) /* does not fit a sign-extended imm32 */
RMW_OPS(u64, b64w, 5, 0x123456789abcul)

/* a narrower store of a wider operation */
typedef u32 __attribute__((may_alias)) u32a;
typedef u16 __attribute__((may_alias)) u16a;
typedef u64 __attribute__((may_alias)) u64a;

static NOINLINE void narrow8(u8 *p, u32 v) { *p = (u8)(*(u32a *)p + v); }
static NOINLINE void narrow16(u16 *p, u32 v) { *p = (u16)(*(u32a *)p ^ v); }
static NOINLINE void narrow32(u32 *p, u64 v) { *p = (u32)(*(u64a *)p - v); }

static NOINLINE void volatile_bump(volatile u32 *p) { ++*p; }

/* a struct field and an array element: zlib's s->strstart++ and s->f[lc]++ */
struct S {
	u32 a;
	u64 b;
	u16 c;
	u16 f[4];
};

static NOINLINE void field_bump(struct S *s, int i)
{
	s->a++;
	s->b--;
	s->c += 3;
	s->f[i]++;
	s->f[i & 3] -= 7;
}

/* a wider store of a narrower load at a field's offset (the address cloned for the store): not
 * one instruction, the store writes all of the field (CodeRabbit on #1045) */
struct W {
	u32 pad;
	u32 value;
};

static NOINLINE void wider_store(struct W *s, u32 y) { s->value = *(unsigned char *)&s->value + y; }

static unsigned long sum(const void *p, unsigned n)
{
	const u8 *b = p;
	unsigned long h = 1469598103934665603ul;

	while (n--)
		h = (h ^ *b++) * 1099511628211ul;
	return h;
}

static void fill(u8 *buf, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		buf[i] = (u8)(i * 151 + 0x5b);
}

#define RUN(tag, T, v)                                                                  \
	do {                                                                            \
		_Alignas(8) u8 buf[8 * 32 + 16];                                        \
		fill(buf, sizeof buf);                                                  \
		tag##_all((T *)(buf + 8), (T)(v));                                      \
		printf(#tag " %lx\n", sum(buf, sizeof buf));                            \
	} while (0)

int main(void)
{
	RUN(b8, u8, 0x93);
	RUN(b8, u8, 0xff);
	RUN(b16, u16, 0x8765);
	RUN(b16, u16, 0xffff);
	RUN(b32, u32, 0x87654321u);
	RUN(b32, u32, 0xffffffffu);
	RUN(b64, u64, 0x8765432112345678ul);
	RUN(b64, u64, 0xfffffffffffffffful);
	RUN(b64w, u64, 0x8765432112345678ul);
	{
		u8 buf[16];
		fill(buf, sizeof buf);
		narrow8(buf + 4, 0x1234567fu);
		narrow16((u16 *)(buf + 8), 0xfedcba98u);
		narrow32((u32 *)(buf + 8), 0x123456789abcdef0ul);
		volatile_bump((volatile u32 *)(buf + 12));
		printf("narrow %lx\n", sum(buf, sizeof buf));
	}
	{
		struct S s = {0xffffffffu, 0, 0xfffe, {1, 2, 0xffff, 4}};

		field_bump(&s, 2);
		field_bump(&s, 5 - 4);
		printf("field %x %lx %x %x %x %x %x\n", s.a, s.b, s.c, s.f[0], s.f[1], s.f[2], s.f[3]);
	}
	{
		struct W w = {7, 0x12345678u};

		wider_store(&w, 1);
		printf("wider %x %x\n", w.pad, w.value);
	}
	return 0;
}
