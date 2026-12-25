# (v)pclmulqdq with the quadwords in the name (nettle's GHASH), by the vector's length and encoding
# vas-obj-flags: -Xclang -target-feature -Xclang +pclmul -Xclang -target-feature -Xclang +vpclmulqdq -mavx512f -mavx512vl
	pclmullqlqdq %xmm1, %xmm2
	pclmulhqlqdq %xmm1, %xmm12
	pclmullqhqdq (%rdi), %xmm2
	pclmulhqhqdq 16(%rax,%rcx,4), %xmm9
	pclmulqdq $0x10, %xmm1, %xmm2
	vpclmullqlqdq %xmm1, %xmm2, %xmm3
	vpclmulhqlqdq (%rax), %xmm9, %xmm3
	vpclmullqhqdq %ymm1, %ymm12, %ymm3
	vpclmulhqhqdq 32(%rax), %ymm2, %ymm3
	vpclmulhqlqdq %zmm1, %zmm2, %zmm3
	vpclmullqhqdq 64(%rax), %zmm2, %zmm30
	vpclmulhqhqdq %xmm17, %xmm2, %xmm3
