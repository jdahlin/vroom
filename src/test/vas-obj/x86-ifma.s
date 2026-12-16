# AVX-512 IFMA and AVX-IFMA ({vex}), as openssl's rsaz writes them
	vpmadd52luq	0(%rsi),%ymm1,%ymm3
	vpmadd52huq	32(%rsi),%ymm1,%ymm16
	vpmadd52luq	%zmm2,%zmm3,%zmm4
	vpmadd52huq	64(%rcx),%zmm2,%zmm20
	vpmadd52luq	%xmm1,%xmm2,%xmm3
{vex}	vpmadd52luq	0(%rsi),%ymm1,%ymm3
{vex}	vpmadd52huq	%xmm9,%xmm2,%xmm11
{vex}	vpmadd52luq	64(%r12),%ymm1,%ymm6
{evex}	vpaddq	%ymm1,%ymm2,%ymm3
{vex}	vpaddq	%ymm1,%ymm2,%ymm3
# the masked blends beside them
	vpblendmq	%ymm20,%ymm0,%ymm0{%k1}
	vpblendmd	%zmm1,%zmm2,%zmm3{%k2}
	vpblendmb	32(%rsi),%ymm1,%ymm2{%k3}
	vpblendmw	%xmm1,%xmm2,%xmm3{%k4}{z}
	vblendvpd	%ymm1,%ymm2,%ymm3,%ymm4
	vblendvpd	%xmm8,32(%rsi),%xmm10,%xmm11
	vbroadcastf64x2	16(%rsi),%zmm1
	vbroadcastf32x4	(%rsi),%ymm17
	.value	0x1c2,0xc,7
