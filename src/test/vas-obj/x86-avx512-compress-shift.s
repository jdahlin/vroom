# vas-obj-flags: -mavx512bw -mavx512dq -mavx512vl -mavx512vbmi -mavx512vbmi2
# The lanes a mask names moved together or apart, the sign bits of lanes to a
# mask, funnel shifts and vpmultishiftqb, at every length.
	.text
	vpcompressb	%zmm17, %zmm16{%k1}
	vpcompressb	%ymm3, %ymm9{%k2}{z}
	vpcompressb	%xmm3, %xmm4
	vpcompressb	%zmm20, 64(%rax){%k1}
	vpcompressb	%zmm2, 200(%rdi,%rcx,4)
	vpexpandb	%zmm17, %zmm16{%k1}{z}
	vpexpandb	%ymm9, %ymm3{%k7}
	vpexpandb	%xmm1, %xmm22
	vpexpandb	-8(%rdi), %zmm3{%k1}
	vpmovb2m	%zmm16, %k1
	vpmovb2m	%ymm6, %k2
	vpmovb2m	%xmm31, %k0
	vpcompressw	%zmm17, %zmm16{%k1}
	vpcompressw	%ymm3, %ymm9{%k2}{z}
	vpcompressw	%xmm3, %xmm4
	vpcompressw	%zmm20, 64(%rax){%k1}
	vpcompressw	%zmm2, 200(%rdi,%rcx,4)
	vpexpandw	%zmm17, %zmm16{%k1}{z}
	vpexpandw	%ymm9, %ymm3{%k7}
	vpexpandw	%xmm1, %xmm22
	vpexpandw	-8(%rdi), %zmm3{%k1}
	vpmovw2m	%zmm16, %k1
	vpmovw2m	%ymm6, %k2
	vpmovw2m	%xmm31, %k0
	vpcompressd	%zmm17, %zmm16{%k1}
	vpcompressd	%ymm3, %ymm9{%k2}{z}
	vpcompressd	%xmm3, %xmm4
	vpcompressd	%zmm20, 64(%rax){%k1}
	vpcompressd	%zmm2, 200(%rdi,%rcx,4)
	vpexpandd	%zmm17, %zmm16{%k1}{z}
	vpexpandd	%ymm9, %ymm3{%k7}
	vpexpandd	%xmm1, %xmm22
	vpexpandd	-8(%rdi), %zmm3{%k1}
	vpmovd2m	%zmm16, %k1
	vpmovd2m	%ymm6, %k2
	vpmovd2m	%xmm31, %k0
	vpcompressq	%zmm17, %zmm16{%k1}
	vpcompressq	%ymm3, %ymm9{%k2}{z}
	vpcompressq	%xmm3, %xmm4
	vpcompressq	%zmm20, 64(%rax){%k1}
	vpcompressq	%zmm2, 200(%rdi,%rcx,4)
	vpexpandq	%zmm17, %zmm16{%k1}{z}
	vpexpandq	%ymm9, %ymm3{%k7}
	vpexpandq	%xmm1, %xmm22
	vpexpandq	-8(%rdi), %zmm3{%k1}
	vpmovq2m	%zmm16, %k1
	vpmovq2m	%ymm6, %k2
	vpmovq2m	%xmm31, %k0
	vpmultishiftqb	%zmm17, %zmm16, %zmm16
	vpmultishiftqb	%ymm1, %ymm2, %ymm3
	vpmultishiftqb	64(%rax), %zmm1, %zmm2{%k1}
	vpmultishiftqb	8(%rax){1to8}, %zmm1, %zmm2
	vpshldw	$1, %zmm17, %zmm16, %zmm18
	vpshldw	$7, 32(%rsi), %ymm1, %ymm2{%k3}
	vpshldw	$255, %xmm1, %xmm2, %xmm3{%k3}{z}
	vpshldd	$1, %zmm17, %zmm16, %zmm18
	vpshldd	$7, 32(%rsi), %ymm1, %ymm2{%k3}
	vpshldd	$255, %xmm1, %xmm2, %xmm3{%k3}{z}
	vpshldq	$1, %zmm17, %zmm16, %zmm18
	vpshldq	$7, 32(%rsi), %ymm1, %ymm2{%k3}
	vpshldq	$255, %xmm1, %xmm2, %xmm3{%k3}{z}
	vpshrdw	$1, %zmm17, %zmm16, %zmm18
	vpshrdw	$7, 32(%rsi), %ymm1, %ymm2{%k3}
	vpshrdw	$255, %xmm1, %xmm2, %xmm3{%k3}{z}
	vpshrdd	$1, %zmm17, %zmm16, %zmm18
	vpshrdd	$7, 32(%rsi), %ymm1, %ymm2{%k3}
	vpshrdd	$255, %xmm1, %xmm2, %xmm3{%k3}{z}
	vpshrdq	$1, %zmm17, %zmm16, %zmm18
	vpshrdq	$7, 32(%rsi), %ymm1, %ymm2{%k3}
	vpshrdq	$255, %xmm1, %xmm2, %xmm3{%k3}{z}
	vpminsq	%zmm1, %zmm2, %zmm3
	vpminuq	%zmm17, %zmm2, %zmm3
	vpmaxsq	(%rax), %zmm2, %zmm19
	vpmaxuq	%zmm1, %zmm2, %zmm3{%k1}{z}
