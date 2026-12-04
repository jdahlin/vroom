# EVEX embedded broadcast {1toN}: EVEX.b, disp8 in units of the element
# (BLAKE3's blake3_avx512_x86-64_unix.S), encodings as llvm-mc's
	.text
	vpaddd (%rax){1to16}, %zmm1, %zmm2
	vpaddd 8(%rax){1to16}, %zmm1, %zmm2
	vpaddd 12(%rax){1to8}, %ymm1, %ymm2
	vpaddd 6(%rax){1to4}, %xmm1, %xmm2
	vpaddd -512(%rax){1to16}, %zmm1, %zmm2
	vpaddd 512(%rax){1to16}, %zmm1, %zmm2
	vpaddq 16(%rax){1to8}, %zmm1, %zmm2
	vpaddq 12(%rax){1to8}, %zmm1, %zmm2
	vpaddd x(%rip){1to16}, %zmm1, %zmm2{%k1}
	vpaddd x(%rip) {1to8}, %ymm4, %ymm4{%k2}{z}
	vpxord 4(%rax){1to16}, %zmm1, %zmm2
	vpcmpltud 4(%rax){1to16}, %zmm1, %k2{%k1}
	.intel_syntax noprefix
	vpaddd zmm2{k1}, zmm0, dword ptr [rip+x] {1to16}
	vpaddd ymm4 {k2}, ymm4, dword ptr [rip+x]{1to8}
	vpaddd zmm2, zmm1, dword ptr [rax+8] {1to16}
	vpaddq zmm2, zmm1, qword ptr [rax+16] {1to8}
	vpcmpltud k2{k1}, zmm1, dword ptr [rax+4] {1to16}
	.att_syntax prefix
x:
	.long 1
