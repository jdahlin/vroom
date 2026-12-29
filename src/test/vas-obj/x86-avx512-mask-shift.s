	.text
	kshiftlb	$1, %k1, %k2
	kshiftlw	$2, %k1, %k3
	kshiftld	$31, %k4, %k5
	kshiftlq	$63, %k6, %k7
	kshiftrb	$7, %k7, %k0
	kshiftrw	$15, %k0, %k1
	kshiftrd	$count, %k2, %k3
	kshiftrq	$0xff, %k3, %k3
	.set	count, 5
