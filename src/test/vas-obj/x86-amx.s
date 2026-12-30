# AMX: the tiles' configuration, loads, stores, dot products and rows (libyuv)
	ldtilecfg (%rax)
	ldtilecfg -64(%rsp)
	ldtilecfg 64(%r12,%r9,4)
	sttilecfg 64(%rsp)
	sttilecfg (%r13)
	tilerelease
	tilezero %tmm0
	tilezero %tmm7
	tileloadd (%rax,%rbx,2), %tmm1
	tileloadd (%rax), %tmm2
	tileloadd 16(%r8,%r9), %tmm3
	tileloaddt1 (%r13,%r14,8), %tmm4
	tilestored %tmm5, 64(%rsi,%rdi)
	tilestored %tmm5, (%rsi)
	tdpbssd %tmm1, %tmm2, %tmm3
	tdpbsud %tmm1, %tmm2, %tmm3
	tdpbusd %tmm4, %tmm5, %tmm6
	tdpbuud %tmm7, %tmm0, %tmm1
	tdpbf16ps %tmm1, %tmm2, %tmm3
	tdpfp16ps %tmm1, %tmm2, %tmm3
	tcmmimfp16ps %tmm1, %tmm2, %tmm3
	tcmmrlfp16ps %tmm1, %tmm2, %tmm3
	tilemovrow %eax, %tmm1, %zmm17
	tilemovrow %r11d, %tmm7, %zmm2
	tilemovrow $3, %tmm1, %zmm17
	tilemovrow $15, %tmm6, %zmm9
