	.text
	.text
	.globl	vx_shift
	.p2align	4
	.type	vx_shift,@function
vx_shift:
	.cfi_startproc
.LBB6_1:
	movq	%rsi, %rcx
	movq	%rdi, %rax
	shll	%cl, %eax
	xorl	$31, %esi
	movq	%rsi, %rcx
	shrl	%cl, %edi
	xorl	%edi, %eax
.LBB6_2:
	retq
	.cfi_endproc
.Lfunc_end6:
	.size	vx_shift, .Lfunc_end6-vx_shift
	.text
	.globl	vx_stack
	.p2align	4
	.type	vx_stack,@function
vx_stack:
	.cfi_startproc
.LBB15_1:
	movq	8(%rsp), %rax
	movq	16(%rsp), %r10
	leaq	(%rsi,%rsi,2), %rsi
	leaq	(%rdi,%rsi,1), %rsi
	leaq	(%rdx,%rdx,4), %rdx
	leaq	(%rsi,%rdx,1), %rdx
	imulq	$7, %rcx, %rcx
	leaq	(%rdx,%rcx,1), %rcx
	leaq	(%r8,%r8,8), %r8
	leaq	(%rcx,%r8,1), %rcx
	imulq	$11, %r9, %r9
	leaq	(%rcx,%r9,1), %rcx
	imulq	$13, %rax, %rax
	leaq	(%rcx,%rax,1), %rax
	imulq	$17, %r10, %r10
	leaq	(%rax,%r10,1), %rax
.LBB15_2:
	retq
	.cfi_endproc
.Lfunc_end15:
	.size	vx_stack, .Lfunc_end15-vx_stack
	.text
	.globl	vx_fp
	.p2align	4
	.type	vx_fp,@function
vx_fp:
	.cfi_startproc
.LBB26_1:
	movsd	8(%rsp), %xmm8
	movsd	16(%rsp), %xmm9
	subsd	%xmm1, %xmm0
	addsd	%xmm3, %xmm2
	mulsd	%xmm2, %xmm0
	subsd	%xmm5, %xmm4
	addsd	%xmm7, %xmm6
	mulsd	%xmm6, %xmm4
	addsd	%xmm4, %xmm0
	addsd	%xmm8, %xmm0
	subsd	%xmm9, %xmm0
.LBB26_2:
	retq
	.cfi_endproc
.Lfunc_end26:
	.size	vx_fp, .Lfunc_end26-vx_fp
	.text
	.globl	vx_rotate
	.p2align	4
	.type	vx_rotate,@function
vx_rotate:
	.cfi_startproc
.LBB31_1:
	testl	%ecx, %ecx
	jle	.LBB31_7
	addl	$-1, %ecx
	je	.LBB31_6
#APP
	.p2align	4

#NO_APP
.LBB31_5:
	movq	%rsi, %rax
	movq	%rdx, %rsi
	movq	%rdi, %rdx
	movq	%rax, %rdi
.LBB31_4:
	addl	$-1, %ecx
	jne	.LBB31_5
.LBB31_6:
	movq	%rsi, %rax
	movq	%rdx, %rsi
	movq	%rdi, %rdx
	movq	%rax, %rdi
.LBB31_7:
	leaq	(%rsi,%rsi,2), %rsi
	leaq	(%rdi,%rsi,1), %rax
	imulq	$7, %rdx, %rdx
	leaq	(%rax,%rdx,1), %rax
.LBB31_8:
	retq
	.cfi_endproc
.Lfunc_end31:
	.size	vx_rotate, .Lfunc_end31-vx_rotate
	.text
	.globl	vx_f32
	.p2align	4
	.type	vx_f32,@function
vx_f32:
	.cfi_startproc
.LBB38_1:
	testq	%rcx, %rcx
	jle	.LBB38_7
.LBB38_3:
	movl	$1069547520, %eax
	movd	%eax, %xmm0
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB38_4:
	movss	(%rsi,%rax,4), %xmm1
#APP
	mulss	0(%rdx,%rax,4), %xmm1

#NO_APP
	addss	%xmm0, %xmm1
	movss	%xmm1, (%rdi,%rax,4)
	leaq	1(%rax), %rax
	cmpq	%rcx, %rax
	jl	.LBB38_4
.LBB38_7:
.LBB38_8:
	retq
	.cfi_endproc
.Lfunc_end38:
	.size	vx_f32, .Lfunc_end38-vx_f32
	.text
	.globl	vx_f64
	.p2align	4
	.type	vx_f64,@function
