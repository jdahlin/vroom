	.text
	cntb x0, #31
	cntw x3, #14
	cntd x4, #1, mul #3
	ptrue p0.s, #31
	ptrue p7.b, #9
	ptrue p1.d, vl2
