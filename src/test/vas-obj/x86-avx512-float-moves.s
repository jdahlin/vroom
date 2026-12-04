# EVEX vmovups, vmovupd, vmovaps and vmovapd: zmm, masks, xmm16..31
# (BLAKE3's blake3_avx512_x86-64_unix.S), encodings as llvm-mc's
	.text
	vmovups (%rax), %zmm1
	vmovups -64(%r8,%rdx), %zmm8
	vmovups %zmm9, 128(%rdi)
	vmovupd (%rax), %zmm1{%k1}{z}
	vmovaps %zmm2, %zmm3
	vmovapd %zmm4, 64(%rsi){%k2}
	vmovups %xmm17, (%rax)
	vmovaps (%rax), %ymm20
	.intel_syntax noprefix
	vmovups zmm8, zmmword ptr [r8+rdx-0x1*0x40]
	vmovups zmm9, zmmword ptr [r8+rdx-0x30]
	vmovups zmmword ptr [rdi+64], zmm1
	vmovaps zmm1 {k1}, zmmword ptr [rax]
