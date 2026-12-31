# every form of the Advanced SIMD instructions that <arm_neon.h> uses
# vas-obj-flags: -march=armv8.7-a+fp16+rdma+dotprod+aes+sha2+sha3+sm4+fp16fml+i8mm+bf16+crc
	abs d31, d31
	abs v31.16b, v31.16b
	abs v31.2d, v31.2d
	abs v31.2s, v31.2s
	abs v31.4h, v31.4h
	abs v31.4s, v31.4s
	abs v31.8b, v31.8b
	abs v31.8h, v31.8h
	add d30, d31, d30
	add v30.16b, v31.16b, v30.16b
	add v30.2d, v31.2d, v30.2d
	add v30.2s, v31.2s, v30.2s
	add v30.4h, v31.4h, v30.4h
	add v30.4s, v31.4s, v30.4s
	add v30.8b, v31.8b, v30.8b
	add v30.8h, v31.8h, v30.8h
	addhn v30.2s, v31.2d, v30.2d
	addhn v30.4h, v31.4s, v30.4s
	addhn v30.8b, v31.8h, v30.8h
	addhn2 v31.16b, v30.8h, v29.8h
	addhn2 v31.4s, v30.2d, v29.2d
	addhn2 v31.8h, v30.4s, v29.4s
	addp d31, v31.2d
	addp v30.16b, v31.16b, v30.16b
	addp v30.2d, v31.2d, v30.2d
	addp v31.2s, v31.2s, v31.2s
	addp v30.4h, v31.4h, v30.4h
	addp v30.4s, v31.4s, v30.4s
	addp v30.8b, v31.8b, v30.8b
	addp v30.8h, v31.8h, v30.8h
	addv b31, v31.16b
	addv b31, v31.8b
	addv h31, v31.4h
	addv h31, v31.8h
	addv s31, v31.4s
	aesd v30.16b, v31.16b
	aese v30.16b, v31.16b
	aesimc v31.16b, v31.16b
	aesmc v31.16b, v31.16b
	and v30.16b, v31.16b, v30.16b
	and v30.8b, v31.8b, v30.8b
	bcax v29.16b, v31.16b, v30.16b, v29.16b
	bfcvt h31, s31
	bfcvtn v31.4h, v31.4s
	bfcvtn2 v30.8h, v31.4s
	bfdot v28.2s, v30.4h, v29.2h[3]
	bfdot v29.2s, v31.4h, v30.4h
	bfdot v31.4s, v30.8h, v29.2h[3]
	bfdot v29.4s, v31.8h, v30.8h
	bfmlalb v29.4s, v31.8h, v30.8h
	bfmlalb v31.4s, v30.8h, v7.h[7]
	bfmlalt v29.4s, v31.8h, v30.8h
	bfmlalt v31.4s, v30.8h, v7.h[7]
	bfmmla v29.4s, v31.8h, v30.8h
	bic v30.16b, v31.16b, v30.16b
	bic v30.8b, v31.8b, v30.8b
	bsl v29.16b, v31.16b, v30.16b
	bsl v29.8b, v31.8b, v30.8b
	cls v31.16b, v31.16b
	cls v31.2s, v31.2s
	cls v31.4h, v31.4h
	cls v31.4s, v31.4s
	cls v31.8b, v31.8b
	cls v31.8h, v31.8h
	clz v31.16b, v31.16b
	clz v31.2s, v31.2s
	clz v31.4h, v31.4h
	clz v31.4s, v31.4s
	clz v31.8b, v31.8b
	clz v31.8h, v31.8h
	cmeq d31, d31, #0
	cmeq d30, d31, d30
	cmeq v31.16b, v31.16b, #0
	cmeq v30.16b, v31.16b, v30.16b
	cmeq v31.2d, v31.2d, #0
	cmeq v30.2d, v31.2d, v30.2d
	cmeq v31.2s, v31.2s, #0
	cmeq v30.2s, v31.2s, v30.2s
	cmeq v31.4h, v31.4h, #0
	cmeq v30.4h, v31.4h, v30.4h
	cmeq v31.4s, v31.4s, #0
	cmeq v30.4s, v31.4s, v30.4s
	cmeq v31.8b, v31.8b, #0
	cmeq v30.8b, v31.8b, v30.8b
	cmeq v31.8h, v31.8h, #0
	cmeq v30.8h, v31.8h, v30.8h
	cmge d31, d31, #0
	cmge d30, d30, d31
	cmge v31.16b, v31.16b, #0
	cmge v30.16b, v30.16b, v31.16b
	cmge v31.2d, v31.2d, #0
	cmge v30.2d, v30.2d, v31.2d
	cmge v31.2s, v31.2s, #0
	cmge v30.2s, v30.2s, v31.2s
	cmge v31.4h, v31.4h, #0
	cmge v30.4h, v30.4h, v31.4h
	cmge v31.4s, v31.4s, #0
	cmge v30.4s, v30.4s, v31.4s
	cmge v31.8b, v31.8b, #0
	cmge v30.8b, v30.8b, v31.8b
	cmge v31.8h, v31.8h, #0
	cmge v30.8h, v30.8h, v31.8h
	cmgt d31, d31, #0
	cmgt d30, d30, d31
	cmgt v31.16b, v31.16b, #0
	cmgt v30.16b, v30.16b, v31.16b
	cmgt v31.2d, v31.2d, #0
	cmgt v30.2d, v30.2d, v31.2d
	cmgt v31.2s, v31.2s, #0
	cmgt v30.2s, v30.2s, v31.2s
	cmgt v31.4h, v31.4h, #0
	cmgt v30.4h, v30.4h, v31.4h
	cmgt v31.4s, v31.4s, #0
	cmgt v30.4s, v30.4s, v31.4s
	cmgt v31.8b, v31.8b, #0
	cmgt v30.8b, v30.8b, v31.8b
	cmgt v31.8h, v31.8h, #0
	cmgt v30.8h, v30.8h, v31.8h
	cmhi d30, d30, d31
	cmhi v30.16b, v30.16b, v31.16b
	cmhi v30.2d, v30.2d, v31.2d
	cmhi v30.2s, v30.2s, v31.2s
	cmhi v30.4h, v30.4h, v31.4h
	cmhi v30.4s, v30.4s, v31.4s
	cmhi v30.8b, v30.8b, v31.8b
	cmhi v30.8h, v30.8h, v31.8h
	cmhs d30, d30, d31
	cmhs v30.16b, v30.16b, v31.16b
	cmhs v30.2d, v30.2d, v31.2d
	cmhs v30.2s, v30.2s, v31.2s
	cmhs v30.4h, v30.4h, v31.4h
	cmhs v30.4s, v30.4s, v31.4s
	cmhs v30.8b, v30.8b, v31.8b
	cmhs v30.8h, v30.8h, v31.8h
	cmle d31, d31, #0
	cmle v31.16b, v31.16b, #0
	cmle v31.2d, v31.2d, #0
	cmle v31.2s, v31.2s, #0
	cmle v31.4h, v31.4h, #0
	cmle v31.4s, v31.4s, #0
	cmle v31.8b, v31.8b, #0
	cmle v31.8h, v31.8h, #0
	cmlt d31, d31, #0
	cmlt v31.16b, v31.16b, #0
	cmlt v31.2d, v31.2d, #0
	cmlt v31.2s, v31.2s, #0
	cmlt v31.4h, v31.4h, #0
	cmlt v31.4s, v31.4s, #0
	cmlt v31.8b, v31.8b, #0
	cmlt v31.8h, v31.8h, #0
	cmtst d30, d31, d30
	cmtst v30.16b, v31.16b, v30.16b
	cmtst v30.2d, v31.2d, v30.2d
	cmtst v30.2s, v31.2s, v30.2s
	cmtst v30.4h, v31.4h, v30.4h
	cmtst v30.4s, v31.4s, v30.4s
	cmtst v30.8b, v31.8b, v30.8b
	cmtst v30.8h, v31.8h, v30.8h
	cnt v31.16b, v31.16b
	cnt v31.8b, v31.8b
	dup b30, v30.b[15]
	dup d31, v31.d[1]
	dup h31, v31.h[7]
	dup s31, v31.s[3]
	dup v31.16b, v31.b[15]
	dup v31.16b, w1
	dup v31.2d, v31.d[1]
	dup v31.2s, v31.s[3]
	dup v31.4h, v31.h[7]
	dup v31.4h, w1
	dup v31.4s, v31.s[3]
	dup v31.8b, v31.b[15]
	dup v31.8b, w1
	dup v31.8h, v31.h[7]
	dup v31.8h, w1
	eor v30.16b, v31.16b, v30.16b
	eor v30.8b, v31.8b, v30.8b
	eor3 v29.16b, v31.16b, v30.16b, v29.16b
	ext v30.16b, v31.16b, v30.16b, #15
	ext v30.8b, v31.8b, v30.8b, #7
	fabd d31, d31, d30
	fabd h31, h31, h30
	fabd s31, s31, s30
	fabd v30.2d, v31.2d, v30.2d
	fabd v30.2s, v31.2s, v30.2s
	fabd v30.4h, v31.4h, v30.4h
	fabd v30.4s, v31.4s, v30.4s
	fabd v30.8h, v31.8h, v30.8h
	fabs d31, d31
	fabs h31, h31
	fabs v31.2d, v31.2d
	fabs v31.2s, v31.2s
	fabs v31.4h, v31.4h
	fabs v31.4s, v31.4s
	fabs v31.8h, v31.8h
	facge d31, d30, d31
	facge h31, h30, h31
	facge s31, s30, s31
	facge v30.2d, v30.2d, v31.2d
	facge v30.2s, v30.2s, v31.2s
	facge v30.4h, v30.4h, v31.4h
	facge v30.4s, v30.4s, v31.4s
	facge v30.8h, v30.8h, v31.8h
	facgt d31, d30, d31
	facgt h31, h30, h31
	facgt s31, s30, s31
	facgt v30.2d, v30.2d, v31.2d
	facgt v30.2s, v30.2s, v31.2s
	facgt v30.4h, v30.4h, v31.4h
	facgt v30.4s, v30.4s, v31.4s
	facgt v30.8h, v30.8h, v31.8h
	fadd d31, d31, d30
	fadd h31, h31, h30
	fadd v31.2d, v31.2d, v30.2d
	fadd v31.2s, v31.2s, v30.2s
	fadd v30.4h, v31.4h, v30.4h
	fadd v31.4s, v31.4s, v30.4s
	fadd v30.8h, v31.8h, v30.8h
	faddp d31, v31.2d
	faddp s31, v31.2s
	faddp v30.2d, v31.2d, v30.2d
	faddp v30.2s, v31.2s, v30.2s
	faddp v30.4h, v31.4h, v30.4h
	faddp v31.4s, v31.4s, v31.4s
	faddp v30.8h, v31.8h, v30.8h
	fcadd v31.2d, v31.2d, v30.2d, #270
	fcadd v30.2s, v31.2s, v30.2s, #270
	fcadd v30.4h, v31.4h, v30.4h, #270
	fcadd v30.4s, v31.4s, v30.4s, #270
	fcadd v30.8h, v31.8h, v30.8h, #270
	fcmeq d31, d31, #0.0
	fcmeq d31, d31, d30
	fcmeq h31, h31, #0.0
	fcmeq h31, h31, h30
	fcmeq s31, s31, #0.0
	fcmeq s31, s31, s30
	fcmeq v31.2d, v31.2d, #0.0
	fcmeq v30.2d, v31.2d, v30.2d
	fcmeq v31.2s, v31.2s, #0.0
	fcmeq v30.2s, v31.2s, v30.2s
	fcmeq v31.4h, v31.4h, #0.0
	fcmeq v30.4h, v31.4h, v30.4h
	fcmeq v31.4s, v31.4s, #0.0
	fcmeq v30.4s, v31.4s, v30.4s
	fcmeq v31.8h, v31.8h, #0.0
	fcmeq v30.8h, v31.8h, v30.8h
	fcmge d31, d31, #0.0
	fcmge d31, d30, d31
	fcmge h31, h31, #0.0
	fcmge h31, h30, h31
	fcmge s31, s31, #0.0
	fcmge s31, s30, s31
	fcmge v31.2d, v31.2d, #0.0
	fcmge v30.2d, v30.2d, v31.2d
	fcmge v31.2s, v31.2s, #0.0
	fcmge v30.2s, v30.2s, v31.2s
	fcmge v31.4h, v31.4h, #0.0
	fcmge v30.4h, v30.4h, v31.4h
	fcmge v31.4s, v31.4s, #0.0
	fcmge v30.4s, v30.4s, v31.4s
	fcmge v31.8h, v31.8h, #0.0
	fcmge v30.8h, v30.8h, v31.8h
	fcmgt d31, d31, #0.0
	fcmgt d31, d30, d31
	fcmgt h31, h31, #0.0
	fcmgt h31, h30, h31
	fcmgt s31, s31, #0.0
	fcmgt s31, s30, s31
	fcmgt v31.2d, v31.2d, #0.0
	fcmgt v30.2d, v30.2d, v31.2d
	fcmgt v31.2s, v31.2s, #0.0
	fcmgt v30.2s, v30.2s, v31.2s
	fcmgt v31.4h, v31.4h, #0.0
	fcmgt v30.4h, v30.4h, v31.4h
	fcmgt v31.4s, v31.4s, #0.0
	fcmgt v30.4s, v30.4s, v31.4s
	fcmgt v31.8h, v31.8h, #0.0
	fcmgt v30.8h, v30.8h, v31.8h
	fcmla v31.2d, v30.2d, v29.2d, #270
	fcmla v29.2s, v30.2s, v31.2s, #270
	fcmla v29.4h, v31.4h, v30.4h, #270
	fcmla v31.4h, v30.4h, v29.h[1], #270
	fcmla v29.4s, v31.4s, v30.4s, #270
	fcmla v29.4s, v31.4s, v30.s[0], #270
	fcmla v29.8h, v31.8h, v30.8h, #270
	fcmla v31.8h, v30.8h, v29.h[3], #270
	fcmle d31, d31, #0.0
	fcmle h31, h31, #0.0
	fcmle s31, s31, #0.0
	fcmle v31.2d, v31.2d, #0.0
	fcmle v31.2s, v31.2s, #0.0
	fcmle v31.4h, v31.4h, #0.0
	fcmle v31.4s, v31.4s, #0.0
	fcmle v31.8h, v31.8h, #0.0
	fcmlt d31, d31, #0.0
	fcmlt h31, h31, #0.0
	fcmlt s31, s31, #0.0
	fcmlt v31.2d, v31.2d, #0.0
	fcmlt v31.2s, v31.2s, #0.0
	fcmlt v31.4h, v31.4h, #0.0
	fcmlt v31.4s, v31.4s, #0.0
	fcmlt v31.8h, v31.8h, #0.0
	fcvt d31, s31
	fcvtas d31, d31
	fcvtas h31, h31
	fcvtas s31, s31
	fcvtas v31.2d, v31.2d
	fcvtas v31.2s, v31.2s
	fcvtas v31.4h, v31.4h
	fcvtas v31.4s, v31.4s
	fcvtas v31.8h, v31.8h
	fcvtau d31, d31
	fcvtau h31, h31
	fcvtau s31, s31
	fcvtau v31.2d, v31.2d
	fcvtau v31.2s, v31.2s
	fcvtau v31.4h, v31.4h
	fcvtau v31.4s, v31.4s
	fcvtau v31.8h, v31.8h
	fcvtl v31.2d, v31.2s
	fcvtl v31.4s, v31.4h
	fcvtl2 v31.2d, v31.4s
	fcvtl2 v31.4s, v31.8h
	fcvtms d31, d31
	fcvtms h31, h31
	fcvtms s31, s31
	fcvtms v31.2d, v31.2d
	fcvtms v31.2s, v31.2s
	fcvtms v31.4h, v31.4h
	fcvtms v31.4s, v31.4s
	fcvtms v31.8h, v31.8h
	fcvtmu d31, d31
	fcvtmu h31, h31
	fcvtmu s31, s31
	fcvtmu v31.2d, v31.2d
	fcvtmu v31.2s, v31.2s
	fcvtmu v31.4h, v31.4h
	fcvtmu v31.4s, v31.4s
	fcvtmu v31.8h, v31.8h
	fcvtn v31.2s, v31.2d
	fcvtn v31.4h, v31.4s
	fcvtn2 v31.4s, v30.2d
	fcvtn2 v31.8h, v30.4s
	fcvtns d31, d31
	fcvtns h31, h31
	fcvtns s31, s31
	fcvtns v31.2d, v31.2d
	fcvtns v31.2s, v31.2s
	fcvtns v31.4h, v31.4h
	fcvtns v31.4s, v31.4s
	fcvtns v31.8h, v31.8h
	fcvtnu d31, d31
	fcvtnu h31, h31
	fcvtnu s31, s31
	fcvtnu v31.2d, v31.2d
	fcvtnu v31.2s, v31.2s
	fcvtnu v31.4h, v31.4h
	fcvtnu v31.4s, v31.4s
	fcvtnu v31.8h, v31.8h
	fcvtps d31, d31
	fcvtps h31, h31
	fcvtps s31, s31
	fcvtps v31.2d, v31.2d
	fcvtps v31.2s, v31.2s
	fcvtps v31.4h, v31.4h
	fcvtps v31.4s, v31.4s
	fcvtps v31.8h, v31.8h
	fcvtpu d31, d31
	fcvtpu h31, h31
	fcvtpu s31, s31
	fcvtpu v31.2d, v31.2d
	fcvtpu v31.2s, v31.2s
	fcvtpu v31.4h, v31.4h
	fcvtpu v31.4s, v31.4s
	fcvtpu v31.8h, v31.8h
	fcvtxn s31, d31
	fcvtxn v31.2s, v31.2d
	fcvtxn2 v31.4s, v30.2d
	fcvtzs d31, d31
	fcvtzs d30, d31, #1
	fcvtzs h31, h31
	fcvtzs h30, h31, #1
	fcvtzs s31, s31
	fcvtzs s30, s31, #1
	fcvtzs v31.2d, v31.2d
	fcvtzs v4.2d, v31.2d, #1
	fcvtzs v31.2s, v31.2s
	fcvtzs v6.2s, v31.2s, #1
	fcvtzs v31.4h, v31.4h
	fcvtzs v21.4h, v31.4h, #1
	fcvtzs v31.4s, v31.4s
	fcvtzs v6.4s, v31.4s, #1
	fcvtzs v31.8h, v31.8h
	fcvtzs v21.8h, v31.8h, #1
	fcvtzs w1, h31, #1
	fcvtzs x1, h31, #1
	fcvtzu d31, d31
	fcvtzu d30, d31, #1
	fcvtzu h31, h31
	fcvtzu h30, h31, #1
	fcvtzu s31, s31
	fcvtzu s30, s31, #1
	fcvtzu v31.2d, v31.2d
	fcvtzu v4.2d, v31.2d, #1
	fcvtzu v31.2s, v31.2s
	fcvtzu v6.2s, v31.2s, #1
	fcvtzu v31.4h, v31.4h
	fcvtzu v21.4h, v31.4h, #1
	fcvtzu v31.4s, v31.4s
	fcvtzu v6.4s, v31.4s, #1
	fcvtzu v31.8h, v31.8h
	fcvtzu v21.8h, v31.8h, #1
	fcvtzu w1, h31, #1
	fcvtzu x1, h31, #1
	fdiv d31, d31, d30
	fdiv h31, h31, h30
	fdiv v30.2d, v31.2d, v30.2d
	fdiv v30.2s, v31.2s, v30.2s
	fdiv v30.4h, v31.4h, v30.4h
	fdiv v30.4s, v31.4s, v30.4s
	fdiv v30.8h, v31.8h, v30.8h
	fmadd d31, d30, d29, d31
	fmadd h31, h30, h29, h31
	fmax d31, d31, d30
	fmax h31, h31, h30
	fmax v30.2d, v31.2d, v30.2d
	fmax v30.2s, v31.2s, v30.2s
	fmax v30.4h, v31.4h, v30.4h
	fmax v30.4s, v31.4s, v30.4s
	fmax v30.8h, v31.8h, v30.8h
	fmaxnm d31, d31, d30
	fmaxnm h31, h31, h30
	fmaxnm v30.2d, v31.2d, v30.2d
	fmaxnm v30.2s, v31.2s, v30.2s
	fmaxnm v30.4h, v31.4h, v30.4h
	fmaxnm v30.4s, v31.4s, v30.4s
	fmaxnm v30.8h, v31.8h, v30.8h
	fmaxnmp d31, v31.2d
	fmaxnmp s31, v31.2s
	fmaxnmp v30.2d, v31.2d, v30.2d
	fmaxnmp v30.2s, v31.2s, v30.2s
	fmaxnmp v30.4h, v31.4h, v30.4h
	fmaxnmp v30.4s, v31.4s, v30.4s
	fmaxnmp v30.8h, v31.8h, v30.8h
	fmaxnmv h31, v31.4h
	fmaxnmv h31, v31.8h
	fmaxnmv s31, v31.4s
	fmaxp d31, v31.2d
	fmaxp s31, v31.2s
	fmaxp v30.2d, v31.2d, v30.2d
	fmaxp v30.2s, v31.2s, v30.2s
	fmaxp v30.4h, v31.4h, v30.4h
	fmaxp v30.4s, v31.4s, v30.4s
	fmaxp v30.8h, v31.8h, v30.8h
	fmaxv h31, v31.4h
	fmaxv h31, v31.8h
	fmaxv s31, v31.4s
	fmin d31, d31, d30
	fmin h31, h31, h30
	fmin v30.2d, v31.2d, v30.2d
	fmin v30.2s, v31.2s, v30.2s
	fmin v30.4h, v31.4h, v30.4h
	fmin v30.4s, v31.4s, v30.4s
	fmin v30.8h, v31.8h, v30.8h
	fminnm d31, d31, d30
	fminnm h31, h31, h30
	fminnm v30.2d, v31.2d, v30.2d
	fminnm v30.2s, v31.2s, v30.2s
	fminnm v30.4h, v31.4h, v30.4h
	fminnm v30.4s, v31.4s, v30.4s
	fminnm v30.8h, v31.8h, v30.8h
	fminnmp d31, v31.2d
	fminnmp s31, v31.2s
	fminnmp v30.2d, v31.2d, v30.2d
	fminnmp v30.2s, v31.2s, v30.2s
	fminnmp v30.4h, v31.4h, v30.4h
	fminnmp v30.4s, v31.4s, v30.4s
	fminnmp v30.8h, v31.8h, v30.8h
	fminnmv h31, v31.4h
	fminnmv h31, v31.8h
	fminnmv s31, v31.4s
	fminp d31, v31.2d
	fminp s31, v31.2s
	fminp v30.2d, v31.2d, v30.2d
	fminp v30.2s, v31.2s, v30.2s
	fminp v30.4h, v31.4h, v30.4h
	fminp v30.4s, v31.4s, v30.4s
	fminp v30.8h, v31.8h, v30.8h
	fminv h31, v31.4h
	fminv h31, v31.8h
	fminv s31, v31.4s
	fmla d31, d30, v29.d[1]
	fmla h31, h30, v7.h[7]
	fmla s31, s30, v29.s[3]
	fmla v29.2d, v31.2d, v30.2d
	fmla v29.2d, v31.2d, v30.d[0]
	fmla v29.2s, v31.2s, v30.2s
	fmla v28.2s, v30.2s, v29.s[3]
	fmla v29.4h, v31.4h, v30.4h
	fmla v31.4h, v30.4h, v7.h[7]
	fmla v29.4s, v31.4s, v30.4s
	fmla v31.4s, v30.4s, v29.s[3]
	fmla v29.8h, v31.8h, v30.8h
	fmla v31.8h, v30.8h, v7.h[7]
	fmlal v29.2s, v31.2h, v30.2h
	fmlal v29.2s, v30.2h, v7.h[7]
	fmlal v29.4s, v31.4h, v30.4h
	fmlal v31.4s, v30.4h, v7.h[7]
	fmlal2 v29.2s, v31.2h, v30.2h
	fmlal2 v29.2s, v30.2h, v7.h[7]
	fmlal2 v29.4s, v31.4h, v30.4h
	fmlal2 v31.4s, v30.4h, v7.h[7]
	fmls d31, d30, v29.d[1]
	fmls h31, h30, v7.h[7]
	fmls s31, s30, v29.s[3]
	fmls v29.2d, v31.2d, v30.2d
	fmls v29.2d, v31.2d, v30.d[0]
	fmls v29.2s, v31.2s, v30.2s
	fmls v28.2s, v30.2s, v29.s[3]
	fmls v29.4h, v31.4h, v30.4h
	fmls v31.4h, v30.4h, v7.h[7]
	fmls v29.4s, v31.4s, v30.4s
	fmls v31.4s, v30.4s, v29.s[3]
	fmls v29.8h, v31.8h, v30.8h
	fmls v31.8h, v30.8h, v7.h[7]
	fmlsl v29.2s, v31.2h, v30.2h
	fmlsl v29.2s, v30.2h, v7.h[7]
	fmlsl v29.4s, v31.4h, v30.4h
	fmlsl v31.4s, v30.4h, v7.h[7]
	fmlsl2 v29.2s, v31.2h, v30.2h
	fmlsl2 v29.2s, v30.2h, v7.h[7]
	fmlsl2 v29.4s, v31.4h, v30.4h
	fmlsl2 v31.4s, v30.4h, v7.h[7]
	fmsub d31, d30, d29, d31
	fmsub h31, h30, h29, h31
	fmul d31, d31, d30
	fmul d31, d31, v30.d[1]
	fmul h31, h31, h30
	fmul h31, h31, v7.h[7]
	fmul s31, s31, v30.s[3]
	fmul v30.2d, v31.2d, v30.2d
	fmul v29.2d, v31.2d, v30.d[1]
	fmul v31.2s, v31.2s, v30.2s
	fmul v29.2s, v31.2s, v30.s[3]
	fmul v30.4h, v31.4h, v30.4h
	fmul v7.4h, v31.4h, v7.h[7]
	fmul v30.4s, v31.4s, v30.4s
	fmul v30.4s, v31.4s, v30.s[3]
	fmul v30.8h, v31.8h, v30.8h
	fmul v7.8h, v31.8h, v7.h[7]
	fmulx d31, d31, d30
	fmulx d31, d31, v30.d[1]
	fmulx h31, h31, h30
	fmulx h31, h31, v7.h[7]
	fmulx s31, s31, s30
	fmulx s31, s31, v30.s[3]
	fmulx v30.2d, v31.2d, v30.2d
	fmulx v29.2d, v31.2d, v30.d[1]
	fmulx v30.2s, v31.2s, v30.2s
	fmulx v29.2s, v31.2s, v30.s[3]
	fmulx v30.4h, v31.4h, v30.4h
	fmulx v7.4h, v31.4h, v7.h[7]
	fmulx v30.4s, v31.4s, v30.4s
	fmulx v30.4s, v31.4s, v30.s[3]
	fmulx v30.8h, v31.8h, v30.8h
	fmulx v7.8h, v31.8h, v7.h[7]
	fneg d31, d31
	fneg h31, h31
	fneg v31.2d, v31.2d
	fneg v31.2s, v31.2s
	fneg v31.4h, v31.4h
	fneg v31.4s, v31.4s
	fneg v31.8h, v31.8h
	frecpe d31, d31
	frecpe h31, h31
	frecpe s31, s31
	frecpe v31.2d, v31.2d
	frecpe v31.2s, v31.2s
	frecpe v31.4h, v31.4h
	frecpe v31.4s, v31.4s
	frecpe v31.8h, v31.8h
	frecps d31, d31, d30
	frecps h31, h31, h30
	frecps s31, s31, s30
	frecps v30.2d, v31.2d, v30.2d
	frecps v30.2s, v31.2s, v30.2s
	frecps v30.4h, v31.4h, v30.4h
	frecps v30.4s, v31.4s, v30.4s
	frecps v30.8h, v31.8h, v30.8h
	frecpx d31, d31
	frecpx h31, h31
	frecpx s31, s31
	frint32x d31, d31
	frint32x s31, s31
	frint32x v31.2d, v31.2d
	frint32x v31.2s, v31.2s
	frint32x v31.4s, v31.4s
	frint32z d31, d31
	frint32z s31, s31
	frint32z v31.2d, v31.2d
	frint32z v31.2s, v31.2s
	frint32z v31.4s, v31.4s
	frint64x d31, d31
	frint64x s31, s31
	frint64x v31.2d, v31.2d
	frint64x v31.2s, v31.2s
	frint64x v31.4s, v31.4s
	frint64z d31, d31
	frint64z s31, s31
	frint64z v31.2d, v31.2d
	frint64z v31.2s, v31.2s
	frint64z v31.4s, v31.4s
	frinta d31, d31
	frinta h31, h31
	frinta v31.2d, v31.2d
	frinta v31.2s, v31.2s
	frinta v31.4h, v31.4h
	frinta v31.4s, v31.4s
	frinta v31.8h, v31.8h
	frinti d31, d31
	frinti h31, h31
	frinti v31.2d, v31.2d
	frinti v31.2s, v31.2s
	frinti v31.4h, v31.4h
	frinti v31.4s, v31.4s
	frinti v31.8h, v31.8h
	frintm d31, d31
	frintm h31, h31
	frintm v31.2d, v31.2d
	frintm v31.2s, v31.2s
	frintm v31.4h, v31.4h
	frintm v31.4s, v31.4s
	frintm v31.8h, v31.8h
	frintn d31, d31
	frintn h31, h31
	frintn s31, s31
	frintn v31.2d, v31.2d
	frintn v31.2s, v31.2s
	frintn v31.4h, v31.4h
	frintn v31.4s, v31.4s
	frintn v31.8h, v31.8h
	frintp d31, d31
	frintp h31, h31
	frintp v31.2d, v31.2d
	frintp v31.2s, v31.2s
	frintp v31.4h, v31.4h
	frintp v31.4s, v31.4s
	frintp v31.8h, v31.8h
	frintx d31, d31
	frintx h31, h31
	frintx v31.2d, v31.2d
	frintx v31.2s, v31.2s
	frintx v31.4h, v31.4h
	frintx v31.4s, v31.4s
	frintx v31.8h, v31.8h
	frintz d31, d31
	frintz h31, h31
	frintz v31.2d, v31.2d
	frintz v31.2s, v31.2s
	frintz v31.4h, v31.4h
	frintz v31.4s, v31.4s
	frintz v31.8h, v31.8h
	frsqrte d31, d31
	frsqrte h31, h31
	frsqrte s31, s31
	frsqrte v31.2d, v31.2d
	frsqrte v31.2s, v31.2s
	frsqrte v31.4h, v31.4h
	frsqrte v31.4s, v31.4s
	frsqrte v31.8h, v31.8h
	frsqrts d31, d31, d30
	frsqrts h31, h31, h30
	frsqrts s31, s31, s30
	frsqrts v30.2d, v31.2d, v30.2d
	frsqrts v30.2s, v31.2s, v30.2s
	frsqrts v30.4h, v31.4h, v30.4h
	frsqrts v30.4s, v31.4s, v30.4s
	frsqrts v30.8h, v31.8h, v30.8h
	fsqrt d31, d31
	fsqrt h31, h31
	fsqrt v31.2d, v31.2d
	fsqrt v31.2s, v31.2s
	fsqrt v31.4h, v31.4h
	fsqrt v31.4s, v31.4s
	fsqrt v31.8h, v31.8h
	fsub d31, d31, d30
	fsub h31, h31, h30
	fsub v31.2d, v31.2d, v30.2d
	fsub v31.2s, v31.2s, v30.2s
	fsub v30.4h, v31.4h, v30.4h
	fsub v31.4s, v31.4s, v30.4s
	fsub v30.8h, v31.8h, v30.8h
	ins v31.b[15], v30.b[15]
	ins v31.b[15], w4
	ins v31.d[1], v30.d[1]
	ins v31.d[1], x6
	ins v31.h[7], v30.h[7]
	ins v31.h[7], w6
	ins v31.s[3], v30.s[3]
	ins v31.s[3], w6
	ld1 {v16.b}[15], [x3]
	ld1 {v16.d}[1], [x1]
	ld1 {v16.h}[7], [x2]
	ld1 {v16.s}[3], [x2]
	ld1r {v16.16b}, [x0]
	ld1r {v16.1d}, [x0]
	ld1r {v16.2d}, [x0]
	ld1r {v16.2s}, [x0]
	ld1r {v16.4h}, [x0]
	ld1r {v16.4s}, [x0]
	ld1r {v16.8b}, [x0]
	ld1r {v16.8h}, [x0]
	ld2 {v16.16b-v17.16b}, [x0]
	ld2 {v16.2d-v17.2d}, [x0]
	ld2 {v16.2s-v17.2s}, [x0]
	ld2 {v16.4h-v17.4h}, [x0]
	ld2 {v16.4s-v17.4s}, [x0]
	ld2 {v16.8b-v17.8b}, [x0]
	ld2 {v16.8h-v17.8h}, [x0]
	ld2 {v16.b-v17.b}[15], [x3]
	ld2 {v16.d-v17.d}[1], [x1]
	ld2 {v16.h-v17.h}[7], [x2]
	ld2 {v16.s-v17.s}[3], [x2]
	ld2r {v16.16b-v17.16b}, [x0]
	ld2r {v16.1d-v17.1d}, [x0]
	ld2r {v16.2d-v17.2d}, [x0]
	ld2r {v16.2s-v17.2s}, [x0]
	ld2r {v16.4h-v17.4h}, [x0]
	ld2r {v16.4s-v17.4s}, [x0]
	ld2r {v16.8b-v17.8b}, [x0]
	ld2r {v16.8h-v17.8h}, [x0]
	ld3 {v16.16b-v18.16b}, [x0]
	ld3 {v16.2d-v18.2d}, [x0]
	ld3 {v16.2s-v18.2s}, [x0]
	ld3 {v16.4h-v18.4h}, [x0]
	ld3 {v16.4s-v18.4s}, [x0]
	ld3 {v16.8b-v18.8b}, [x0]
	ld3 {v16.8h-v18.8h}, [x0]
	ld3 {v16.b-v18.b}[15], [x3]
	ld3 {v16.d-v18.d}[1], [x1]
	ld3 {v16.h-v18.h}[7], [x5]
	ld3 {v16.s-v18.s}[3], [x4]
	ld3r {v16.16b-v18.16b}, [x0]
	ld3r {v16.1d-v18.1d}, [x0]
	ld3r {v16.2d-v18.2d}, [x0]
	ld3r {v16.2s-v18.2s}, [x0]
	ld3r {v16.4h-v18.4h}, [x0]
	ld3r {v16.4s-v18.4s}, [x0]
	ld3r {v16.8b-v18.8b}, [x0]
	ld3r {v16.8h-v18.8h}, [x0]
	ld4 {v16.16b-v19.16b}, [x0]
	ld4 {v16.2d-v19.2d}, [x0]
	ld4 {v16.2s-v19.2s}, [x0]
	ld4 {v16.4h-v19.4h}, [x0]
	ld4 {v16.4s-v19.4s}, [x0]
	ld4 {v16.8b-v19.8b}, [x0]
	ld4 {v16.8h-v19.8h}, [x0]
	ld4 {v16.b-v19.b}[15], [x3]
	ld4 {v16.d-v19.d}[1], [x1]
	ld4 {v16.h-v19.h}[7], [x2]
	ld4 {v16.s-v19.s}[3], [x2]
	ld4r {v16.16b-v19.16b}, [x0]
	ld4r {v16.1d-v19.1d}, [x0]
	ld4r {v16.2d-v19.2d}, [x0]
	ld4r {v16.2s-v19.2s}, [x0]
	ld4r {v16.4h-v19.4h}, [x0]
	ld4r {v16.4s-v19.4s}, [x0]
	ld4r {v16.8b-v19.8b}, [x0]
	ld4r {v16.8h-v19.8h}, [x0]
	mla v29.16b, v31.16b, v30.16b
	mla v29.2s, v31.2s, v30.2s
	mla v31.2s, v30.2s, v29.s[3]
	mla v29.4h, v31.4h, v30.4h
	mla v31.4h, v30.4h, v7.h[7]
	mla v29.4s, v31.4s, v30.4s
	mla v31.4s, v30.4s, v29.s[3]
	mla v29.8b, v31.8b, v30.8b
	mla v29.8h, v31.8h, v30.8h
	mla v31.8h, v30.8h, v7.h[7]
	mls v29.16b, v31.16b, v30.16b
	mls v29.2s, v31.2s, v30.2s
	mls v31.2s, v30.2s, v29.s[3]
	mls v29.4h, v31.4h, v30.4h
	mls v31.4h, v30.4h, v7.h[7]
	mls v29.4s, v31.4s, v30.4s
	mls v31.4s, v30.4s, v29.s[3]
	mls v29.8b, v31.8b, v30.8b
	mls v29.8h, v31.8h, v30.8h
	mls v31.8h, v30.8h, v7.h[7]
	mul v30.16b, v31.16b, v30.16b
	mul v30.2s, v31.2s, v30.2s
	mul v30.2s, v31.2s, v30.s[3]
	mul v30.4h, v31.4h, v30.4h
	mul v7.4h, v31.4h, v7.h[7]
	mul v30.4s, v31.4s, v30.4s
	mul v30.4s, v31.4s, v30.s[3]
	mul v30.8b, v31.8b, v30.8b
	mul v30.8h, v31.8h, v30.8h
	mul v7.8h, v31.8h, v7.h[7]
	neg d31, d31
	neg v31.16b, v31.16b
	neg v31.2d, v31.2d
	neg v31.2s, v31.2s
	neg v31.4h, v31.4h
	neg v31.4s, v31.4s
	neg v31.8b, v31.8b
	neg v31.8h, v31.8h
	not v31.16b, v31.16b
	not v31.8b, v31.8b
	orn v30.16b, v31.16b, v30.16b
	orn v30.8b, v31.8b, v30.8b
	orr v30.16b, v31.16b, v31.16b
	orr v30.8b, v31.8b, v31.8b
	pmul v30.16b, v31.16b, v30.16b
	pmul v30.8b, v31.8b, v30.8b
	pmull v30.1q, v31.1d, v30.1d
	pmull v30.8h, v31.8b, v30.8b
	pmull2 v30.1q, v31.2d, v30.2d
	pmull2 v30.8h, v31.16b, v30.16b
	raddhn v30.2s, v31.2d, v30.2d
	raddhn v30.4h, v31.4s, v30.4s
	raddhn v30.8b, v31.8h, v30.8h
	raddhn2 v31.16b, v30.8h, v29.8h
	raddhn2 v31.4s, v30.2d, v29.2d
	raddhn2 v31.8h, v30.4s, v29.4s
	rax1 v30.2d, v31.2d, v30.2d
	rbit v31.16b, v31.16b
	rbit v31.8b, v31.8b
	rev16 v31.16b, v31.16b
	rev16 v31.8b, v31.8b
	rev32 v31.16b, v31.16b
	rev32 v31.4h, v31.4h
	rev32 v31.8b, v31.8b
	rev32 v31.8h, v31.8h
	rev64 v31.16b, v31.16b
	rev64 v31.2s, v31.2s
	rev64 v31.4h, v31.4h
	rev64 v31.4s, v31.4s
	rev64 v31.8b, v31.8b
	rev64 v31.8h, v31.8h
	rshrn v6.2s, v31.2d, #1
	rshrn v21.4h, v31.4s, #1
	rshrn v5.8b, v31.8h, #1
	rshrn2 v29.16b, v30.8h, #1
	rshrn2 v29.4s, v30.2d, #1
	rshrn2 v29.8h, v30.4s, #1
	rsubhn v30.2s, v31.2d, v30.2d
	rsubhn v30.4h, v31.4s, v30.4s
	rsubhn v30.8b, v31.8h, v30.8h
	rsubhn2 v31.16b, v30.8h, v29.8h
	rsubhn2 v31.4s, v30.2d, v29.2d
	rsubhn2 v31.8h, v30.4s, v29.4s
	saba v29.16b, v31.16b, v30.16b
	saba v29.2s, v31.2s, v30.2s
	saba v29.4h, v31.4h, v30.4h
	saba v29.4s, v31.4s, v30.4s
	saba v29.8b, v31.8b, v30.8b
	saba v29.8h, v31.8h, v30.8h
	sabal v29.2d, v31.2s, v30.2s
	sabal v29.4s, v31.4h, v30.4h
	sabal v29.8h, v31.8b, v30.8b
	sabal2 v29.2d, v31.4s, v30.4s
	sabal2 v29.4s, v31.8h, v30.8h
	sabal2 v29.8h, v31.16b, v30.16b
	sabd v30.16b, v31.16b, v30.16b
	sabd v30.2s, v31.2s, v30.2s
	sabd v30.4h, v31.4h, v30.4h
	sabd v30.4s, v31.4s, v30.4s
	sabd v30.8b, v31.8b, v30.8b
	sabd v30.8h, v31.8h, v30.8h
	sabdl v30.2d, v31.2s, v30.2s
	sabdl v30.4s, v31.4h, v30.4h
	sabdl v30.8h, v31.8b, v30.8b
	sabdl2 v30.2d, v31.4s, v30.4s
	sabdl2 v30.4s, v31.8h, v30.8h
	sabdl2 v30.8h, v31.16b, v30.16b
	sadalp v30.1d, v31.2s
	sadalp v30.2d, v31.4s
	sadalp v30.2s, v31.4h
	sadalp v30.4h, v31.8b
	sadalp v30.4s, v31.8h
	sadalp v30.8h, v31.16b
	saddl v30.2d, v31.2s, v30.2s
	saddl v30.4s, v31.4h, v30.4h
	saddl v30.8h, v31.8b, v30.8b
	saddl2 v30.2d, v31.4s, v30.4s
	saddl2 v30.4s, v31.8h, v30.8h
	saddl2 v30.8h, v31.16b, v30.16b
	saddlp v31.1d, v31.2s
	saddlp v31.2d, v31.4s
	saddlp v31.2s, v31.4h
	saddlp v31.4h, v31.8b
	saddlp v31.4s, v31.8h
	saddlp v31.8h, v31.16b
	saddlv d31, v31.4s
	saddlv h31, v31.16b
	saddlv h31, v31.8b
	saddlv s31, v31.4h
	saddlv s31, v31.8h
	saddw v30.2d, v31.2d, v30.2s
	saddw v30.4s, v31.4s, v30.4h
	saddw v30.8h, v31.8h, v30.8b
	saddw2 v30.2d, v31.2d, v30.4s
	saddw2 v30.4s, v31.4s, v30.8h
	saddw2 v30.8h, v31.8h, v30.16b
	scvtf d31, d31
	scvtf d30, d31, #1
	scvtf d31, w1
	scvtf h31, h31
	scvtf h30, h31, #1
	scvtf h31, w0
	scvtf h31, w1, #1
	scvtf h31, x0
	scvtf h31, x1, #1
	scvtf s31, s31
	scvtf s30, s31, #1
	scvtf v31.2d, v31.2d
	scvtf v5.2d, v31.2d, #1
	scvtf v31.2s, v31.2s
	scvtf v7.2s, v31.2s, #1
	scvtf v31.4h, v31.4h
	scvtf v21.4h, v31.4h, #1
	scvtf v31.4s, v31.4s
	scvtf v6.4s, v31.4s, #1
	scvtf v31.8h, v31.8h
	scvtf v21.8h, v31.8h, #1
	sdot v31.2s, v30.8b, v29.4b[3]
	sdot v29.2s, v31.8b, v30.8b
	sdot v29.4s, v31.16b, v30.16b
	sdot v31.4s, v30.16b, v29.4b[3]
	sha1c q29, s31, v30.4s
	sha1h s31, s31
	sha1m q29, s31, v30.4s
	sha1p q29, s31, v30.4s
	sha1su0 v29.4s, v31.4s, v30.4s
	sha1su1 v30.4s, v31.4s
	sha256h q29, q31, v30.4s
	sha256h2 q29, q31, v30.4s
	sha256su0 v30.4s, v31.4s
	sha256su1 v29.4s, v31.4s, v30.4s
	sha512h q29, q31, v30.2d
	sha512h2 q29, q31, v30.2d
	sha512su0 v30.2d, v31.2d
	sha512su1 v29.2d, v31.2d, v30.2d
	shadd v30.16b, v31.16b, v30.16b
	shadd v30.2s, v31.2s, v30.2s
	shadd v30.4h, v31.4h, v30.4h
	shadd v30.4s, v31.4s, v30.4s
	shadd v30.8b, v31.8b, v30.8b
	shadd v30.8h, v31.8h, v30.8h
	shl d19, d31, #61
	shl v31.16b, v31.16b, #7
	shl v19.2d, v31.2d, #61
	shl v31.2s, v31.2s, #31
	shl v31.4h, v31.4h, #15
	shl v31.4s, v31.4s, #31
	shl v31.8b, v31.8b, #7
	shl v31.8h, v31.8h, #15
	shll v31.4s, v31.4h, #16
	shll2 v31.4s, v31.8h, #16
	shrn v6.2s, v31.2d, #1
	shrn v21.4h, v31.4s, #1
	shrn v5.8b, v31.8h, #1
	shrn2 v29.16b, v30.8h, #1
	shrn2 v29.4s, v30.2d, #1
	shrn2 v29.8h, v30.4s, #1
	shsub v30.16b, v31.16b, v30.16b
	shsub v30.2s, v31.2s, v30.2s
	shsub v30.4h, v31.4h, v30.4h
	shsub v30.4s, v31.4s, v30.4s
	shsub v30.8b, v31.8b, v30.8b
	shsub v30.8h, v31.8h, v30.8h
	sli d19, d30, #61
	sli v31.16b, v30.16b, #7
	sli v19.2d, v30.2d, #61
	sli v31.2s, v30.2s, #31
	sli v31.4h, v30.4h, #15
	sli v31.4s, v30.4s, #31
	sli v31.8b, v30.8b, #7
	sli v31.8h, v30.8h, #15
	sm3partw1 v29.4s, v31.4s, v30.4s
	sm3partw2 v29.4s, v31.4s, v30.4s
	sm3ss1 v29.4s, v31.4s, v30.4s, v29.4s
	sm3tt1a v31.4s, v30.4s, v29.s[3]
	sm3tt1b v31.4s, v30.4s, v29.s[3]
	sm3tt2a v31.4s, v30.4s, v29.s[3]
	sm3tt2b v31.4s, v30.4s, v29.s[3]
	sm4e v30.4s, v31.4s
	sm4ekey v30.4s, v31.4s, v30.4s
	smax v30.16b, v31.16b, v30.16b
	smax v30.2s, v31.2s, v30.2s
	smax v30.4h, v31.4h, v30.4h
	smax v30.4s, v31.4s, v30.4s
	smax v30.8b, v31.8b, v30.8b
	smax v30.8h, v31.8h, v30.8h
	smaxp v30.16b, v31.16b, v30.16b
	smaxp v31.2s, v31.2s, v31.2s
	smaxp v30.4h, v31.4h, v30.4h
	smaxp v30.4s, v31.4s, v30.4s
	smaxp v30.8b, v31.8b, v30.8b
	smaxp v30.8h, v31.8h, v30.8h
	smaxv b31, v31.16b
	smaxv b31, v31.8b
	smaxv h31, v31.4h
	smaxv h31, v31.8h
	smaxv s31, v31.4s
	smin v30.16b, v31.16b, v30.16b
	smin v30.2s, v31.2s, v30.2s
	smin v30.4h, v31.4h, v30.4h
	smin v30.4s, v31.4s, v30.4s
	smin v30.8b, v31.8b, v30.8b
	smin v30.8h, v31.8h, v30.8h
	sminp v30.16b, v31.16b, v30.16b
	sminp v31.2s, v31.2s, v31.2s
	sminp v30.4h, v31.4h, v30.4h
	sminp v30.4s, v31.4s, v30.4s
	sminp v30.8b, v31.8b, v30.8b
	sminp v30.8h, v31.8h, v30.8h
	sminv b31, v31.16b
	sminv b31, v31.8b
	sminv h31, v31.4h
	sminv h31, v31.8h
	sminv s31, v31.4s
	smlal v29.2d, v31.2s, v30.2s
	smlal v31.2d, v30.2s, v29.s[3]
	smlal v29.4s, v31.4h, v30.4h
	smlal v31.4s, v30.4h, v7.h[7]
	smlal v29.8h, v31.8b, v30.8b
	smlal2 v29.2d, v31.4s, v30.4s
	smlal2 v31.2d, v30.4s, v29.s[3]
	smlal2 v29.4s, v31.8h, v30.8h
	smlal2 v31.4s, v30.8h, v7.h[7]
	smlal2 v29.8h, v31.16b, v30.16b
	smlsl v29.2d, v31.2s, v30.2s
	smlsl v31.2d, v30.2s, v29.s[3]
	smlsl v29.4s, v31.4h, v30.4h
	smlsl v31.4s, v30.4h, v7.h[7]
	smlsl v29.8h, v31.8b, v30.8b
	smlsl2 v29.2d, v31.4s, v30.4s
	smlsl2 v31.2d, v30.4s, v29.s[3]
	smlsl2 v29.4s, v31.8h, v30.8h
	smlsl2 v31.4s, v30.8h, v7.h[7]
	smlsl2 v29.8h, v31.16b, v30.16b
	smmla v29.4s, v31.16b, v30.16b
	smov w3, v31.b[15]
	smov w3, v31.h[7]
	smull v30.2d, v31.2s, v30.2s
	smull v30.2d, v31.2s, v30.s[3]
	smull v30.4s, v31.4h, v30.4h
	smull v7.4s, v31.4h, v7.h[7]
	smull v30.8h, v31.8b, v30.8b
	smull2 v30.2d, v31.4s, v30.4s
	smull2 v30.2d, v31.4s, v30.s[3]
	smull2 v30.4s, v31.8h, v30.8h
	smull2 v7.4s, v31.8h, v7.h[7]
	smull2 v30.8h, v31.16b, v30.16b
	sqabs b31, b31
	sqabs d31, d31
	sqabs h31, h31
	sqabs s31, s31
	sqabs v31.16b, v31.16b
	sqabs v31.2d, v31.2d
	sqabs v31.2s, v31.2s
	sqabs v31.4h, v31.4h
	sqabs v31.4s, v31.4s
	sqabs v31.8b, v31.8b
	sqabs v31.8h, v31.8h
	sqadd b31, b31, b30
	sqadd d30, d31, d30
	sqadd h31, h31, h30
	sqadd s30, s31, s30
	sqadd v30.16b, v31.16b, v30.16b
	sqadd v30.2d, v31.2d, v30.2d
	sqadd v30.2s, v31.2s, v30.2s
	sqadd v30.4h, v31.4h, v30.4h
	sqadd v30.4s, v31.4s, v30.4s
	sqadd v30.8b, v31.8b, v30.8b
	sqadd v30.8h, v31.8h, v30.8h
	sqdmlal d29, s31, s30
	sqdmlal d31, s30, v29.s[3]
	sqdmlal s29, h31, h30
	sqdmlal s31, h30, v7.h[7]
	sqdmlal v29.2d, v31.2s, v30.2s
	sqdmlal v31.2d, v30.2s, v29.s[3]
	sqdmlal v29.4s, v31.4h, v30.4h
	sqdmlal v31.4s, v30.4h, v7.h[7]
	sqdmlal2 v29.2d, v31.4s, v30.4s
	sqdmlal2 v31.2d, v30.4s, v29.s[3]
	sqdmlal2 v29.4s, v31.8h, v30.8h
	sqdmlal2 v31.4s, v30.8h, v7.h[7]
	sqdmlsl d29, s31, s30
	sqdmlsl d31, s30, v29.s[3]
	sqdmlsl s29, h31, h30
	sqdmlsl s31, h30, v7.h[7]
	sqdmlsl v29.2d, v31.2s, v30.2s
	sqdmlsl v31.2d, v30.2s, v29.s[3]
	sqdmlsl v29.4s, v31.4h, v30.4h
	sqdmlsl v31.4s, v30.4h, v7.h[7]
	sqdmlsl2 v29.2d, v31.4s, v30.4s
	sqdmlsl2 v31.2d, v30.4s, v29.s[3]
	sqdmlsl2 v29.4s, v31.8h, v30.8h
	sqdmlsl2 v31.4s, v30.8h, v7.h[7]
	sqdmulh h31, h31, h30
	sqdmulh h31, h31, v7.h[7]
	sqdmulh s30, s31, s30
	sqdmulh s30, s31, v30.s[3]
	sqdmulh v30.2s, v31.2s, v30.2s
	sqdmulh v30.2s, v31.2s, v30.s[3]
	sqdmulh v30.4h, v31.4h, v30.4h
	sqdmulh v7.4h, v31.4h, v7.h[7]
	sqdmulh v30.4s, v31.4s, v30.4s
	sqdmulh v30.4s, v31.4s, v30.s[3]
	sqdmulh v30.8h, v31.8h, v30.8h
	sqdmulh v7.8h, v31.8h, v7.h[7]
	sqdmull d30, s31, s30
	sqdmull d30, s31, v30.s[3]
	sqdmull s30, h31, h30
	sqdmull s31, h31, v7.h[7]
	sqdmull v30.2d, v31.2s, v30.2s
	sqdmull v30.2d, v31.2s, v30.s[3]
	sqdmull v30.4s, v31.4h, v30.4h
	sqdmull v7.4s, v31.4h, v7.h[7]
	sqdmull2 v30.2d, v31.4s, v30.4s
	sqdmull2 v30.2d, v31.4s, v30.s[3]
	sqdmull2 v30.4s, v31.8h, v30.8h
	sqdmull2 v7.4s, v31.8h, v7.h[7]
	sqneg b31, b31
	sqneg d31, d31
	sqneg h31, h31
	sqneg s31, s31
	sqneg v31.16b, v31.16b
	sqneg v31.2d, v31.2d
	sqneg v31.2s, v31.2s
	sqneg v31.4h, v31.4h
	sqneg v31.4s, v31.4s
	sqneg v31.8b, v31.8b
	sqneg v31.8h, v31.8h
	sqrdmlah h31, h30, h29
	sqrdmlah h31, h30, v7.h[7]
	sqrdmlah s29, s31, s30
	sqrdmlah s31, s30, v29.s[3]
	sqrdmlah v29.2s, v31.2s, v30.2s
	sqrdmlah v31.2s, v30.2s, v29.s[3]
	sqrdmlah v29.4h, v31.4h, v30.4h
	sqrdmlah v31.4h, v30.4h, v7.h[7]
	sqrdmlah v29.4s, v31.4s, v30.4s
	sqrdmlah v31.4s, v30.4s, v29.s[3]
	sqrdmlah v29.8h, v31.8h, v30.8h
	sqrdmlah v31.8h, v30.8h, v7.h[7]
	sqrdmlsh h31, h30, h29
	sqrdmlsh h31, h30, v7.h[7]
	sqrdmlsh s29, s31, s30
	sqrdmlsh s31, s30, v29.s[3]
	sqrdmlsh v29.2s, v31.2s, v30.2s
	sqrdmlsh v31.2s, v30.2s, v29.s[3]
	sqrdmlsh v29.4h, v31.4h, v30.4h
	sqrdmlsh v31.4h, v30.4h, v7.h[7]
	sqrdmlsh v29.4s, v31.4s, v30.4s
	sqrdmlsh v31.4s, v30.4s, v29.s[3]
	sqrdmlsh v29.8h, v31.8h, v30.8h
	sqrdmlsh v31.8h, v30.8h, v7.h[7]
	sqrdmulh h31, h31, h30
	sqrdmulh h31, h31, v7.h[7]
	sqrdmulh s30, s31, s30
	sqrdmulh s30, s31, v30.s[3]
	sqrdmulh v30.2s, v31.2s, v30.2s
	sqrdmulh v30.2s, v31.2s, v30.s[3]
	sqrdmulh v30.4h, v31.4h, v30.4h
	sqrdmulh v7.4h, v31.4h, v7.h[7]
	sqrdmulh v30.4s, v31.4s, v30.4s
	sqrdmulh v30.4s, v31.4s, v30.s[3]
	sqrdmulh v30.8h, v31.8h, v30.8h
	sqrdmulh v7.8h, v31.8h, v7.h[7]
	sqrshl b31, b31, b30
	sqrshl d30, d31, d30
	sqrshl h31, h31, h30
	sqrshl s30, s31, s30
	sqrshl v30.16b, v31.16b, v30.16b
	sqrshl v30.2d, v31.2d, v30.2d
	sqrshl v30.2s, v31.2s, v30.2s
	sqrshl v30.4h, v31.4h, v30.4h
	sqrshl v30.4s, v31.4s, v30.4s
	sqrshl v30.8b, v31.8b, v30.8b
	sqrshl v30.8h, v31.8h, v30.8h
	sqrshrn b31, h30, #1
	sqrshrn h30, s31, #1
	sqrshrn s6, d31, #1
	sqrshrn v6.2s, v31.2d, #1
	sqrshrn v21.4h, v31.4s, #1
	sqrshrn v5.8b, v31.8h, #1
	sqrshrn2 v29.16b, v30.8h, #1
	sqrshrn2 v29.4s, v30.2d, #1
	sqrshrn2 v29.8h, v30.4s, #1
	sqrshrun b31, h30, #1
	sqrshrun h30, s31, #1
	sqrshrun s6, d31, #1
	sqrshrun v6.2s, v31.2d, #1
	sqrshrun v21.4h, v31.4s, #1
	sqrshrun v5.8b, v31.8h, #1
	sqrshrun2 v29.16b, v30.8h, #1
	sqrshrun2 v29.4s, v30.2d, #1
	sqrshrun2 v29.8h, v30.4s, #1
	sqshl b30, b30, #7
	sqshl b31, b31, b30
	sqshl d19, d31, #61
	sqshl d30, d31, d30
	sqshl h31, h31, #15
	sqshl h31, h31, h30
	sqshl s31, s31, #31
	sqshl s30, s31, s30
	sqshl v31.16b, v31.16b, #7
	sqshl v30.16b, v31.16b, v30.16b
	sqshl v19.2d, v31.2d, #61
	sqshl v30.2d, v31.2d, v30.2d
	sqshl v31.2s, v31.2s, #31
	sqshl v30.2s, v31.2s, v30.2s
	sqshl v31.4h, v31.4h, #15
	sqshl v30.4h, v31.4h, v30.4h
	sqshl v31.4s, v31.4s, #31
	sqshl v30.4s, v31.4s, v30.4s
	sqshl v31.8b, v31.8b, #7
	sqshl v30.8b, v31.8b, v30.8b
	sqshl v31.8h, v31.8h, #15
	sqshl v30.8h, v31.8h, v30.8h
	sqshlu b30, b30, #7
	sqshlu d19, d31, #61
	sqshlu h31, h31, #15
	sqshlu s31, s31, #31
	sqshlu v31.16b, v31.16b, #7
	sqshlu v19.2d, v31.2d, #61
	sqshlu v31.2s, v31.2s, #31
	sqshlu v31.4h, v31.4h, #15
	sqshlu v31.4s, v31.4s, #31
	sqshlu v31.8b, v31.8b, #7
	sqshlu v31.8h, v31.8h, #15
	sqshrn b31, h30, #1
	sqshrn h30, s31, #1
	sqshrn s6, d31, #1
	sqshrn v6.2s, v31.2d, #1
	sqshrn v21.4h, v31.4s, #1
	sqshrn v5.8b, v31.8h, #1
	sqshrn2 v29.16b, v30.8h, #1
	sqshrn2 v29.4s, v30.2d, #1
	sqshrn2 v29.8h, v30.4s, #1
	sqshrun b31, h30, #1
	sqshrun h30, s31, #1
	sqshrun s6, d31, #1
	sqshrun v6.2s, v31.2d, #1
	sqshrun v21.4h, v31.4s, #1
	sqshrun v5.8b, v31.8h, #1
	sqshrun2 v29.16b, v30.8h, #1
	sqshrun2 v29.4s, v30.2d, #1
	sqshrun2 v29.8h, v30.4s, #1
	sqsub b31, b31, b30
	sqsub d30, d31, d30
	sqsub h31, h31, h30
	sqsub s30, s31, s30
	sqsub v30.16b, v31.16b, v30.16b
	sqsub v30.2d, v31.2d, v30.2d
	sqsub v30.2s, v31.2s, v30.2s
	sqsub v30.4h, v31.4h, v30.4h
	sqsub v30.4s, v31.4s, v30.4s
	sqsub v30.8b, v31.8b, v30.8b
	sqsub v30.8h, v31.8h, v30.8h
	sqxtn b31, h31
	sqxtn h31, s31
	sqxtn s31, d31
	sqxtn v31.2s, v31.2d
	sqxtn v31.4h, v31.4s
	sqxtn v31.8b, v31.8h
	sqxtn2 v31.16b, v30.8h
	sqxtn2 v31.4s, v30.2d
	sqxtn2 v31.8h, v30.4s
	sqxtun b31, h31
	sqxtun h31, s31
	sqxtun s31, d31
	sqxtun v31.2s, v31.2d
	sqxtun v31.4h, v31.4s
	sqxtun v31.8b, v31.8h
	sqxtun2 v31.16b, v30.8h
	sqxtun2 v31.4s, v30.2d
	sqxtun2 v31.8h, v30.4s
	srhadd v30.16b, v31.16b, v30.16b
	srhadd v30.2s, v31.2s, v30.2s
	srhadd v30.4h, v31.4h, v30.4h
	srhadd v30.4s, v31.4s, v30.4s
	srhadd v30.8b, v31.8b, v30.8b
	srhadd v30.8h, v31.8h, v30.8h
	sri d4, d30, #1
	sri v5.16b, v30.16b, #1
	sri v4.2d, v30.2d, #1
	sri v7.2s, v30.2s, #1
	sri v21.4h, v30.4h, #1
	sri v7.4s, v30.4s, #1
	sri v5.8b, v30.8b, #1
	sri v21.8h, v30.8h, #1
	srshl d30, d31, d30
	srshl v30.16b, v31.16b, v30.16b
	srshl v30.2d, v31.2d, v30.2d
	srshl v30.2s, v31.2s, v30.2s
	srshl v30.4h, v31.4h, v30.4h
	srshl v30.4s, v31.4s, v30.4s
	srshl v30.8b, v31.8b, v30.8b
	srshl v30.8h, v31.8h, v30.8h
	srshr d4, d31, #1
	srshr v5.16b, v31.16b, #1
	srshr v4.2d, v31.2d, #1
	srshr v6.2s, v31.2s, #1
	srshr v21.4h, v31.4h, #1
	srshr v6.4s, v31.4s, #1
	srshr v5.8b, v31.8b, #1
	srshr v21.8h, v31.8h, #1
	srsra d4, d30, #1
	srsra v5.16b, v30.16b, #1
	srsra v4.2d, v30.2d, #1
	srsra v7.2s, v30.2s, #1
	srsra v21.4h, v30.4h, #1
	srsra v7.4s, v30.4s, #1
	srsra v5.8b, v30.8b, #1
	srsra v21.8h, v30.8h, #1
	sshl d30, d31, d30
	sshl v30.16b, v31.16b, v30.16b
	sshl v30.2d, v31.2d, v30.2d
	sshl v30.2s, v31.2s, v30.2s
	sshl v30.4h, v31.4h, v30.4h
	sshl v30.4s, v31.4s, v30.4s
	sshl v30.8b, v31.8b, v30.8b
	sshl v30.8h, v31.8h, v30.8h
	sshll v31.2d, v31.2s, #31
	sshll v31.4s, v31.4h, #15
	sshll v31.8h, v31.8b, #7
	sshll2 v31.2d, v31.4s, #31
	sshll2 v31.4s, v31.8h, #15
	sshll2 v31.8h, v31.16b, #7
	sshr d4, d31, #1
	sshr v5.16b, v31.16b, #1
	sshr v4.2d, v31.2d, #1
	sshr v6.2s, v31.2s, #1
	sshr v21.4h, v31.4h, #1
	sshr v6.4s, v31.4s, #1
	sshr v5.8b, v31.8b, #1
	sshr v21.8h, v31.8h, #1
	ssra d4, d30, #1
	ssra v5.16b, v30.16b, #1
	ssra v4.2d, v30.2d, #1
	ssra v7.2s, v30.2s, #1
	ssra v21.4h, v30.4h, #1
	ssra v7.4s, v30.4s, #1
	ssra v5.8b, v30.8b, #1
	ssra v21.8h, v30.8h, #1
	ssubl v30.2d, v31.2s, v30.2s
	ssubl v30.4s, v31.4h, v30.4h
	ssubl v30.8h, v31.8b, v30.8b
	ssubl2 v30.2d, v31.4s, v30.4s
	ssubl2 v30.4s, v31.8h, v30.8h
	ssubl2 v30.8h, v31.16b, v30.16b
	ssubw v30.2d, v31.2d, v30.2s
	ssubw v30.4s, v31.4s, v30.4h
	ssubw v30.8h, v31.8h, v30.8b
	ssubw2 v30.2d, v31.2d, v30.4s
	ssubw2 v30.4s, v31.4s, v30.8h
	ssubw2 v30.8h, v31.8h, v30.16b
	st1 {v31.b}[15], [x1]
	st1 {v31.d}[1], [x1]
	st1 {v31.h}[7], [x1]
	st1 {v31.s}[3], [x1]
	st2 {v16.16b-v17.16b}, [x1]
	st2 {v16.2d-v17.2d}, [x1]
	st2 {v16.2s-v17.2s}, [x1]
	st2 {v16.4h-v17.4h}, [x1]
	st2 {v16.4s-v17.4s}, [x1]
	st2 {v16.8b-v17.8b}, [x1]
	st2 {v16.8h-v17.8h}, [x1]
	st2 {v16.b-v17.b}[15], [x0]
	st2 {v16.d-v17.d}[1], [x1]
	st2 {v16.h-v17.h}[7], [x0]
	st2 {v16.s-v17.s}[3], [x0]
	st3 {v16.16b-v18.16b}, [x1]
	st3 {v16.2d-v18.2d}, [x1]
	st3 {v16.2s-v18.2s}, [x1]
	st3 {v16.4h-v18.4h}, [x1]
	st3 {v16.4s-v18.4s}, [x1]
	st3 {v16.8b-v18.8b}, [x1]
	st3 {v16.8h-v18.8h}, [x1]
	st3 {v16.b-v18.b}[15], [x0]
	st3 {v16.d-v18.d}[1], [x1]
	st3 {v16.h-v18.h}[7], [x0]
	st3 {v16.s-v18.s}[3], [x1]
	st4 {v16.16b-v19.16b}, [x1]
	st4 {v16.2d-v19.2d}, [x1]
	st4 {v16.2s-v19.2s}, [x1]
	st4 {v16.4h-v19.4h}, [x1]
	st4 {v16.4s-v19.4s}, [x1]
	st4 {v16.8b-v19.8b}, [x1]
	st4 {v16.8h-v19.8h}, [x1]
	st4 {v16.b-v19.b}[15], [x0]
	st4 {v16.d-v19.d}[1], [x1]
	st4 {v16.h-v19.h}[7], [x0]
	st4 {v16.s-v19.s}[3], [x1]
	sub d30, d31, d30
	sub v30.16b, v31.16b, v30.16b
	sub v30.2d, v31.2d, v30.2d
	sub v30.2s, v31.2s, v30.2s
	sub v30.4h, v31.4h, v30.4h
	sub v30.4s, v31.4s, v30.4s
	sub v30.8b, v31.8b, v30.8b
	sub v30.8h, v31.8h, v30.8h
	subhn v30.2s, v31.2d, v30.2d
	subhn v30.4h, v31.4s, v30.4s
	subhn v30.8b, v31.8h, v30.8h
	subhn2 v31.16b, v30.8h, v29.8h
	subhn2 v31.4s, v30.2d, v29.2d
	subhn2 v31.8h, v30.4s, v29.4s
	sudot v31.2s, v30.8b, v29.4b[3]
	sudot v31.4s, v30.16b, v29.4b[3]
	suqadd b31, b30
	suqadd d30, d31
	suqadd h31, h30
	suqadd s30, s31
	suqadd v30.16b, v31.16b
	suqadd v30.2d, v31.2d
	suqadd v30.2s, v31.2s
	suqadd v30.4h, v31.4h
	suqadd v30.4s, v31.4s
	suqadd v30.8b, v31.8b
	suqadd v30.8h, v31.8h
	tbl v19.16b, {v16.16b-v19.16b}, v31.16b
	tbl v30.16b, {v31.16b}, v30.16b
	tbl v19.8b, {v16.16b-v19.16b}, v31.8b
	tbl v31.8b, {v31.16b}, v30.8b
	tbx v31.16b, {v16.16b-v19.16b}, v30.16b
	tbx v29.16b, {v31.16b}, v30.16b
	tbx v31.8b, {v16.16b-v19.16b}, v30.8b
	tbx v29.8b, {v31.16b}, v30.8b
	trn1 v30.16b, v31.16b, v30.16b
	trn1 v30.2d, v31.2d, v30.2d
	trn1 v30.2s, v31.2s, v30.2s
	trn1 v30.4h, v31.4h, v30.4h
	trn1 v30.4s, v31.4s, v30.4s
	trn1 v30.8b, v31.8b, v30.8b
	trn1 v30.8h, v31.8h, v30.8h
	trn2 v30.16b, v31.16b, v30.16b
	trn2 v30.2d, v31.2d, v30.2d
	trn2 v30.2s, v31.2s, v30.2s
	trn2 v30.4h, v31.4h, v30.4h
	trn2 v30.4s, v31.4s, v30.4s
	trn2 v30.8b, v31.8b, v30.8b
	trn2 v30.8h, v31.8h, v30.8h
	uaba v29.16b, v31.16b, v30.16b
	uaba v29.2s, v31.2s, v30.2s
	uaba v29.4h, v31.4h, v30.4h
	uaba v29.4s, v31.4s, v30.4s
	uaba v29.8b, v31.8b, v30.8b
	uaba v29.8h, v31.8h, v30.8h
	uabal v29.2d, v31.2s, v30.2s
	uabal v29.4s, v31.4h, v30.4h
	uabal v29.8h, v31.8b, v30.8b
	uabal2 v29.2d, v31.4s, v30.4s
	uabal2 v29.4s, v31.8h, v30.8h
	uabal2 v29.8h, v31.16b, v30.16b
	uabd v30.16b, v31.16b, v30.16b
	uabd v30.2s, v31.2s, v30.2s
	uabd v30.4h, v31.4h, v30.4h
	uabd v30.4s, v31.4s, v30.4s
	uabd v30.8b, v31.8b, v30.8b
	uabd v30.8h, v31.8h, v30.8h
	uabdl v30.2d, v31.2s, v30.2s
	uabdl v30.4s, v31.4h, v30.4h
	uabdl v30.8h, v31.8b, v30.8b
	uabdl2 v30.2d, v31.4s, v30.4s
	uabdl2 v30.4s, v31.8h, v30.8h
	uabdl2 v30.8h, v31.16b, v30.16b
	uadalp v30.1d, v31.2s
	uadalp v30.2d, v31.4s
	uadalp v30.2s, v31.4h
	uadalp v30.4h, v31.8b
	uadalp v30.4s, v31.8h
	uadalp v30.8h, v31.16b
	uaddl v30.2d, v31.2s, v30.2s
	uaddl v30.4s, v31.4h, v30.4h
	uaddl v30.8h, v31.8b, v30.8b
	uaddl2 v30.2d, v31.4s, v30.4s
	uaddl2 v30.4s, v31.8h, v30.8h
	uaddl2 v30.8h, v31.16b, v30.16b
	uaddlp v31.1d, v31.2s
	uaddlp v31.2d, v31.4s
	uaddlp v31.2s, v31.4h
	uaddlp v31.4h, v31.8b
	uaddlp v31.4s, v31.8h
	uaddlp v31.8h, v31.16b
	uaddlv d31, v31.4s
	uaddlv h31, v31.16b
	uaddlv h31, v31.8b
	uaddlv s31, v31.4h
	uaddlv s31, v31.8h
	uaddw v30.2d, v31.2d, v30.2s
	uaddw v30.4s, v31.4s, v30.4h
	uaddw v30.8h, v31.8h, v30.8b
	uaddw2 v30.2d, v31.2d, v30.4s
	uaddw2 v30.4s, v31.4s, v30.8h
	uaddw2 v30.8h, v31.8h, v30.16b
	ucvtf d31, d31
	ucvtf d30, d31, #1
	ucvtf h31, h31
	ucvtf h30, h31, #1
	ucvtf h31, w0
	ucvtf h31, w1, #1
	ucvtf h31, x0
	ucvtf h31, x1, #1
	ucvtf s31, s31
	ucvtf s30, s31, #1
	ucvtf v31.2d, v31.2d
	ucvtf v5.2d, v31.2d, #1
	ucvtf v31.2s, v31.2s
	ucvtf v7.2s, v31.2s, #1
	ucvtf v31.4h, v31.4h
	ucvtf v21.4h, v31.4h, #1
	ucvtf v31.4s, v31.4s
	ucvtf v6.4s, v31.4s, #1
	ucvtf v31.8h, v31.8h
	ucvtf v21.8h, v31.8h, #1
	udot v31.2s, v30.8b, v29.4b[3]
	udot v29.2s, v31.8b, v30.8b
	udot v29.4s, v31.16b, v30.16b
	udot v31.4s, v30.16b, v29.4b[3]
	uhadd v30.16b, v31.16b, v30.16b
	uhadd v30.2s, v31.2s, v30.2s
	uhadd v30.4h, v31.4h, v30.4h
	uhadd v30.4s, v31.4s, v30.4s
	uhadd v30.8b, v31.8b, v30.8b
	uhadd v30.8h, v31.8h, v30.8h
	uhsub v30.16b, v31.16b, v30.16b
	uhsub v30.2s, v31.2s, v30.2s
	uhsub v30.4h, v31.4h, v30.4h
	uhsub v30.4s, v31.4s, v30.4s
	uhsub v30.8b, v31.8b, v30.8b
	uhsub v30.8h, v31.8h, v30.8h
	umax v30.16b, v31.16b, v30.16b
	umax v30.2s, v31.2s, v30.2s
	umax v30.4h, v31.4h, v30.4h
	umax v30.4s, v31.4s, v30.4s
	umax v30.8b, v31.8b, v30.8b
	umax v30.8h, v31.8h, v30.8h
	umaxp v30.16b, v31.16b, v30.16b
	umaxp v31.2s, v31.2s, v31.2s
	umaxp v30.4h, v31.4h, v30.4h
	umaxp v30.4s, v31.4s, v30.4s
	umaxp v30.8b, v31.8b, v30.8b
	umaxp v30.8h, v31.8h, v30.8h
	umaxv b31, v31.16b
	umaxv b31, v31.8b
	umaxv h31, v31.4h
	umaxv h31, v31.8h
	umaxv s31, v31.4s
	umin v30.16b, v31.16b, v30.16b
	umin v30.2s, v31.2s, v30.2s
	umin v30.4h, v31.4h, v30.4h
	umin v30.4s, v31.4s, v30.4s
	umin v30.8b, v31.8b, v30.8b
	umin v30.8h, v31.8h, v30.8h
	uminp v30.16b, v31.16b, v30.16b
	uminp v31.2s, v31.2s, v31.2s
	uminp v30.4h, v31.4h, v30.4h
	uminp v30.4s, v31.4s, v30.4s
	uminp v30.8b, v31.8b, v30.8b
	uminp v30.8h, v31.8h, v30.8h
	uminv b31, v31.16b
	uminv b31, v31.8b
	uminv h31, v31.4h
	uminv h31, v31.8h
	uminv s31, v31.4s
	umlal v29.2d, v31.2s, v30.2s
	umlal v31.2d, v30.2s, v29.s[3]
	umlal v29.4s, v31.4h, v30.4h
	umlal v31.4s, v30.4h, v7.h[7]
	umlal v29.8h, v31.8b, v30.8b
	umlal2 v29.2d, v31.4s, v30.4s
	umlal2 v31.2d, v30.4s, v29.s[3]
	umlal2 v29.4s, v31.8h, v30.8h
	umlal2 v31.4s, v30.8h, v7.h[7]
	umlal2 v29.8h, v31.16b, v30.16b
	umlsl v29.2d, v31.2s, v30.2s
	umlsl v31.2d, v30.2s, v29.s[3]
	umlsl v29.4s, v31.4h, v30.4h
	umlsl v31.4s, v30.4h, v7.h[7]
	umlsl v29.8h, v31.8b, v30.8b
	umlsl2 v29.2d, v31.4s, v30.4s
	umlsl2 v31.2d, v30.4s, v29.s[3]
	umlsl2 v29.4s, v31.8h, v30.8h
	umlsl2 v31.4s, v30.8h, v7.h[7]
	umlsl2 v29.8h, v31.16b, v30.16b
	ummla v29.4s, v31.16b, v30.16b
	umov w3, v31.b[15]
	umov w3, v31.h[7]
	umov w1, v31.s[3]
	umov x3, v31.d[1]
	umull v30.2d, v31.2s, v30.2s
	umull v30.2d, v31.2s, v30.s[3]
	umull v30.4s, v31.4h, v30.4h
	umull v7.4s, v31.4h, v7.h[7]
	umull v30.8h, v31.8b, v30.8b
	umull2 v30.2d, v31.4s, v30.4s
	umull2 v30.2d, v31.4s, v30.s[3]
	umull2 v30.4s, v31.8h, v30.8h
	umull2 v7.4s, v31.8h, v7.h[7]
	umull2 v30.8h, v31.16b, v30.16b
	uqadd b31, b31, b30
	uqadd d30, d31, d30
	uqadd h31, h31, h30
	uqadd s30, s31, s30
	uqadd v30.16b, v31.16b, v30.16b
	uqadd v30.2d, v31.2d, v30.2d
	uqadd v30.2s, v31.2s, v30.2s
	uqadd v30.4h, v31.4h, v30.4h
	uqadd v30.4s, v31.4s, v30.4s
	uqadd v30.8b, v31.8b, v30.8b
	uqadd v30.8h, v31.8h, v30.8h
	uqrshl b31, b31, b30
	uqrshl d30, d31, d30
	uqrshl h31, h31, h30
	uqrshl s30, s31, s30
	uqrshl v30.16b, v31.16b, v30.16b
	uqrshl v30.2d, v31.2d, v30.2d
	uqrshl v30.2s, v31.2s, v30.2s
	uqrshl v30.4h, v31.4h, v30.4h
	uqrshl v30.4s, v31.4s, v30.4s
	uqrshl v30.8b, v31.8b, v30.8b
	uqrshl v30.8h, v31.8h, v30.8h
	uqrshrn b31, h30, #1
	uqrshrn h30, s31, #1
	uqrshrn s6, d31, #1
	uqrshrn v6.2s, v31.2d, #1
	uqrshrn v21.4h, v31.4s, #1
	uqrshrn v5.8b, v31.8h, #1
	uqrshrn2 v29.16b, v30.8h, #1
	uqrshrn2 v29.4s, v30.2d, #1
	uqrshrn2 v29.8h, v30.4s, #1
	uqshl b30, b30, #7
	uqshl b31, b31, b30
	uqshl d19, d31, #61
	uqshl d30, d31, d30
	uqshl h31, h31, #15
	uqshl h31, h31, h30
	uqshl s31, s31, #31
	uqshl s30, s31, s30
	uqshl v31.16b, v31.16b, #7
	uqshl v30.16b, v31.16b, v30.16b
	uqshl v19.2d, v31.2d, #61
	uqshl v30.2d, v31.2d, v30.2d
	uqshl v31.2s, v31.2s, #31
	uqshl v30.2s, v31.2s, v30.2s
	uqshl v31.4h, v31.4h, #15
	uqshl v30.4h, v31.4h, v30.4h
	uqshl v31.4s, v31.4s, #31
	uqshl v30.4s, v31.4s, v30.4s
	uqshl v31.8b, v31.8b, #7
	uqshl v30.8b, v31.8b, v30.8b
	uqshl v31.8h, v31.8h, #15
	uqshl v30.8h, v31.8h, v30.8h
	uqshrn b31, h30, #1
	uqshrn h30, s31, #1
	uqshrn s6, d31, #1
	uqshrn v6.2s, v31.2d, #1
	uqshrn v21.4h, v31.4s, #1
	uqshrn v5.8b, v31.8h, #1
	uqshrn2 v29.16b, v30.8h, #1
	uqshrn2 v29.4s, v30.2d, #1
	uqshrn2 v29.8h, v30.4s, #1
	uqsub b31, b31, b30
	uqsub d30, d31, d30
	uqsub h31, h31, h30
	uqsub s30, s31, s30
	uqsub v30.16b, v31.16b, v30.16b
	uqsub v30.2d, v31.2d, v30.2d
	uqsub v30.2s, v31.2s, v30.2s
	uqsub v30.4h, v31.4h, v30.4h
	uqsub v30.4s, v31.4s, v30.4s
	uqsub v30.8b, v31.8b, v30.8b
	uqsub v30.8h, v31.8h, v30.8h
	uqxtn b31, h31
	uqxtn h31, s31
	uqxtn s31, d31
	uqxtn v31.2s, v31.2d
	uqxtn v31.4h, v31.4s
	uqxtn v31.8b, v31.8h
	uqxtn2 v31.16b, v30.8h
	uqxtn2 v31.4s, v30.2d
	uqxtn2 v31.8h, v30.4s
	urecpe v31.2s, v31.2s
	urecpe v31.4s, v31.4s
	urhadd v30.16b, v31.16b, v30.16b
	urhadd v30.2s, v31.2s, v30.2s
	urhadd v30.4h, v31.4h, v30.4h
	urhadd v30.4s, v31.4s, v30.4s
	urhadd v30.8b, v31.8b, v30.8b
	urhadd v30.8h, v31.8h, v30.8h
	urshl d30, d31, d30
	urshl v30.16b, v31.16b, v30.16b
	urshl v30.2d, v31.2d, v30.2d
	urshl v30.2s, v31.2s, v30.2s
	urshl v30.4h, v31.4h, v30.4h
	urshl v30.4s, v31.4s, v30.4s
	urshl v30.8b, v31.8b, v30.8b
	urshl v30.8h, v31.8h, v30.8h
	urshr d4, d31, #1
	urshr v5.16b, v31.16b, #1
	urshr v4.2d, v31.2d, #1
	urshr v6.2s, v31.2s, #1
	urshr v21.4h, v31.4h, #1
	urshr v6.4s, v31.4s, #1
	urshr v5.8b, v31.8b, #1
	urshr v21.8h, v31.8h, #1
	ursqrte v31.2s, v31.2s
	ursqrte v31.4s, v31.4s
	ursra d4, d30, #1
	ursra v5.16b, v30.16b, #1
	ursra v4.2d, v30.2d, #1
	ursra v7.2s, v30.2s, #1
	ursra v21.4h, v30.4h, #1
	ursra v7.4s, v30.4s, #1
	ursra v5.8b, v30.8b, #1
	ursra v21.8h, v30.8h, #1
	usdot v31.2s, v30.8b, v29.4b[3]
	usdot v29.2s, v31.8b, v30.8b
	usdot v29.4s, v31.16b, v30.16b
	usdot v31.4s, v30.16b, v29.4b[3]
	ushl d30, d31, d30
	ushl v30.16b, v31.16b, v30.16b
	ushl v30.2d, v31.2d, v30.2d
	ushl v30.2s, v31.2s, v30.2s
	ushl v30.4h, v31.4h, v30.4h
	ushl v30.4s, v31.4s, v30.4s
	ushl v30.8b, v31.8b, v30.8b
	ushl v30.8h, v31.8h, v30.8h
	ushll v31.2d, v31.2s, #31
	ushll v31.4s, v31.4h, #15
	ushll v31.8h, v31.8b, #7
	ushll2 v31.2d, v31.4s, #31
	ushll2 v31.4s, v31.8h, #15
	ushll2 v31.8h, v31.16b, #7
	ushr d4, d31, #1
	ushr v5.16b, v31.16b, #1
	ushr v4.2d, v31.2d, #1
	ushr v6.2s, v31.2s, #1
	ushr v21.4h, v31.4h, #1
	ushr v6.4s, v31.4s, #1
	ushr v5.8b, v31.8b, #1
	ushr v21.8h, v31.8h, #1
	usmmla v29.4s, v31.16b, v30.16b
	usqadd b31, b30
	usqadd d30, d31
	usqadd h31, h30
	usqadd s30, s31
	usqadd v30.16b, v31.16b
	usqadd v30.2d, v31.2d
	usqadd v30.2s, v31.2s
	usqadd v30.4h, v31.4h
	usqadd v30.4s, v31.4s
	usqadd v30.8b, v31.8b
	usqadd v30.8h, v31.8h
	usra d4, d30, #1
	usra v5.16b, v30.16b, #1
	usra v4.2d, v30.2d, #1
	usra v7.2s, v30.2s, #1
	usra v21.4h, v30.4h, #1
	usra v7.4s, v30.4s, #1
	usra v5.8b, v30.8b, #1
	usra v21.8h, v30.8h, #1
	usubl v30.2d, v31.2s, v30.2s
	usubl v30.4s, v31.4h, v30.4h
	usubl v30.8h, v31.8b, v30.8b
	usubl2 v30.2d, v31.4s, v30.4s
	usubl2 v30.4s, v31.8h, v30.8h
	usubl2 v30.8h, v31.16b, v30.16b
	usubw v30.2d, v31.2d, v30.2s
	usubw v30.4s, v31.4s, v30.4h
	usubw v30.8h, v31.8h, v30.8b
	usubw2 v30.2d, v31.2d, v30.4s
	usubw2 v30.4s, v31.4s, v30.8h
	usubw2 v30.8h, v31.8h, v30.16b
	uzp1 v30.16b, v31.16b, v30.16b
	uzp1 v30.2d, v31.2d, v30.2d
	uzp1 v30.2s, v31.2s, v30.2s
	uzp1 v30.4h, v31.4h, v30.4h
	uzp1 v30.4s, v31.4s, v30.4s
	uzp1 v30.8b, v31.8b, v30.8b
	uzp1 v30.8h, v31.8h, v30.8h
	uzp2 v30.16b, v31.16b, v30.16b
	uzp2 v30.2d, v31.2d, v30.2d
	uzp2 v30.2s, v31.2s, v30.2s
	uzp2 v30.4h, v31.4h, v30.4h
	uzp2 v30.4s, v31.4s, v30.4s
	uzp2 v30.8b, v31.8b, v30.8b
	uzp2 v30.8h, v31.8h, v30.8h
	xar v19.2d, v31.2d, v30.2d, #61
	xtn v31.2s, v31.2d
	xtn v31.4h, v31.4s
	xtn v31.8b, v31.8h
	xtn2 v31.16b, v30.8h
	xtn2 v31.4s, v30.2d
	xtn2 v31.8h, v30.4s
	zip1 v30.16b, v31.16b, v30.16b
	zip1 v30.2d, v31.2d, v30.2d
	zip1 v30.2s, v31.2s, v30.2s
	zip1 v30.4h, v31.4h, v30.4h
	zip1 v30.4s, v31.4s, v30.4s
	zip1 v30.8b, v31.8b, v30.8b
	zip1 v30.8h, v31.8h, v30.8h
	zip2 v30.16b, v31.16b, v30.16b
	zip2 v30.2d, v31.2d, v30.2d
	zip2 v30.2s, v31.2s, v30.2s
	zip2 v30.4h, v31.4h, v30.4h
	zip2 v30.4s, v31.4s, v30.4s
	zip2 v30.8b, v31.8b, v30.8b
	zip2 v30.8h, v31.8h, v30.8h
	// the upper half of a vector register, to and from an x register
	fmov v3.d[1], x7
	fmov x9, v31.d[1]
