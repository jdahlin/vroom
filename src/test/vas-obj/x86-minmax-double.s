# vas-obj-flags: -mavx512f -mavx512vl
# the larger and smaller of doubles: SSE2, VEX and EVEX (xmm to zmm, high registers, masks,
# memory with a scaled displacement, a broadcast)
	.text
	maxpd	%xmm1, %xmm2
	minpd	(%rdi), %xmm9
	vmaxpd	%xmm1, %xmm2, %xmm3
	vminpd	%xmm9, %xmm10, %xmm11
	vmaxpd	(%rdi), %ymm2, %ymm3
	vminpd	%ymm1, %ymm12, %ymm3
	vmaxpd	%zmm1, %zmm2, %zmm3
	vminpd	%zmm17, %zmm2, %zmm30
	vmaxpd	%xmm17, %xmm2, %xmm3
	vminpd	64(%rdi,%rcx,4), %zmm2, %zmm3
	vmaxpd	65(%rdi), %zmm2, %zmm3
	vminpd	%zmm1, %zmm2, %zmm3{%k1}{z}
	vmaxpd	(%rdi){1to8}, %zmm2, %zmm3
