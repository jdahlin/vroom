	.text
	vpsravd	%zmm1, %zmm2, %zmm3
	vpsravd	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpsravq	%zmm1, %zmm2, %zmm3
	vpsravq	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpsllvw	%zmm1, %zmm2, %zmm3
	vpsllvw	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpsrlvw	%zmm1, %zmm2, %zmm3
	vpsrlvw	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpsravw	%zmm1, %zmm2, %zmm3
	vpsravw	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpminuw	%zmm1, %zmm2, %zmm3
	vpminuw	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpmaxuw	%zmm1, %zmm2, %zmm3
	vpmaxuw	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpminud	%zmm1, %zmm2, %zmm3
	vpminud	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpmaxud	%zmm1, %zmm2, %zmm3
	vpmaxud	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpminsd	%zmm1, %zmm2, %zmm3
	vpminsd	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpmaxsd	%zmm1, %zmm2, %zmm3
	vpmaxsd	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpminsb	%zmm1, %zmm2, %zmm3
	vpminsb	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpmaxsb	%zmm1, %zmm2, %zmm3
	vpmaxsb	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpminub	%zmm1, %zmm2, %zmm3
	vpminub	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpmaxub	%zmm1, %zmm2, %zmm3
	vpmaxub	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpermw	%zmm1, %zmm2, %zmm3
	vpermw	128(%rax), %zmm20, %zmm21{%k1}{z}
	vpabsb	%zmm1, %zmm22
	vpabsb	64(%rdi), %zmm2
	vpabsw	%zmm1, %zmm22
	vpabsw	64(%rdi), %zmm2
	vpabsd	%zmm1, %zmm22
	vpabsd	64(%rdi), %zmm2
	vsqrtpd	%zmm1, %zmm22
	vsqrtpd	64(%rdi), %zmm2
	vcvttps2udq	%zmm1, %zmm22
	vcvttps2udq	64(%rdi), %zmm2
	vcvtudq2ps	%zmm1, %zmm22
	vcvtudq2ps	64(%rdi), %zmm2
	vpmovzxbw	%ymm1, %zmm2
	vpmovzxbw	32(%rdi), %zmm2
	vpmovsxbw	%ymm1, %zmm2
	vpmovsxbw	32(%rdi), %zmm2
	vpmovzxwd	%ymm1, %zmm2
	vpmovzxwd	32(%rdi), %zmm2
	vpmovsxwd	%ymm1, %zmm2
	vpmovsxwd	32(%rdi), %zmm2
	vcvtps2pd	%ymm1, %zmm2
	vcvtps2pd	32(%rdi), %zmm2
	vcvtdq2pd	%ymm1, %zmm2
	vcvtdq2pd	32(%rdi), %zmm2
	vcvtudq2pd	%ymm1, %zmm2
	vcvtudq2pd	32(%rdi), %zmm2
	vcvttpd2dq	%zmm1, %ymm2
	vcvtpd2ps	%zmm1, %ymm2
	vcvttpd2udq	%zmm1, %ymm2
	vbroadcastss	%xmm1, %zmm2
	vbroadcastsd	%xmm1, %zmm2
	vbroadcastsd	%xmm1, %ymm2
	vbroadcastsd	8(%rax), %ymm2
	vpsravd	%ymm1, %ymm2, %ymm3
	vpmovsxwd	%xmm1, %ymm2
	vpmovsxbd	%xmm1, %ymm2
	pmovsxwd	%xmm1, %xmm2
	pmovsxbd	(%rax), %xmm2
