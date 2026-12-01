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
