# AVX-512 VNNI and AVX-VNNI ({vex}), as Chromium's CPU test writes them
	vpdpbusd	%ymm0,%ymm0,%ymm0
	vpdpbusds	32(%rsi),%xmm1,%xmm2
	vpdpwssd	%zmm9,%zmm10,%zmm12
	vpdpwssds	64(%rcx),%zmm2,%zmm20
	vpdpbusd	%xmm17,%xmm2,%xmm3{%k1}
{vex}	vpdpbusd	%ymm0,%ymm0,%ymm0
{vex}	vpdpbusds	(%rax),%xmm1,%xmm2
{vex}	vpdpwssd	%ymm9,%ymm10,%ymm12
{vex}	vpdpwssds	64(%r12),%ymm1,%ymm6
