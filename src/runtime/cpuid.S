/*
 * void __vccrt_cpuid(unsigned leaf, unsigned subleaf, unsigned out[4]):
 * the registers CPUID returns for a leaf, in the order eax, ebx, ecx, edx
 * (leaf in %ecx, subleaf in %edx, out in %r8 on Windows x64; in %edi, %esi and
 * %rdx elsewhere);
 * and unsigned long long __vccrt_xgetbv0(void): XCR0, which says which
 * register states the operating system saves (needed before AVX is used).
 */
	.text
	.globl	__vccrt_cpuid
__vccrt_cpuid:
	pushq	%rbx
#ifdef _WIN32
	movl	%ecx, %eax
	movl	%edx, %ecx
#else
	movq	%rdx, %r8
	movl	%edi, %eax
	movl	%esi, %ecx
#endif
	cpuid
	movl	%eax, 0(%r8)
	movl	%ebx, 4(%r8)
	movl	%ecx, 8(%r8)
	movl	%edx, 12(%r8)
	popq	%rbx
	retq

	.globl	__vccrt_xgetbv0
__vccrt_xgetbv0:
	xorl	%ecx, %ecx
	xgetbv
	shlq	$32, %rdx
	orq	%rdx, %rax
	retq
#ifdef __ELF__
	.hidden	__vccrt_cpuid
	.hidden	__vccrt_xgetbv0
	.section .note.GNU-stack,"",@progbits
#endif
