# AVX-512 byte and word unpacks, averages, permutes, and the conversions
# between lanes of any two widths (libyuv, Chromium's row_gcc.cc)
	.text
	vbroadcastf128 (%rax), %ymm1
	vpunpcklbw %zmm1, %zmm2, %zmm3
	vpunpckhbw 64(%rax), %zmm2, %zmm3
	vpunpcklwd %zmm1, %zmm2, %zmm3
	vpunpckhwd %ymm17, %ymm2, %ymm3
	vunpcklps %zmm1, %zmm2, %zmm3
	vunpckhps %zmm1, %zmm2, %zmm3
	vunpcklpd %zmm1, %zmm2, %zmm3
	vunpckhpd (%rax){1to8}, %zmm2, %zmm3
	vpavgb %zmm1, %zmm2, %zmm3
	vpavgw %zmm1, %zmm2, %zmm3
	vpsadbw %zmm1, %zmm2, %zmm3
	vpmuludq %zmm1, %zmm2, %zmm3
	vpmuldq %zmm1, %zmm2, %zmm3
	vpermi2b %zmm1, %zmm2, %zmm3
	vpermi2w %zmm1, %zmm2, %zmm3{%k2}{z}
	vpermt2w %zmm1, %zmm2, %zmm3
	vpermi2ps %zmm1, %zmm2, %zmm3
	vpermt2ps %zmm1, %zmm2, %zmm3
	vpermt2pd %zmm1, %zmm2, %zmm3
	vpalignr $12, %zmm0, %zmm1, %zmm1
	vpshufhw $0x1b, %zmm1, %zmm2
	vpshuflw $0x1b, 64(%rax), %zmm2
	vpmovzxbd 16(%rax), %zmm1
	vpmovzxbd %xmm1, %zmm17
	vpmovzxbq 8(%rax), %zmm1
	vpmovzxwq 16(%rax), %zmm1
	vpmovsxbd 16(%rax), %zmm1
	vpmovsxbq 8(%rax), %zmm1
	vpmovsxwq %xmm3, %zmm1
	vpmovzxbd 8(%rax), %ymm17
	vpmovzxbw %ymm1, %zmm2
	vpmovzxbw 16(%rax), %ymm18
	vpmovqb %zmm2, (%r9)
	vpmovqb %zmm2, 8(%r9)
	vpmovqb %zmm2, %xmm1
	vpmovdb %ymm2, 8(%r9)
	vpmovdb %zmm2, %xmm1
	vpmovdw %zmm2, %ymm1
	vpmovdw %ymm2, 16(%r9){%k1}
	vpmovswb %zmm2, %ymm1
	vpmovuswb %zmm2, 32(%r9)
	vpmovsdb %zmm2, %xmm1
	vpmovusdb %zmm2, 16(%r9)
	vpmovsqb %zmm2, %xmm1
	vpmovusqb %zmm2, 8(%r9)
	vpmovsdw %zmm2, %ymm1
	vpmovusdw %zmm2, %ymm1
	vpmovsqw %zmm2, %xmm1
	vpmovusqw %zmm2, 16(%r9)
	vpmovsqd %zmm2, %ymm1
	vpmovusqd %zmm2, 32(%r9)
	vpermt2w %xmm1, %xmm2, %xmm3
	vpblendmb %ymm1, %ymm2, %ymm3
	vmovd %eax, %xmm18
	vmovd %xmm18, %r9d
	vmovd 4(%rax), %xmm18
	vmovd %xmm18, 4(%rax)
	vmovq %rax, %xmm18
	vmovq %xmm18, %r9
	vmovq 8(%rax), %xmm18
	vmovq %xmm18, 8(%rax)
	vmovq %xmm18, %xmm1
