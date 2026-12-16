	.text
	vpsllvq	const(%rip), %zmm0, %zmm4
	vpsrlvq	const(%rip), %zmm1, %zmm2
	vpsllvq	%zmm30, %zmm1, %zmm2{%k1}{z}
	vpsrlvq	64(%rax), %ymm17, %ymm2
	vpsllvd	-128(%rsp,%rcx,4), %zmm3, %zmm20
	vpsrlvd	%xmm16, %xmm1, %xmm2
	vpsrlvq	8(%rax){1to8}, %zmm1, %zmm2
	vpsrldq	$0xf, %zmm9, %zmm13
	vpslldq	$0x1, %zmm9, %zmm11
	vpsrldq	$0x4, 64(%rdi), %zmm1
	vpslldq	$0x2, %xmm20, %xmm21
	ret
	.data
const:
	.quad 0
