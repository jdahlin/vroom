	.text
	vpaddusb	%ymm1, %ymm2, %ymm3
	vpaddusw	%xmm1, %xmm2, %xmm3
	vpaddsb	%ymm1, %ymm2, %ymm3
	vpaddsw	(%rax), %xmm2, %xmm3
	vpsubusb	%ymm1, %ymm2, %ymm3
	vpsubusw	%xmm1, %xmm2, %xmm3
	vpsubsb	%ymm1, %ymm2, %ymm3
	vpsubsw	(%rax), %ymm2, %ymm3
	vpsubusb	%zmm1, %zmm2, %zmm3
	vpaddsw	%zmm1, %zmm2, %zmm3
