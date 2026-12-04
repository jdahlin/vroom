# AVX-512 broadcasts, two-table permutes, unpacks and shuffles (BLAKE3's
# blake3_avx512_x86-64_unix.S), encodings as llvm-mc's
	.text
	vpbroadcastw (%rax), %zmm1
	vpbroadcastd 8(%rax), %zmm2
	vpbroadcastq -8(%rax), %zmm3
	vpbroadcastd %xmm4, %zmm5
	vpermt2d %zmm1, %zmm2, %zmm3
	vpermt2q %zmm1, %zmm2, %zmm3
	vpermi2d %zmm17, %zmm18, %zmm19
	vpermi2q (%rax), %zmm2, %zmm3
	vpunpckldq %zmm1, %zmm2, %zmm3
	vpunpckhdq %zmm1, %zmm2, %zmm3
	vpunpcklqdq %zmm1, %zmm2, %zmm3
	vpunpckhqdq %zmm1, %zmm2, %zmm3
	vshufps $0x88, %zmm1, %zmm2, %zmm3
	vshufpd $0x55, %zmm1, %zmm2, %zmm3
	vshufps $0xdd, 64(%rax), %zmm2, %zmm3
	.intel_syntax noprefix
	vpermt2d zmm3, zmm2, zmm1
	vpunpcklqdq zmm3, zmm2, zmm1
	vshufps zmm3, zmm2, zmm1, 0x88
	vpbroadcastd zmm2, dword ptr [rax+8]