vx_f64:
	.cfi_startproc
.LBB44_1:
	testq	%rcx, %rcx
	jle	.LBB44_7
.LBB44_3:
	movabsq	$4611686018427387904, %rax
	movq	%rax, %xmm0
	movl	$0, %eax
#APP
	.p2align	4

#NO_APP
.LBB44_4:
	movaps	%xmm0, %xmm1
#APP
	mulsd	0(%rdx,%rax,8), %xmm1

#NO_APP
	movsd	(%rsi,%rax,8), %xmm2
	subsd	%xmm1, %xmm2
	movsd	%xmm2, (%rdi,%rax,8)
	leaq	1(%rax), %rax
	cmpq	%rcx, %rax
	jl	.LBB44_4
.LBB44_7:
.LBB44_8:
	retq
	.cfi_endproc
.Lfunc_end44:
	.size	vx_f64, .Lfunc_end44-vx_f64
	.text
	.globl	vx_i32
	.p2align	4
	.type	vx_i32,@function
vx_i32:
	.cfi_startproc
.LBB50_1:
	testq	%rcx, %rcx
	jle	.LBB50_7
.LBB50_3:
	xorl	%eax, %eax
#APP
	.p2align	4

#NO_APP
.LBB50_4:
	movl	(%rsi,%rax,4), %r8d
	addl	(%rdx,%rax,4), %r8d
	xorl	$123, %r8d
	movl	%r8d, (%rdi,%rax,4)
	leaq	1(%rax), %rax
	cmpq	%rcx, %rax
	jl	.LBB50_4
.LBB50_7:
.LBB50_8:
	retq
	.cfi_endproc
.Lfunc_end50:
	.size	vx_i32, .Lfunc_end50-vx_i32
	.text
	.globl	vx_sum
	.p2align	4
	.type	vx_sum,@function
vx_sum:
	.cfi_startproc
.LBB54_1:
	testq	%rsi, %rsi
	jg	.LBB54_3
.LBB54_2:
	movl	$7, %ecx
	movq	%rcx, %rax
	retq
.LBB54_3:
	xorl	%eax, %eax
	movl	$7, %ecx
#APP
	.p2align	4

#NO_APP
.LBB54_4:
	addq	(%rdi,%rax,8), %rcx
	leaq	1(%rax), %rax
	cmpq	%rsi, %rax
	jl	.LBB54_4
.LBB54_7:
	movq	%rcx, %rax
.LBB54_8:
	retq
	.cfi_endproc
.Lfunc_end54:
	.size	vx_sum, .Lfunc_end54-vx_sum
	.text
	.globl	vx_series
	.p2align	4
	.type	vx_series,@function
vx_series:
	.cfi_startproc
.LBB59_1:
	testq	%rsi, %rsi
	jle	.LBB59_7
.LBB59_3:
	xorl	%eax, %eax
#APP
	.p2align	4

#NO_APP
.LBB59_4:
	leaq	3(%rax), %rcx
	movq	%rcx, (%rdi,%rax,8)
	leaq	1(%rax), %rax
	cmpq	%rsi, %rax
	jl	.LBB59_4
.LBB59_7:
.LBB59_8:
	retq
	.cfi_endproc
.Lfunc_end59:
	.size	vx_series, .Lfunc_end59-vx_series
	.text
	.globl	vx_division
	.p2align	4
	.type	vx_division,@function
vx_division:
	.cfi_startproc
.LBB63_1:
	movq	%rdi, %rax
	movq	%rsi, %r11
	cqto
	idivq	%r11
.LBB63_2:
	retq
	.cfi_endproc
.Lfunc_end63:
	.size	vx_division, .Lfunc_end63-vx_division
	.text
	.globl	vx_srem
	.p2align	4
	.type	vx_srem,@function
vx_srem:
	.cfi_startproc
.LBB67_1:
	movq	%rdi, %rax
	movq	%rdx, %rcx
	movq	%rsi, %r11
	cqto
	idivq	%r11
	leaq	(%rax,%rax,2), %rax
	movq	%rax, %r8
	movq	%rdi, %rax
	movq	%rsi, %r11
	cqto
	idivq	%r11
	imulq	$7, %rdx, %rdx
	leaq	(%r8,%rdx,1), %rdx
	leaq	(%rdx,%rcx,1), %rax
.LBB67_2:
	retq
	.cfi_endproc
.Lfunc_end67:
	.size	vx_srem, .Lfunc_end67-vx_srem
	.text
	.globl	vx_udiv64
	.p2align	4
	.type	vx_udiv64,@function
