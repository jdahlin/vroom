	.text
	vpermq	$27, %zmm1, %zmm2
	vpermq	$78, %zmm19, %zmm20
	vpermq	$78, 64(%rax), %zmm20{%k1}
	vpermq	$27, %ymm18, %ymm2
	vpermq	%zmm1, %zmm2, %zmm3
