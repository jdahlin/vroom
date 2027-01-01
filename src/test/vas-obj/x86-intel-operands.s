# Intel syntax: "size ptr" as the width of the instruction, addresses in more than one pair of brackets, x87's
# fsub and fdiv, whose names AT&T syntax swaps; then the AT&T forms they share
	.intel_syntax noprefix
	.text
	and ecx, 1&2+3
	mov eax, [rbp + 1 + 1<<1]
	mov eax, 8>>1+1
	mov eax, 9-4&2
	mov eax, 1|1^1
	mov eax, 1<<2&12>>1
	.long 1+1<<1&4
	mov ecx, [rax][rbx*4]
	mov ecx, [rax][4]
	mov ecx, [4][rax]
	mov ecx, 8[rax + rbx]
	mov ecx, -8[rbp]
	mov ecx, [rax + 4][rcx*8]
	mov ecx, fs:[rax][rbx]
	mov ecx, fs:8[rax]
	lea rcx, foo[rip + 4]
	mov rax, qword ptr [rip + foo@GOTPCREL]
	call foo@PLT
	fld dword ptr [rax]
	fld qword ptr [rax]
	fld tbyte ptr [rax]
	fst dword ptr [rax]
	fstp dword ptr [rax]
	fstp xword ptr [rax]
	fild word ptr [rax]
	fild dword ptr [rax]
	fild qword ptr [rax]
	fist word ptr [rax]
	fistp qword ptr [rax]
	fisttp dword ptr [rax]
	fadd dword ptr [rax]
	fsubr qword ptr [rax]
	fidivr word ptr [rax]
	ficomp dword ptr [rax]
	fbstp tbyte ptr [rax]
	fldcw word ptr [rax]
	fldenv [rax]
	fadd st, st(3)
	fadd st(3), st
	fsub st, st(3)
	fsub st(3), st
	fsubr st(3), st
	fdiv st(3), st
	fdivr st(3), st
	fsubp
	fsubrp
	fdivp
	fdivrp
	fsubp st(3), st
	fsubrp st(3), st
	fdivp st(3), st
	fdivrp st(3), st
	faddp st(3), st
	fsubp st(3)
	fcomi st, st(2)
	fxch st(2)
	ffree st(2)
	fucomp st(2)
	cvtsi2sd xmm0, dword ptr [rax]
	cvtsi2sd xmm0, qword ptr [rax]
	cvtsi2ss xmm0, qword ptr [rax]
	vcvtsi2sd xmm0, xmm1, qword ptr [rax]
	cvttsd2si eax, qword ptr [rax]
	cvtss2si rax, dword ptr [rax]
	vcvtpd2ps xmm0, xmmword ptr [rax]
	vcvtpd2ps xmm0, ymmword ptr [rax]
	vcvtpd2dq xmm0, ymmword ptr [rax]
	vcvttpd2dq xmm0, ymmword ptr [rax]
	vcvtps2pd ymm0, xmmword ptr [rax]
	vpmovzxbd ymm0, qword ptr [rax]
	vbroadcasti128 ymm0, xmmword ptr [rax]
	vpslld ymm0, ymm1, xmmword ptr [rax]
	vinsertps xmm0, xmm1, dword ptr [rax], 1
	movlps xmm0, qword ptr [rax]
	movddup xmm0, qword ptr [rax]
	pextrb byte ptr [rax], xmm0, 1
	punpcklbw mm0, dword ptr [rax]
	paddb mm0, mmword ptr [rax]
	clflush byte ptr [rax]
	cmpxchg8b qword ptr [rax]
	cmpxchg16b xmmword ptr [rax]
	fxsave [rax]
	sete byte ptr [rax]
	nop word ptr [rax]
	nop dword ptr [rax + rax]
	lsl eax, word ptr [rax]
	crc32 eax, byte ptr [rax]
	crc32 rax, qword ptr [rax]
	shl dword ptr [rax], cl
	bts dword ptr [rax], 3
	push qword ptr [rax]
	push word ptr [rax]
	jmp qword ptr [rax]
	call [rax]
	movsd dword ptr es:[rdi], dword ptr [rsi]
	stosd dword ptr es:[rdi], eax
	movsb byte ptr es:[rdi], byte ptr gs:[rsi]
	movsd xmm0, qword ptr [rax]
	cdqe
	cwde
	cbw
	cwd
	movshdup xmm0, xmmword ptr [rax]
	movsldup xmm1, xmm2
	vmovshdup ymm0, ymmword ptr [rax]
	vmovsldup xmm1, xmm2
	vmovddup ymm1, ymm2
	lgdt fword ptr [rax]
	sidt fword ptr [rax]
	vpmaxsd zmm1, zmm2, dword ptr [rbx]{1to16}
	vpminsd zmm1, zmm2, dword ptr [rbx]{1to16}
	vpunpckhdq zmm1, zmm2, dword ptr [rbx]{1to16}
	vpunpckldq zmm1, zmm2, dword ptr [rbx]{1to16}
	vpackssdw zmm1, zmm2, dword ptr [rbx]{1to16}
	vpackusdw zmm1, zmm2, dword ptr [rbx]{1to16}
	vpdpbusd zmm1, zmm2, dword ptr [rbx]{1to16}
	vpcmpd k1, zmm2, dword ptr [rbx]{1to16}, 1
	vpcmpltq k1, zmm2, qword ptr [rbx]{1to8}
	vaddpd zmm1, zmm2, [rbx]{1to8}
	mov ecx, [(rax)]
	xor [rsi + 2*8 + (rbx)], eax
	mov ecx, [(rax + rbx*4) + 8]
	mov ecx, [((rax)) - 8]
	mov ecx, [rax + (4 + 4)*2]
	mov ecx, [rax + (foo + 4)]
	mov ecx, ["rax" + rbx]
	mov ecx, foo@GOTPCREL + 4[rip]
	mov ecx, foo@GOTPCREL[rip]
	jne qword ptr foo
	jne [foo]
	loop byte ptr foo
	jmp qword ptr foo
	.att_syntax
	faddp %st(3), %st
	fmulp %st(1), %st
	fsubp %st(3), %st
	fsubrp %st(3), %st
	fdivp %st(3), %st
	fdivrp %st, %st(3)
	fsubp %st(3)
	fsubr %st(3)
	fcomp %st(3)
	fists (%rax)
	ficoml (%rax)
	fisubrs (%rax)
	fbld (%rax)
	vcvtpd2psx (%rax), %xmm0
	vcvtpd2psy (%rax), %xmm0
	vcvttpd2dqy (%rax), %xmm0
	vcvtpd2dqx %xmm1, %xmm0
	nopw %cs:0(%rax,%rax)
	nopl 8(%rax)
	nopq (%rax)
	nopl %eax
	movl foo@GOTPCREL+4(%rip), %ecx
	movl foo@GOTPCREL(%rax), %ecx
	addq foo@GOTPCREL(%rax), %rcx
	movq foo@GOTPCREL, %rcx