vx_udiv64:
	.cfi_startproc
.LBB71_1:
	movq	%rdi, %rax
	movq	%rdx, %rcx
	movq	%rsi, %r11
	xorl	%edx, %edx
	divq	%r11
	movq	%rax, %r8
	movq	%rdi, %rax
	movq	%rsi, %r11
	xorl	%edx, %edx
	divq	%r11
	imulq	$7, %rdx, %rdx
	leaq	(%r8,%rdx,1), %rdx
	leaq	(%rdx,%rcx,1), %rax
.LBB71_2:
	retq
	.cfi_endproc
.Lfunc_end71:
	.size	vx_udiv64, .Lfunc_end71-vx_udiv64
	.text
	.globl	vx_udiv32
	.p2align	4
	.type	vx_udiv32,@function
vx_udiv32:
	.cfi_startproc
.LBB75_1:
	movq	%rdi, %rax
	movq	%rdx, %rcx
	movl	%esi, %r11d
	xorl	%edx, %edx
	divl	%r11d
	movq	%rax, %r8
	movq	%rdi, %rax
	movl	%esi, %r11d
	xorl	%edx, %edx
	divl	%r11d
	leal	(%r8,%rdx,1), %edx
	leal	(%rdx,%rcx,1), %eax
.LBB75_2:
	retq
	.cfi_endproc
.Lfunc_end75:
	.size	vx_udiv32, .Lfunc_end75-vx_udiv32
	.text
	.globl	vx_index_reuse
	.p2align	4
	.type	vx_index_reuse,@function
vx_index_reuse:
	.cfi_startproc
.LBB81_1:
	movl	%edx, %edx
	imulq	$80, %rdx, %rdx
	movl	8(%rdi,%rdx,1), %eax
	cmpl	$5, %eax
	jne	.LBB81_3
.LBB81_2:
	movl	(%rsi,%rdx,1), %eax
	leal	4(%rax), %eax
	retq
.LBB81_3:
	cmpl	$4, %eax
	jge	.LBB81_5
.LBB81_4:
	movl	(%rdi,%rdx,1), %eax
	retq
.LBB81_5:
	movl	%ecx, (%rsi,%rdx,1)
	movl	(%rdi,%rdx,1), %eax
	addl	4(%rsi,%rdx,1), %eax
.LBB81_6:
.LBB81_7:
	retq
	.cfi_endproc
.Lfunc_end81:
	.size	vx_index_reuse, .Lfunc_end81-vx_index_reuse
	.text
	.globl	vx_index_siblings
	.p2align	4
	.type	vx_index_siblings,@function
vx_index_siblings:
	.cfi_startproc
.LBB86_1:
	testl	%edx, %edx
	jne	.LBB86_3
.LBB86_2:
	movl	%esi, %eax
	imulq	$80, %rax, %rax
	movl	(%rdi,%rax,1), %ecx
	leal	3(%rcx), %ecx
	movl	%ecx, (%rdi,%rax,1)
	jmp	.LBB86_4
.LBB86_3:
	movl	%esi, %eax
	imulq	$80, %rax, %rax
	movl	(%rdi,%rax,1), %ecx
	leal	2(%rcx), %ecx
	movl	%ecx, (%rdi,%rax,1)
.LBB86_4:
	movl	%esi, %esi
	imulq	$80, %rsi, %rsi
	movl	4(%rdi,%rsi,1), %eax
	leal	(%rcx,%rax,1), %eax
.LBB86_5:
	retq
	.cfi_endproc
.Lfunc_end86:
	.size	vx_index_siblings, .Lfunc_end86-vx_index_siblings
	.text
	.globl	vx_index_loop
	.p2align	4
	.type	vx_index_loop,@function
vx_index_loop:
	.cfi_startproc
.LBB91_1:
	testl	%edx, %edx
	ja	.LBB91_3
.LBB91_2:
	xorl	%ecx, %ecx
	jmp	.LBB91_10
.LBB91_3:
	xorl	%eax, %eax
	xorl	%ecx, %ecx
#APP
	.p2align	4

#NO_APP
.LBB91_4:
	movq	%rax, %r8
	imulq	$80, %r8, %r8
	movl	(%rdi,%r8,1), %r9d
	movq	%r9, %r10
	andl	$1, %r10d
	jne	.LBB91_6
.LBB91_5:
	addl	$3, (%rsi,%r8,1)
	jmp	.LBB91_7
.LBB91_6:
	addl	$2, (%rsi,%r8,1)
.LBB91_7:
	movl	(%rdi,%r8,1), %r8d
	leal	(%r8,%r9,1), %r8d
	leal	(%rcx,%r8,1), %ecx
	leal	1(%rax), %eax
	cmpl	%edx, %eax
	jb	.LBB91_4
.LBB91_10:
	movq	%rcx, %rax
.LBB91_11:
	retq
	.cfi_endproc
.Lfunc_end91:
	.size	vx_index_loop, .Lfunc_end91-vx_index_loop
	.text
	.globl	main
	.p2align	4
	.type	main,@function
main:
	.cfi_startproc
	subq	$4696, %rsp
	.cfi_def_cfa_offset 4704
	movq	%rbx, 40(%rsp)
	.cfi_offset %rbx, -4664
	movq	%rbp, 32(%rsp)
	.cfi_offset %rbp, -4672
	movq	%r12, 24(%rsp)
	.cfi_offset %r12, -4680
	movq	%r13, 16(%rsp)
	.cfi_offset %r13, -4688
	movq	%r14, 8(%rsp)
	.cfi_offset %r14, -4696
.LBB95_1:
	movl	$1056964608, %eax
	movd	%eax, %xmm0
	movabsq	$4598175219545276416, %rax
	movq	%rax, %xmm1
	movl	$0, %eax
	movl	$0, %edx
	xorl	%esi, %esi
	xorl	%edi, %edi
#APP
	.p2align	4

#NO_APP
.LBB95_2:
	xorps	%xmm2, %xmm2
	cvtsi2ssl	%eax, %xmm2
	mulss	%xmm0, %xmm2
	leaq	368(%rsp), %r8
	movss	%xmm2, (%r8,%rdx,1)
	leal	-20(%rax), %r9d
	xorps	%xmm2, %xmm2
	cvtsi2ssl	%r9d, %xmm2
	leaq	688(%rsp), %r9
	movss	%xmm2, (%r9,%rdx,1)
	xorps	%xmm2, %xmm2
	cvtsi2sdl	%eax, %xmm2
	mulsd	%xmm1, %xmm2
	leaq	1648(%rsp), %r10
	movsd	%xmm2, (%r10,%rsi,1)
	leal	-30(%rax), %ebx
	xorps	%xmm2, %xmm2
	cvtsi2sdl	%ebx, %xmm2
	leaq	2288(%rsp), %rbx
	movsd	%xmm2, (%rbx,%rsi,1)
	imull	$37, %eax, %ebp
	subl	$100, %ebp
	leaq	3248(%rsp), %r12
	movl	%ebp, (%r12,%rdx,1)
	movq	%rax, %rbp
	xorl	$11, %ebp
	leaq	3568(%rsp), %r13
	movl	%ebp, (%r13,%rdx,1)
	leaq	3888(%rsp), %rbp
	movq	%rdi, (%rbp,%rsi,1)
	leal	1(%rax), %eax
	leaq	4(%rdx), %rdx
	leaq	8(%rsi), %rsi
	leaq	1000000003(%rdi), %rdi
	cmpl	$80, %eax
	jl	.LBB95_2
.LBB95_4:
	xorl	%ebx, %ebx
	xorl	%ebp, %ebp
#APP
	.p2align	4

#NO_APP
.LBB95_5:
	movq	%rbx, %r12
	xorl	$31, %r12d
	xorl	%r13d, %r13d
	xorl	%r14d, %r14d
#APP
	.p2align	4

#NO_APP
.LBB95_6:
	movq	%r13, %rdi
	movq	%rbp, %rsi
	callq	vx_shift
	movq	%rbx, %rcx
	movq	%r14, %rdx
	shll	%cl, %edx
	movq	%r12, %rcx
	movq	%r14, %rsi
	shrl	%cl, %esi
	xorl	%esi, %edx
	cmpl	%edx, %eax
	jne	.LBB95_11
.LBB95_7:
	leal	13(%r14), %r14d
	leaq	13(%r13), %r13
	cmpl	$257, %r14d
	jb	.LBB95_6
.LBB95_9:
	leal	1(%rbx), %ebx
	leaq	1(%rbp), %rbp
	cmpl	$32, %ebx
	jae	.LBB95_12
	jmp	.LBB95_5
.LBB95_11:
	movl	$1, %eax
	jmp	.LBB95_96
.LBB95_12:
	movq	$-1, %rdi
	movl	$2, %esi
	movq	$-3, %rdx
	movl	$4, %ecx
	movq	$-5, %r8
	movl	$6, %r9d
	subq	$16, %rsp
	.cfi_def_cfa_offset 4720
	movq	$-7, %r11
	movq	%r11, (%rsp)
	movl	$8, %r11d
	movq	%r11, 8(%rsp)
	callq	vx_stack
	addq	$16, %rsp
	.cfi_def_cfa_offset 4704
	cmpq	$84, %rax
	je	.LBB95_14
.LBB95_13:
	movl	$2, %eax
	jmp	.LBB95_96
.LBB95_14:
	movsd	.LCPI95_0(%rip), %xmm0
	movsd	.LCPI95_1(%rip), %xmm1
	movsd	.LCPI95_2(%rip), %xmm2
	movsd	.LCPI95_3(%rip), %xmm3
	movsd	.LCPI95_4(%rip), %xmm4
	movsd	.LCPI95_5(%rip), %xmm5
	movsd	.LCPI95_6(%rip), %xmm6
	movsd	.LCPI95_7(%rip), %xmm7
	subq	$16, %rsp
	.cfi_def_cfa_offset 4720
	movsd	.LCPI95_8(%rip), %xmm14
	movsd	%xmm14, (%rsp)
	movsd	.LCPI95_9(%rip), %xmm14
	movsd	%xmm14, 8(%rsp)
	callq	vx_fp
	addq	$16, %rsp
	.cfi_def_cfa_offset 4704
	movsd	.LCPI95_10(%rip), %xmm1
	ucomisd	%xmm1, %xmm0
	jne	.LBB95_94
	jp	.LBB95_94
.LBB95_15:
	xorl	%ebx, %ebx
#APP
	.p2align	4

#NO_APP
.LBB95_16:
	testl	%ebx, %ebx
	jg	.LBB95_18
.LBB95_17:
	movl	$5, %r12d
	movl	$2, %ebp
	movl	$9, %r13d
	jmp	.LBB95_22
.LBB95_18:
	movq	%rbx, %rax
	movl	$5, %ebp
	movl	$9, %r12d
	movl	$2, %r13d
	addl	$-1, %eax
	je	.LBB95_22
#APP
	.p2align	4

#NO_APP
.LBB95_20:
	movq	%rbp, %rcx
	movq	%r12, %rbp
	movq	%r13, %r12
	movq	%rcx, %r13
.LBB95_19:
	addl	$-1, %eax
	jne	.LBB95_20
.LBB95_22:
	movq	%rbx, %rcx
	movl	$2, %edi
	movl	$5, %esi
	movl	$9, %edx
	callq	vx_rotate
	leaq	(%r12,%r12,2), %r12
	leaq	(%rbp,%r12,1), %rdx
	imulq	$7, %r13, %r13
	leaq	(%rdx,%r13,1), %rdx
	cmpq	%rdx, %rax
	jne	.LBB95_25
.LBB95_23:
	leal	1(%rbx), %ebx
	cmpl	$20, %ebx
	jge	.LBB95_26
	jmp	.LBB95_16
.LBB95_25:
	movl	$4, %eax
	jmp	.LBB95_96
.LBB95_26:
	xorl	%ebx, %ebx
	xorl	%ebp, %ebp
	xorl	%r12d, %r12d
	xorl	%r13d, %r13d
#APP
	.p2align	4

#NO_APP
.LBB95_27:
	movl	$-1002291200, %eax
	movd	%eax, %xmm0
	movabsq	$-4573326256757538816, %rax
	movq	%rax, %xmm1
	xorl	%eax, %eax
	xorl	%edx, %edx
#APP
	.p2align	4

#NO_APP
.LBB95_28:
	leaq	48(%rsp), %rsi
	movss	%xmm0, (%rsi,%rax,1)
	leaq	1008(%rsp), %rdi
	movsd	%xmm1, (%rdi,%rdx,1)
	leaq	2928(%rsp), %r8
	movl	$-777, (%r8,%rax,1)
	leaq	4(%rax), %rax
	leaq	8(%rdx), %rdx
	cmpq	$320, %rax
	jl	.LBB95_28
.LBB95_30:
	leaq	52(%rsp), %rdi
	leaq	372(%rsp), %rsi
	leaq	692(%rsp), %rdx
	movq	%rbx, %rcx
	callq	vx_f32
	leaq	1016(%rsp), %rdi
	leaq	1656(%rsp), %rsi
	leaq	2296(%rsp), %rdx
	movq	%rbx, %rcx
	callq	vx_f64
	leaq	2932(%rsp), %rdi
	leaq	3252(%rsp), %rsi
	leaq	3572(%rsp), %rdx
	movq	%rbx, %rcx
	callq	vx_i32
	cmpl	$1, %ebp
	jl	.LBB95_43
.LBB95_31:
	movss	52(%rsp), %xmm0
	movss	372(%rsp), %xmm1
	mulss	692(%rsp), %xmm1
	movss	.LCPI95_11(%rip), %xmm2
	addss	%xmm2, %xmm1
	ucomiss	%xmm1, %xmm0
	jne	.LBB95_58
	jp	.LBB95_58
.LBB95_32:
	movsd	1016(%rsp), %xmm0
	movsd	.LCPI95_1(%rip), %xmm2
	movaps	%xmm2, %xmm1
	mulsd	2296(%rsp), %xmm1
	movsd	1656(%rsp), %xmm2
	subsd	%xmm1, %xmm2
	ucomisd	%xmm2, %xmm0
	jne	.LBB95_57
	jp	.LBB95_57
.LBB95_33:
	movl	3252(%rsp), %eax
	addl	3572(%rsp), %eax
	xorl	$123, %eax
	cmpl	%eax, 2932(%rsp)
	jne	.LBB95_56
.LBB95_34:
	cmpq	$2, %r12
	jl	.LBB95_43
.LBB95_36:
	movabsq	$4611686018427387904, %rax
	movq	%rax, %xmm0
	movl	$1069547520, %eax
	movd	%eax, %xmm1
	movl	$2, %edi
#APP
	.p2align	4

#NO_APP
.LBB95_37:
	movq	%rdi, %rax
	shlq	$2, %rax
	leaq	48(%rsp), %rdx
	movss	(%rdx,%rax,1), %xmm2
	leaq	368(%rsp), %rsi
	movss	(%rsi,%rax,1), %xmm3
	leaq	688(%rsp), %r8
#APP
	mulss	0(%r8,%rax,1), %xmm3

#NO_APP
	addss	%xmm1, %xmm3
	ucomiss	%xmm3, %xmm2
	jne	.LBB95_58
	jp	.LBB95_58
.LBB95_38:
	leaq	1008(%rsp), %r9
	movsd	(%r9,%rdi,8), %xmm2
	leaq	2288(%rsp), %r10
	movaps	%xmm0, %xmm3
#APP
	mulsd	0(%r10,%rdi,8), %xmm3

#NO_APP
	leaq	1648(%rsp), %r10
	movsd	(%r10,%rdi,8), %xmm4
	subsd	%xmm3, %xmm4
	ucomisd	%xmm4, %xmm2
	jne	.LBB95_57
	jp	.LBB95_57
.LBB95_39:
	leaq	3248(%rsp), %rsi
	movl	(%rsi,%rax,1), %esi
	leaq	3568(%rsp), %r10
	addl	(%r10,%rax,1), %esi
	xorl	$123, %esi
	leaq	2928(%rsp), %r10
	cmpl	%esi, (%r10,%rax,1)
	jne	.LBB95_56
.LBB95_40:
	leaq	1(%rdi), %rdi
	cmpq	%r12, %rdi
	jle	.LBB95_37
.LBB95_43:
	movss	48(%rsp), %xmm0
	movss	.LCPI95_12(%rip), %xmm1
	ucomiss	%xmm1, %xmm0
	jne	.LBB95_93
	jp	.LBB95_93
.LBB95_44:
	leal	1(%rbp), %ebp
	movslq	%ebp, %rax
	movq	%rax, %rdx
	shlq	$2, %rdx
	leaq	48(%rsp), %rsi
	movss	(%rsi,%rdx,1), %xmm0
	ucomiss	%xmm1, %xmm0
	jne	.LBB95_93
	jp	.LBB95_93
.LBB95_45:
	leaq	1008(%rsp), %rdi
	movsd	(%rdi,%rax,8), %xmm0
	movsd	.LCPI95_13(%rip), %xmm1
	ucomisd	%xmm1, %xmm0
	jne	.LBB95_93
	jp	.LBB95_93
.LBB95_46:
	leaq	2928(%rsp), %rax
	cmpl	$-777, (%rax,%rdx,1)
	jne	.LBB95_93
.LBB95_47:
	testq	%r13, %r13
	jg	.LBB95_49
.LBB95_48:
	movl	$7, %r14d
	jmp	.LBB95_53
.LBB95_49:
	xorl	%eax, %eax
	movl	$7, %r14d
#APP
	.p2align	4

#NO_APP
.LBB95_50:
	leaq	3888(%rsp), %rdx
	addq	(%rdx,%rax,1), %r14
	leaq	8(%rax), %rax
	cmpq	%r13, %rax
	jl	.LBB95_50
.LBB95_53:
	leaq	3888(%rsp), %rdi
	movq	%rbx, %rsi
	callq	vx_sum
	cmpq	%r14, %rax
	jne	.LBB95_59
.LBB95_54:
	leaq	1(%rbx), %rbx
	leaq	1(%r12), %r12
	leaq	8(%r13), %r13
	cmpl	$65, %ebp
	jge	.LBB95_60
	jmp	.LBB95_27
.LBB95_56:
	movl	$7, %eax
	jmp	.LBB95_96
.LBB95_57:
	movl	$6, %eax
	jmp	.LBB95_96
.LBB95_58:
	movl	$5, %eax
	jmp	.LBB95_96
.LBB95_59:
	movl	$9, %eax
	jmp	.LBB95_96
.LBB95_60:
	leaq	3888(%rsp), %rdi
	movl	$65, %esi
	callq	vx_series
	cmpq	$3, 3888(%rsp)
	jne	.LBB95_65
.LBB95_61:
	movl	$8, %eax
	movl	$1, %edx
#APP
	.p2align	4

#NO_APP
.LBB95_62:
	leal	3(%rdx), %esi
	movslq	%esi, %rsi
	leaq	3888(%rsp), %rdi
	cmpq	%rsi, (%rdi,%rax,1)
	jne	.LBB95_65
.LBB95_63:
	leal	1(%rdx), %edx
	leaq	8(%rax), %rax
	cmpl	$65, %edx
	jge	.LBB95_66
	jmp	.LBB95_62
.LBB95_65:
	movl	$10, %eax
	jmp	.LBB95_96
.LBB95_66:
	xorl	%eax, %eax
	xorl	%edx, %edx
#APP
	.p2align	4

#NO_APP
.LBB95_67:
	xorps	%xmm0, %xmm0
	cvtsi2ssl	%eax, %xmm0
	leaq	48(%rsp), %r8
	movss	%xmm0, (%r8,%rdx,1)
	leal	1(%rax), %eax
	leaq	4(%rdx), %rdx
	cmpl	$80, %eax
	jl	.LBB95_67
.LBB95_69:
	leaq	52(%rsp), %rdi
	movq	%r8, %rsi
	leaq	688(%rsp), %rdx
	movl	$63, %ecx
	callq	vx_f32
	movl	$1069547520, %eax
	movd	%eax, %xmm0
	movl	$0, %eax
	xorps	%xmm1, %xmm1
	movl	$0, %edx
#APP
	.p2align	4

#NO_APP
.LBB95_70:
	leaq	688(%rsp), %rsi
#APP
	mulss	0(%rsi,%rax,1), %xmm1

#NO_APP
	addss	%xmm0, %xmm1
	leal	1(%rdx), %edx
	movslq	%edx, %rsi
	leaq	48(%rsp), %rdi
	movss	(%rdi,%rsi,4), %xmm2
	ucomiss	%xmm1, %xmm2
	jne	.LBB95_92
	jp	.LBB95_92
.LBB95_71:
	leaq	4(%rax), %rax
	cmpl	$63, %edx
	jl	.LBB95_70
.LBB95_73:
	movq	$-19, %rdi
	movl	$3, %esi
	callq	vx_division
	cmpq	$-6, %rax
	je	.LBB95_75
.LBB95_74:
	movl	$12, %eax
	jmp	.LBB95_96
.LBB95_75:
	movq	$-19, %rdi
	movl	$3, %esi
	movl	$100, %edx
	callq	vx_srem
	cmpq	$75, %rax
	je	.LBB95_77
.LBB95_76:
	movl	$13, %eax
	jmp	.LBB95_96
.LBB95_77:
	movq	$-1, %rdi
	movl	$65537, %esi
	movl	$91, %edx
	callq	vx_udiv64
	movabsq	$281470681808986, %rdx
	cmpq	%rdx, %rax
	je	.LBB95_79
.LBB95_78:
	movl	$14, %eax
	jmp	.LBB95_96
.LBB95_79:
	movl	$-249346713, %edi
	movl	$7, %esi
	movl	$19, %edx
	callq	vx_udiv32
	cmpl	$577945820, %eax
	je	.LBB95_81
.LBB95_80:
	movl	$15, %eax
	jmp	.LBB95_96
.LBB95_81:
	xorps	%xmm14, %xmm14
	movups	%xmm14, 4528(%rsp)
	movups	%xmm14, 4544(%rsp)
	movups	%xmm14, 4560(%rsp)
	movups	%xmm14, 4576(%rsp)
	movups	%xmm14, 4592(%rsp)
	movups	%xmm14, 4608(%rsp)
	movups	%xmm14, 4624(%rsp)
	movups	%xmm14, 4640(%rsp)
	movups	%xmm14, 4656(%rsp)
	movups	%xmm14, 4672(%rsp)
	movl	$11, 4608(%rsp)
	movl	$3, 4612(%rsp)
	leaq	4528(%rsp), %rdi
	movq	%rdi, %rsi
	movl	$1, %edx
	movl	$20, %ecx
	callq	vx_index_reuse
	cmpl	$11, %eax
	je	.LBB95_83
.LBB95_82:
	movl	$16, %eax
	jmp	.LBB95_96
.LBB95_83:
	movl	$5, 4616(%rsp)
	leaq	4528(%rsp), %rdi
	movq	%rdi, %rsi
	movl	$1, %edx
	movl	$20, %ecx
	callq	vx_index_reuse
	cmpl	$15, %eax
	je	.LBB95_85
.LBB95_84:
	movl	$17, %eax
	jmp	.LBB95_96
.LBB95_85:
	movl	$9, 4616(%rsp)
	leaq	4528(%rsp), %rdi
	movq	%rdi, %rsi
	movl	$1, %edx
	movl	$20, %ecx
	callq	vx_index_reuse
	cmpl	$23, %eax
	je	.LBB95_87
.LBB95_86:
	movl	$18, %eax
	jmp	.LBB95_96
.LBB95_87:
	leaq	4528(%rsp), %rdi
	movl	$1, %esi
	xorl	%edx, %edx
	callq	vx_index_siblings
	cmpl	$26, %eax
	je	.LBB95_89
.LBB95_88:
	movl	$19, %eax
	jmp	.LBB95_96
.LBB95_89:
	leaq	4528(%rsp), %rdi
	movl	$1, %esi
	movq	%rsi, %rdx
	callq	vx_index_siblings
	cmpl	$28, %eax
	je	.LBB95_91
.LBB95_90:
	movl	$20, %eax
	jmp	.LBB95_96
.LBB95_91:
	leaq	4528(%rsp), %rdi
	movq	%rdi, %rsi
	movl	$2, %edx
	callq	vx_index_loop
	cmpl	$55, %eax
	movl	$0, %edx
	movl	$21, %esi
	movq	%rsi, %rax
	cmoveq	%rdx, %rax
	jmp	.LBB95_96
.LBB95_92:
	movl	$11, %eax
	jmp	.LBB95_96
.LBB95_93:
	movl	$8, %eax
	jmp	.LBB95_96
.LBB95_94:
	movl	$3, %eax
.LBB95_95:
.LBB95_96:
	movq	40(%rsp), %rbx
	.cfi_same_value %rbx
	movq	32(%rsp), %rbp
	.cfi_same_value %rbp
	movq	24(%rsp), %r12
	.cfi_same_value %r12
	movq	16(%rsp), %r13
	.cfi_same_value %r13
	movq	8(%rsp), %r14
	.cfi_same_value %r14
	addq	$4696, %rsp
	.cfi_def_cfa_offset 8
	retq
	.cfi_endproc
.Lfunc_end95:
	.size	main, .Lfunc_end95-main
	.pushsection	.rodata.cst8,"aM",@progbits,8
	.p2align	3
.LCPI95_0:
	.quad	0x3ff0000000000000
.LCPI95_1:
	.quad	0x4000000000000000
.LCPI95_2:
	.quad	0x4008000000000000
.LCPI95_3:
	.quad	0x4010000000000000
.LCPI95_4:
	.quad	0x4014000000000000
.LCPI95_5:
	.quad	0x4018000000000000
.LCPI95_6:
	.quad	0x401c000000000000
.LCPI95_7:
	.quad	0x4020000000000000
.LCPI95_8:
	.quad	0x4022000000000000
.LCPI95_9:
	.quad	0x4024000000000000
.LCPI95_10:
	.quad	0xc037000000000000
.LCPI95_11:
	.quad	0x3fc00000
.LCPI95_12:
	.quad	0xc4424000
.LCPI95_13:
	.quad	0xc088480000000000
	.popsection
	.section	".note.GNU-stack","",@progbits
