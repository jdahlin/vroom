/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
/* A function with an asm goto is inlined: Linux's static branches (arch_static_branch) give theirs the address of a
   key that is constant only where they are inlined, and a table of the jumps to patch. */
extern int printf(const char *, ...);
struct key { int enabled; };
struct key keys[4];

static inline __attribute__((always_inline)) _Bool branch(struct key *const key, const _Bool likely)
{
	char *k = &((char *)key)[likely];
#ifdef __OPTIMIZE__
	__asm__ goto("nop\n"
		     "\t.pushsection .data.jumps, \"aw\"\n"
		     "\t.balign 8\n"
		     "\t.quad %c0\n"
		     "\t.popsection" ::"i"(k)::taken);
#else
	__asm__ goto("nop" ::"r"(k)::taken);
#endif
	return 0;
taken:
	return 1;
}
static inline _Bool middle(int i)
{
	return branch(&keys[i], 0);
}
/* a jump that is taken, out of a copy in a loop */
static inline int sign(int x)
{
#ifdef __aarch64__
	__asm__ goto("tbnz %w0, #31, %l[negative]" ::"r"(x)::negative);
#else
	__asm__ goto("testl %0, %0\n\tjs %l[negative]" ::"r"(x):"cc":negative);
#endif
	return x != 0;
negative:
	return -1;
}

int main(void)
{
	int sum = 0;
	for (int i = -3; i < 6; i++)
		sum = sum * 3 + sign(i);
	printf("%d %d %d\n", branch(&keys[3], 1), middle(2), sum);
	return 0;
}
