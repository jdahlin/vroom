# movd and vmovd of a 64-bit register move all of it, as movq
	.text
	movd %rax, %xmm1
	movd %xmm1, %rax
	movd %r9, %mm1
	movd %mm1, %rax
	movd %eax, %xmm1
	vmovd %rax, %xmm1
	vmovd %xmm9, %r10
	vmovd %rax, %xmm17
	vmovd %xmm17, %rax
	vmovd %eax, %xmm17
	vmovd (%rax), %xmm1
