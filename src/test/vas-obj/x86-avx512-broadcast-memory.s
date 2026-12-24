# broadcasts from memory to zmm: disp8 counts in elements
	vbroadcastss	0(%rax), %zmm4
	vbroadcastss	(%rax), %zmm20
	vbroadcastss	64(%rax,%rcx,4), %zmm4
	vbroadcastss	.LCPI0_0(%rip), %zmm4
	vbroadcastsd	8(%rdi), %zmm17
	vbroadcastsd	1024(%rdi), %zmm1
	vpbroadcastd	(%rdi), %zmm1
	vpbroadcastq	8(%rdi), %zmm18
	vpbroadcastw	2(%rdi), %zmm1
	vpbroadcastb	1(%rdi), %zmm1
	vpbroadcastq	.LCPI0_0(%rip), %zmm2
	vpbroadcastd	(%rdi), %ymm17
	vpbroadcastq	(%rdi), %xmm17
.LCPI0_0:
