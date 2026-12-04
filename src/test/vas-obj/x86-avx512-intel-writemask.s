# Intel syntax writemasks and zeroing, with and without spaces before the
# braces (BLAKE3's blake3_avx512_x86-64_unix.S), encodings as llvm-mc's
	.text
	.intel_syntax noprefix
	vpaddd ymm4 {k2}, ymm4, ymm5
	vpaddd zmm4{k2}, zmm4, zmm5
	vpaddd zmm4 {k2}{z}, zmm4, zmm5
	vpaddd zmm4{k3} {z}, zmm4, zmm5
	vpaddd zmm1{k1},zmm1,zmm2
	vmovdqu32 zmm0{k1}{z}, zmmword ptr [rsi]
	vmovdqu32 zmmword ptr [rdi]{k1}, zmm0
	vpcmpltud k2{k1}, zmm0, zmm1
	.att_syntax prefix
	vpaddd %zmm5, %zmm4, %zmm4{%k2}{z}
	vpaddd %zmm5, %zmm4, %zmm4 {%k2} {z}
	vmovdqu32 %zmm0, (%rdi){%k1}
