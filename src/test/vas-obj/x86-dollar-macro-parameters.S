/* '$' is no identifier character in an assembler source: a macro's parameter after it is replaced (libgcrypt's ChaCha20) */
#define SHUFFLE(register, order) \
	pshufd $order, register, register;
#define IMMEDIATE(value) $value
#define PASTED(a, b) $a##b
#define FOUR 4
#define NAMED $FOUR
	SHUFFLE(%xmm1, 0x39)
	SHUFFLE(%xmm2, FOUR)
	movl IMMEDIATE(3), %eax
	movl IMMEDIATE(symbol + 8), %ecx
	movl PASTED(1, 2), %edx
	movl NAMED, %ebx
	movl $FOUR, %esi
	movq $symbol, %rdi
