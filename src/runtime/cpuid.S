/*
 * void __vccrt_cpuid(unsigned leaf, unsigned subleaf, unsigned out[4]):
 * the registers CPUID returns for a leaf, in the order eax, ebx, ecx, edx
 * (Windows x64's convention: leaf in %ecx, subleaf in %edx, out in %r8);
 * and unsigned long long __vccrt_xgetbv0(void): XCR0, which says which
 * register states the operating system saves (needed before AVX is used).
 */
	.text
	.globl	__vccrt_cpuid
__vccrt_cpuid:
	pushq	%rbx
	movl	%ecx, %eax
	movl	%edx, %ecx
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
