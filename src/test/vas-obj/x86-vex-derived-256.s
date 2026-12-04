# 256-bit forms of the SSE instructions vas encodes as VEX by deriving them
# from the legacy ones: VEX.L from a ymm operand, as llvm-mc (BLAKE3's
# vunpcklpd %ymm9, %ymm8, %ymm12 came out 128-bit)
	.text
	vunpcklpd %ymm9,%ymm8,%ymm12
	vunpckhps %ymm3,%ymm2,%ymm1
	vandpd %ymm3,%ymm2,%ymm1
	vandnps (%rax),%ymm2,%ymm1
	vpshufd $0x93,%ymm3,%ymm1
	vpsrldq $4,%ymm3,%ymm1
	vcvtdq2pd %xmm3,%ymm1
	vcvtpd2ps %ymm3,%xmm1
	vsqrtps %ymm3,%ymm1
	vmovmskps %ymm3,%eax
	vptest %ymm1,%ymm2
	vunpcklpd %xmm9,%xmm8,%xmm12
