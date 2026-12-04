# vpbroadcast{b,w,d,q} from a general register: EVEX only (AVX-512), never
# VEX's xmm form with the register's number (BLAKE3's vpbroadcastd ymm14,edx),
# encodings as llvm-mc's
	.text
	vpbroadcastd %edx, %ymm14
	vpbroadcastd %r8d, %ymm15
	vpbroadcastd %eax, %xmm1
	vpbroadcastq %rax, %zmm2
	vpbroadcastw %ecx, %ymm3
	vpbroadcastb %esi, %xmm4
	vpbroadcastd %xmm2, %ymm14
	.intel_syntax noprefix
	vpbroadcastd ymm8, r8d
	vpbroadcastd ymm1 {k1}, edx
