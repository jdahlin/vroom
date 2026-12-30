# x86: moves past the cache (SSE to AVX-512), and SSE4a's bit fields
	movntdq %xmm3, (%rax)
	movntps %xmm1, (%rdi)
	movntpd %xmm10, 16(%r9)
	movntss %xmm1, (%rdi)
	movntsd %xmm9, 8(%r9)
	extrq $1, $2, %xmm1
	extrq $63, $5, %xmm11
	extrq %xmm2, %xmm9
	insertq %xmm12, %xmm1
	insertq $1, $2, %xmm12, %xmm1
	insertq $7, $33, %xmm2, %xmm14
	vmovntdqa (%rdi), %xmm9
	vmovntdqa 32(%r9), %ymm1
	vmovntdqa 64(%r9), %zmm17
	vmovntdq %ymm1, (%rdi)
	vmovntdq %xmm12, sym(%rip)
	vmovntdq %zmm17, 64(%r9)
	vmovntps %ymm1, (%rdi)
	vmovntps %zmm1, (%r9)
	vmovntpd %xmm9, (%r12)
	vmovntpd %zmm1, 128(%r9)
