	vmaxps	%zmm1, %zmm2, %zmm3
	vmaxps	64(%rcx), %zmm0, %zmm25
	vminps	-128(%r13,%rax,4), %zmm17, %zmm4
	vfmadd231ps	%zmm9, %zmm30, %zmm1
	vfmadd231ps	4096(%rdx), %zmm0, %zmm15
	vfmadd231ps	8(%rsp), %zmm2, %zmm3
	vsqrtps	%zmm8, %zmm19
	vsqrtps	192(%rbx), %zmm0
	vrndscaleps	$1, %zmm0, %zmm0
	vrndscaleps	$9, 128(%r8), %zmm31
	vmaxps	%ymm1, %ymm2, %ymm3
	vmaxps	64(%rcx), %ymm0, %ymm9
	vminps	-128(%r13,%rax,4), %ymm7, %ymm4
	vfmadd231ps	%ymm9, %ymm14, %ymm1
	vfmadd231ps	4096(%rdx), %ymm0, %ymm15
	vsqrtps	%ymm8, %ymm11
	vsqrtps	192(%rbx), %ymm0
	vroundps	$1, %ymm0, %ymm0
	vroundps	$9, 128(%r8), %ymm13
	vmaxps	%xmm1, %xmm2, %xmm3
