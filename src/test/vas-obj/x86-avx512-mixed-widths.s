# conversions between dwords and doubles or floats without a sign, at each width, the three orders
# of a fused multiply-add, and a choice by bits
	.text
	vcvtudq2pd %xmm1, %ymm2
	vcvtudq2pd %ymm1, %zmm2
	vcvtudq2pd %ymm17, %zmm30
	vcvtudq2ps %xmm1, %xmm2
	vcvtudq2ps %ymm1, %ymm2
	vcvtudq2ps %zmm1, %zmm2
	vcvttps2udq %xmm1, %xmm2
	vcvttps2udq %ymm1, %ymm2
	vcvttps2udq %zmm1, %zmm2
	vcvttpd2udq %ymm1, %xmm2
	vcvttpd2udq %zmm1, %ymm2
	vfmadd132ps %xmm1, %xmm2, %xmm3
	vfmadd132ps %ymm1, %ymm2, %ymm3
	vfmadd132ps %zmm1, %zmm2, %zmm3
	vfmadd132ps 64(%rax), %zmm2, %zmm3
	vfmadd132ps 32(%rax,%rcx,4), %ymm2, %ymm13
	vfmadd213ps %xmm1, %xmm2, %xmm3
	vfmadd213ps %ymm1, %ymm2, %ymm3
	vfmadd213ps %zmm1, %zmm2, %zmm3
	vfmadd213ps (%rax), %zmm18, %zmm31
	vfmadd213ps 16(%rax){1to16}, %zmm3, %zmm8
	vfmadd231ps 8(%rax){1to16}, %zmm2, %zmm8
	vpternlogd $0xca, %zmm1, %zmm2, %zmm3
	vpternlogd $226, %zmm1, %zmm2, %zmm3
