# vas-obj-flags: -mavx512bitalg -mavx512vl -mavx512vpopcntdq
# AVX512_BITALG's and AVX512_VPOPCNTDQ's population counts at every length.
	.text
	vpopcntb	%xmm1, %xmm2
	vpopcntb	%ymm4, %ymm5
	vpopcntb	%zmm17, %zmm25
	vpopcntb	64(%rax), %zmm3
	vpopcntw	32(%rsp,%rcx,2), %ymm9
	vpopcntw	%xmm20, %xmm21
	vpopcntd	%xmm3, %xmm4
	vpopcntd	%ymm13, %ymm14
	vpopcntq	128(%rsp,%rcx,8), %zmm30
	vpopcntq	16(%rdi), %xmm7
