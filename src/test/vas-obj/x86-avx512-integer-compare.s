# AVX-512 integer compares into a mask: vpcmp{,u}{b,w,d,q} with an
# immediate predicate and MC's aliases with the predicate in the name, as
# llvm-mc (LLVM's BLAKE3 blake3_avx512_x86-64_unix.S: vpcmpltud)
	.text
	vpcmpud $1, %zmm0, %zmm2, %k1
	vpcmpd $2, %ymm0, %ymm2, %k2
	vpcmpuq $4, %xmm1, %xmm3, %k3
	vpcmpq $5, (%rax), %zmm2, %k1
	vpcmpub $6, %zmm0, %zmm2, %k1
	vpcmpb $1, %ymm0, %ymm2, %k1
	vpcmpuw $2, %xmm0, %xmm2, %k1
	vpcmpw $0, %zmm0, %zmm2, %k1{%k2}
	vpcmpltud %ymm0, %ymm2, %k2
	vpcmpltud %zmm0, %zmm2, %k1
	vpcmpequd %zmm0, %zmm2, %k1
	vpcmpnequb %zmm0, %zmm2, %k1
	vpcmpleq %xmm0, %xmm2, %k1
	vpcmpnltw %ymm0, %ymm2, %k1
	vpcmpnleuq 64(%rdi), %zmm2, %k1
	vpcmpltb %zmm0, %zmm2, %k1
	vpcmpeqd %zmm0, %zmm2, %k1
	.intel_syntax noprefix
	vpcmpltud k2, ymm2, ymm0
	vpcmpltud k1,zmm2,zmm0
	vpcmpud k1, zmm2, zmm0, 1
	.att_syntax prefix
